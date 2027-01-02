import binascii
import hashlib
import json
from pathlib import Path
import runpy
import struct
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch
from zipfile import ZIP_DEFLATED, ZIP_STORED, ZipFile

import firmware


class FirmwareArtifactsTest(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.scratch = Path(scratch.name)

    def write_dfu_fixture(self, path, firmware_bytes):
        crc = binascii.crc_hqx(firmware_bytes, 0xffff)
        init = {
            "device_type": 0x0052, "device_revision": 0xffff, "application_version": 0xffffffff,
            "softdevice_req": [0x00b6], "firmware_crc16": crc,
        }
        dfu = {"manifest": {"application": {"bin_file": "fw.bin", "dat_file": "fw.dat",
                                             "init_packet_data": init}, "dfu_version": 0.5}}
        with ZipFile(path, "w") as package:
            package.writestr("fw.dat", struct.pack("<HHIHHH", 0x0052, 0xffff, 0xffffffff, 1, 0x00b6, crc))
            package.writestr("manifest.json", json.dumps(dfu))
            package.writestr("fw.bin", firmware_bytes)

    def write_uf2_block(self, path):
        block = bytearray(512)
        struct.pack_into("<8I", block, 0, 0x0A324655, 0x9E5D5157, 0x2000,
                         firmware.FLASH_START_NRF, 256, 0, 1, 0xADA52840)
        struct.pack_into("<I", block, 508, 0x0AB16F30)
        path.write_bytes(block)
        return block

    def test_inventory_uses_resolved_libraries(self):
        """Keep transitive framework libraries and exclude unrelated installations."""
        report = self.scratch / "libraries.json"
        sensor = self.scratch / "Sensor"
        wire = self.scratch / "sdk" / "libraries" / "bus"
        unused = self.scratch / "Unused"
        for path in (sensor, wire, unused):
            path.mkdir(parents=True)
        (sensor / "library.properties").write_text("name=Sensor\ndepends=Wire\n")
        (wire / "library.properties").write_text("name=Wire\n")
        builders = [SimpleNamespace(path=str(path), is_dependent=path != unused)
                    for path in (sensor, wire, wire, unused)]
        env = SimpleNamespace(GetLibBuilders=lambda: builders)
        with patch.dict(firmware.os.environ, {"MESHCORE_LIBRARY_REPORT": str(report)}):
            runpy.run_path(str(Path(__file__).with_name("resolved_libraries.py")),
                           init_globals={"env": env, "Import": lambda name: None})
        self.assertEqual(json.loads(report.read_text()), sorted([str(sensor), str(wire)]))
        self.assertEqual(firmware.library_inputs(report), {"Sensor": sensor, "Wire": wire})
        for paths in ([], [str(unused)]):
            firmware.write_json(report, paths)
            with self.assertRaises(ValueError):
                firmware.library_inputs(report)
        (unused / "library.properties").write_text("name=Wire\n")
        firmware.write_json(report, [str(wire), str(unused)])
        with self.assertRaisesRegex(ValueError, "Ambiguous"):
            firmware.library_inputs(report)

    def test_size_report_requires_both_metrics_and_enforces_limits(self):
        """Require both memory figures and accept an image exactly at the flash limit."""
        ram = "RAM: [ ] 25% (used 256 bytes from 1024 bytes)\n"
        flash = "Flash: [ ] 100% (used 1024 bytes from 1024 bytes)\n"
        self.assertEqual(
            firmware.size_report(ram + flash)["flash"],
            {"used_bytes": 1024, "limit_bytes": 1024},
        )
        with self.assertRaises(ValueError):
            firmware.size_report(ram)
        with self.assertRaises(ValueError):
            firmware.size_report(ram + flash.replace("used 1024", "used 1025"))

    def test_dfu_package_reconstruction_is_deterministic(self):
        """Repacking the same DFU image must produce identical uncompressed entries."""
        src = self.scratch / "first.zip"
        self.write_dfu_fixture(src, b"firmware")
        one = self.scratch / "one.zip"
        self.assertEqual(firmware.write_dfu(src, one), b"firmware")
        with ZipFile(one) as package:
            self.assertEqual(package.namelist(), ["fw.bin", "fw.dat", "manifest.json"])
            self.assertTrue(all(info.date_time == (1980, 1, 1, 0, 0, 0) for info in package.infolist()))
            self.assertEqual(package.read("fw.bin"), b"firmware")
            self.assertIsNone(package.testzip())
            self.assertTrue(all(info.compress_type == ZIP_STORED for info in package.infolist()))

    def test_notice_entries_are_compressed_and_deterministic(self):
        """Compress notices reproducibly while preserving the original text."""
        payload = b"Copyright and license text.\n" * 100
        path = self.scratch / "notices.zip"
        with ZipFile(path, "w") as package:
            package.writestr(firmware.stable_zipinfo("library/example/LICENSE"), payload)
        with ZipFile(path) as package:
            info, = package.infolist()
            self.assertEqual(info.date_time, (1980, 1, 1, 0, 0, 0))
            self.assertEqual(info.compress_type, ZIP_DEFLATED)
            self.assertEqual(info.filename, "library/example/LICENSE")
            self.assertEqual(package.read(info), payload)
            self.assertIsNone(package.testzip())

    def test_uf2_requires_application_extent_and_family(self):
        """Check the UF2 family, storage boundary and agreement with the DFU image."""
        file = self.scratch / "firmware.uf2"
        block = self.write_uf2_block(file)
        limit = 0xB5000 - firmware.FLASH_START_NRF
        firmware.validate_uf2(file, limit, bytes(256))
        with self.assertRaisesRegex(ValueError, "overlaps storage"):
            firmware.validate_uf2(file, limit + 1)
        with self.assertRaisesRegex(ValueError, "different applications"):
            firmware.validate_uf2(file, 256, b"\x01" * 256)
        with self.assertRaises(ValueError):
            firmware.validate_uf2(file, 255)
        struct.pack_into("<I", block, 28, 0)
        file.write_bytes(block)
        with self.assertRaises(ValueError):
            firmware.validate_uf2(file, 256)

    def test_merged_m7_image_must_contain_the_application(self):
        """Check the M7 partition layout and match the embedded app to the standalone image."""
        app = self.scratch / "firmware.bin"
        merged = self.scratch / "firmware-merged.bin"
        image = bytearray(48)
        image[0:4] = b"\xe9\x01\x00\x20"
        image[12] = 9
        struct.pack_into("<II", image, 24, 0x3c000000, 4)
        image[32:36] = b"\x01\x02\x03\x04"
        image[47] = 0xef ^ 1 ^ 2 ^ 3 ^ 4
        app.write_bytes(image)
        layout = bytearray(image.ljust(firmware.APP_OFFSET_M7, b"\0"))
        table = firmware.PARTITION_OFFSET_M7
        app_entry = (0, 0x10, firmware.APP_OFFSET_M7, 0x300000, b"app0")
        nvs = (1, 2, 0x9000, 0x5000, b"nvs")
        fs = (1, 0x82, 0x310000, 0xe0000, b"spiffs")

        ota = (1, 0, 0xe000, 0x2000, b"otadata")
        dump = (1, 3, 0x3f0000, 0x10000, b"coredump")

        def write_table(*entries, flags=0):
            offset = table
            for entry in entries:
                struct.pack_into("<HBBII16sI", layout, offset, 0x50aa, *entry, flags)
                offset += 32
            digest = hashlib.md5(layout[table:offset], usedforsecurity=False).digest()
            layout[offset:offset + 32] = b"\xeb\xeb" + b"\xff" * 14 + digest
            merged.write_bytes(layout + image)

        for entries in ((nvs, app_entry, fs, dump), (nvs, ota, app_entry, fs),
                        (nvs, ota, app_entry, (*fs[:4], b"other"), dump),
                        (nvs, ota, (0, 0, *app_entry[2:]), fs, dump)):
            write_table(*entries)
            with self.assertRaisesRegex(ValueError, "partition table"):
                firmware.validate_esp(app, merged, 0x300000)
        write_table(nvs, ota, app_entry, fs, dump, flags=1)
        with self.assertRaisesRegex(ValueError, "partition entry"):
            firmware.validate_esp(app, merged, 0x300000)
        write_table(nvs, ota, app_entry, fs, dump)
        firmware.validate_esp(app, merged, 0x300000)
        with self.assertRaisesRegex(ValueError, "partition table"):
            firmware.validate_esp(app, merged, 0x2fffff)
        merged.write_bytes(layout + image + b"junk")
        with self.assertRaises(ValueError):
            firmware.validate_esp(app, merged, 0x300000)
        app.write_bytes(image + b"junk")
        with self.assertRaisesRegex(ValueError, "Unexpected data"):
            firmware.validate_esp(app, merged, 0x300000)
        merged.write_bytes(layout + image)
        image[32] = 0
        app.write_bytes(image)
        with self.assertRaisesRegex(ValueError, "image checksum differs"):
            firmware.validate_esp(app, merged, 0x300000)
        image[32] = 1
        app.write_bytes(image)
        merged.write_bytes(layout + b"\xe9other")
        with self.assertRaises(ValueError):
            firmware.validate_esp(app, merged, 0x300000)

    def sdk_fixture(self, board, target, stem, commit, version):
        sdk = Path(self.enterContext(tempfile.TemporaryDirectory()))
        for _, _, source, marker, binary in firmware.EMBEDDED[board].values():
            header = sdk / source
            if not header.suffix:
                header /= "fixture.h"
            header.parent.mkdir(exist_ok=True, parents=True)
            header.write_bytes(b"/* File description */\n/* Copyright " + marker + b" */\nint example;")
            if binary:
                path = sdk / binary
                path.parent.mkdir(exist_ok=True, parents=True)
                path.write_bytes(b"archive")
        if board == "rak4631":
            license_path = sdk / firmware.NRF_CRYPTO / "nrf_cc310/license.txt"
            license_path.parent.mkdir(exist_ok=True, parents=True)
            license_path.write_bytes(b"ARM Object Code and Header Files License\nRedistribution and use\n")
        with ZipFile(self.scratch / f"{stem}-notices.zip", "w") as archive:
            for name in ("LICENSE", firmware.MESHCORE_MIT):
                archive.writestr(f"MeshCore/{name}", Path(name).read_bytes())
            components = list(firmware.embedded_components(archive, sdk, board))
            for name, drivers in firmware.DRIVER_PATCHES[board].items():
                properties = []
                for driver in drivers:
                    patch = f"scripts/patches/{driver}.patch"
                    archive.writestr(f"MeshCore/{patch}", Path(patch).read_bytes())
                    properties.append({"name": "meshcore:patch", "value": patch})
                components.append({"name": name, "properties": properties})
            if board == "rak4631":
                members = ("framework/framework-arduinoadafruitnrf52/LICENSE",
                           "framework/framework-arduinoadafruitnrf52/SOURCE-NOTICES.txt",
                           "library/Wire/SOURCE-NOTICES.txt",
                           "library/Arduino_LPS22HB/LICENSE.txt", "library/Arduino_LPS22HB/SOURCE-NOTICES.txt",
                           "library/MicroNMEA/LICENSE", "MeshCore/variants/rak4631/SOURCE-NOTICES.txt",
                           "MeshCore/boards/nrf52840_s140_v6-NOTICE",
                           "MeshCore/boards/nrf52840_s140_v6.ld",
                           "MeshCore/boards/nrf52840_s140_v6_extrafs.ld",
                           "MeshCore/bin/uf2conv/LICENSE.txt",
                           "MeshCore/src/helpers/sensors/RAK12035-Ingo-LICENSE.txt",
                           "MeshCore/src/helpers/sensors/RAK12035-RAKwireless-LICENSE.txt",
                           "MeshCore/src/helpers/sensors/SOURCE-NOTICES.txt",
                           "framework/TinyUSB/SOURCE-NOTICES.txt",
                           "framework/Bluefruit52Lib/SOURCE-NOTICES.txt")
                components.extend(({"type": "library", "name": "RAK12035 soil driver", "properties": []},
                                   {"type": "application", "name": "Microsoft UF2 converter", "properties": []},
                                   {"type": "library", "name": "Adafruit TinyUSB Library", "properties": []},
                                   {"type": "library", "name": "Adafruit Bluefruit nRF52 Libraries",
                                    "properties": []},
                                   {"type": "library", "name": "Newlib", "version": "4.4.0",
                                    "properties": []},
                                   {"type": "library", "name": "Libgloss", "version": "4.4.0",
                                    "properties": []}))
            else:
                members = ("framework/framework-arduinoespressif32/LICENSE.md", "framework/ESP-IDF/LICENSE",
                           "MeshCore/licenses/esp_littlefs-LICENSE", "MeshCore/licenses/littlefs-LICENSE",
                           "library/ESP32-CH390/LICENSE", "library/ESP32-CH390/NOTICE")
                archive.writestr(f"MeshCore/{firmware.CH390_PATCH}", Path(firmware.CH390_PATCH).read_bytes())
                archive.writestr("MeshCore/variants/thinknode_m7/ch390-startup-NOTICE", "patch terms")
                components.append({"type": "library", "name": "ESP32-CH390", "properties": []})
                components.extend(({"type": "library", "name": "TLSF", "properties": []},
                                   {"type": "library", "name": "esp_littlefs", "properties": []},
                                   {"type": "library", "name": "littlefs", "properties": []},
                                   {"type": "library", "name": "wpa_supplicant", "properties": []}))
            for member in members:
                archive.writestr(member, "terms")
            archive.writestr("library/CayenneLPP/SOURCE-NOTICES.txt", "Copyright The Things Network")
            components.append({"type": "library", "name": "CayenneLPP", "properties": []})
        for part in components:
            part["properties"].append({"name": "meshcore:linked", "value": "true"})
        inventory = {
            "bomFormat": "CycloneDX", "specVersion": "1.6",
            "metadata": {"component": {
                "type": "firmware", "name": f"tannerryan/MeshCore {target}", "version": version,
                "properties": [{"name": "git:commit", "value": commit}],
            }},
            "components": components,
        }
        firmware.write_json(self.scratch / f"{stem}.cdx.json", inventory)
        return inventory

    def test_link_evidence_ignores_undefined_and_non_text_symbols(self):
        """Only defined code symbols count as evidence that a library was linked."""
        symbols = ("00100000 T xTaskGetTickCount\n00010001 t cJSON_Delete\n"
                   "00010002 B lwip_socket\n         U http_parser_parse_url\n"
                   "00010003 T ble_hs_conn_addrs\n00010004 T tlsf_add_pool\n"
                   "00010005 T esp_littlefs_mount\n00010006 T lfs_mount\n00010007 T aes_unwrap\n"
                   "00010007 T _ZN10CayenneLPP5resetEv\n"
                   "00010008 T tu_fifo_clear\n00010009 T _ZN13BLEConnection6bondedEv\n"
                   "0001000a T bsec_init")
        with patch.object(firmware, "installed_package", return_value=self.scratch), \
                patch.object(firmware, "captured", return_value=symbols):
            versions = {"toolchain-xtensa-esp-elf": "1", "toolchain-gccarmnoneeabi": "2"}
            self.assertEqual(firmware.linked_libraries(self.scratch, versions, "thinknode_m7", "app"),
                             ({"FreeRTOS", "cJSON", "NimBLE", "TLSF", "esp_littlefs", "littlefs",
                               "wpa_supplicant", "CayenneLPP", "Adafruit TinyUSB Library",
                               "Adafruit Bluefruit nRF52 Libraries"}, False))
            with self.assertRaisesRegex(ValueError, "SDK symbols"):
                firmware.linked_libraries(self.scratch, versions, "rak4631", "app")
        with patch.object(firmware, "installed_package", return_value=self.scratch), \
                patch.object(firmware, "captured", return_value=(
                    "00010000 T xTaskGetTickCount\n00010001 T CRYS_HASH_Init\n"
                    "00010002 T lfs_mount\n00010003 T esp_littlefs_mount\n"
                    "00010004 B bsec_init\n00010005 T bsec_do_steps_extra\n")) as capture:
            self.assertEqual(firmware.linked_libraries(self.scratch, versions, "rak4631", "app"),
                             ({"FreeRTOS", "ARM CryptoCell CC310"}, False))
            capture.return_value += "00010006 t bsec_do_steps\n"
            self.assertEqual(firmware.linked_libraries(self.scratch, versions, "rak4631", "app"),
                             ({"FreeRTOS", "ARM CryptoCell CC310"}, True))

    def test_sdk_notices_require_members_and_matching_inventory(self):
        """Reject missing components and altered SDK notices on either board."""
        for board, target in (("rak4631", "RAK_4631_repeater"), ("thinknode_m7", "ThinkNode_M7_observer")):
            inventory = self.sdk_fixture(board, target, "fw", "commit", "1")
            args = (self.scratch, "fw", target, "1", "commit")
            firmware.validate_inventory(*args)
            file = self.scratch / "fw-notices.zip"
            with ZipFile(file) as archive:
                contents = {name: archive.read(name) for name in archive.namelist()}
            for name in firmware.EMBEDDED[board]:
                notice = contents[f"library/{name}/SOURCE-NOTICES.txt"]
                self.assertNotIn(b"int example", notice)
                self.assertNotIn(b"File description", notice)
            for omitted in contents:
                with self.subTest(board=board, member=omitted):
                    with ZipFile(file, "w") as archive:
                        for name, data in contents.items():
                            if name != omitted:
                                archive.writestr(name, data)
                    with self.assertRaisesRegex(ValueError, "notices"):
                        firmware.validate_inventory(*args)
            with ZipFile(file, "w") as archive:
                for name, data in contents.items():
                    archive.writestr(name, data + b"changed" if "/FreeRTOS/" in name else data)
            with self.assertRaisesRegex(ValueError, "FreeRTOS"):
                firmware.validate_inventory(*args)
            if board == "rak4631":
                with ZipFile(file, "w") as archive:
                    for name, data in contents.items():
                        archive.writestr(name, data + b"changed" if name.endswith("CC310/license.txt") else data)
                with self.assertRaisesRegex(ValueError, "ARM CryptoCell"):
                    firmware.validate_inventory(*args)
            with ZipFile(file, "w") as archive:
                for name, data in contents.items():
                    archive.writestr(name, data)
            required_parts = (("RAK12035 soil driver", "Microsoft UF2 converter",
                               "Adafruit TinyUSB Library", "Adafruit Bluefruit nRF52 Libraries",
                               "CayenneLPP")
                              if board == "rak4631" else
                              ("TLSF", "esp_littlefs", "littlefs", "wpa_supplicant", "CayenneLPP"))
            for omitted in (*required_parts, *firmware.DRIVER_PATCHES[board]):
                with self.subTest(board=board, component=omitted):
                    remaining = [part for part in inventory["components"] if part["name"] != omitted]
                    firmware.write_json(self.scratch / "fw.cdx.json",
                                        {**inventory, "components": remaining})
                    with self.assertRaisesRegex(ValueError, "inventory|component"):
                        firmware.validate_inventory(*args)
            parts = inventory["components"]
            firmware.write_json(self.scratch / "fw.cdx.json", {**inventory, "components": parts + parts[:1]})
            with self.assertRaisesRegex(ValueError, "Duplicate inventory component"):
                firmware.validate_inventory(*args)
            firmware.write_json(self.scratch / "fw.cdx.json", inventory)

    def test_only_ble_companion_requires_linked_nimble_inventory(self):
        """Require NimBLE link evidence for the M7 Bluetooth companion only."""
        for role in ("companion_radio_ble", "companion_radio_usb",
                     "companion_radio_wifi", "companion_radio_ethernet"):
            target = f"ThinkNode_M7_{role}"
            with self.subTest(target=target):
                inventory = self.sdk_fixture("thinknode_m7", target, "fw", "commit", "1")
                args = (self.scratch, "fw", target, "1", "commit")
                if role != "companion_radio_ble":
                    firmware.validate_inventory(*args)
                    continue
                with self.assertRaisesRegex(ValueError, "NimBLE"):
                    firmware.validate_inventory(*args)
                linked = {"name": "meshcore:linked", "value": "true"}
                nimble = {"type": "library", "name": "NimBLE", "version": firmware.NIMBLE_REV, "properties": [linked]}
                inventory["components"].append(nimble)
                firmware.write_json(self.scratch / "fw.cdx.json", inventory)
                file = self.scratch / "fw-notices.zip"
                with ZipFile(file) as archive:
                    contents = {name: archive.read(name) for name in archive.namelist()}
                with self.assertRaisesRegex(ValueError, "NimBLE"):
                    firmware.validate_inventory(*args)
                with ZipFile(file, "a") as archive:
                    archive.writestr(firmware.NIMBLE_NOTICE, b"wrong notice")
                with self.assertRaisesRegex(ValueError, "NimBLE"):
                    firmware.validate_inventory(*args)
                with ZipFile(file, "w") as archive:
                    for name, data in contents.items():
                        archive.writestr(name, data)
                    archive.writestr(firmware.NIMBLE_NOTICE, Path("variants/thinknode_m7/nimble-NOTICE").read_bytes())
                firmware.validate_inventory(*args)
                nimble["properties"].clear()
                firmware.write_json(self.scratch / "fw.cdx.json", inventory)
                with self.assertRaisesRegex(ValueError, "NimBLE"):
                    firmware.validate_inventory(*args)

    def test_build_ref(self):
        with patch.dict(firmware.os.environ, {"FIRMWARE_VERSION": ""}, clear=True), patch.object(firmware, "captured") as git:
            git.return_value = ""
            self.assertEqual(firmware.build_ref(False), "dev")
            git.return_value = "v2.0.0-rc1\nv1.02.3"
            self.assertEqual(firmware.build_ref(False), "dev")
            firmware.os.environ["FIRMWARE_VERSION"] = "custom"
            self.assertEqual(firmware.build_ref(False), "custom")
            git.return_value = "v2.0.0-rc1\nv1.2.3\nv1.0.0"
            self.assertEqual(firmware.build_ref(False), "v1.2.3")
            firmware.os.environ.update(GITHUB_REF_TYPE="tag", GITHUB_REF_NAME="v1.0.0")
            self.assertEqual(firmware.build_ref(False), "v1.0.0")
            firmware.os.environ["GITHUB_REF_NAME"] = "v1.0.1"
            with self.assertRaisesRegex(ValueError, "tag"):
                firmware.build_ref(False)
            self.assertEqual(firmware.build_ref(True), "dirty")

    def test_build_versions(self):
        """Bind package names and device identifiers to the same commit."""
        commit = "0ec90837" + "a" * 32
        other = "00234567" + "b" * 32
        with patch.object(firmware, "captured", side_effect=[commit, other]):
            self.assertEqual(firmware.build_versions("v1.0.0"),
                             (commit, "v1.0.0-0ec90837", "v1.0.0+tr.0ec90837"))
            self.assertEqual(firmware.build_versions("local-test"),
                             (other, "local-test-00234567", "local-test+tr.00234567"))
        with self.assertRaisesRegex(ValueError, "identifier"):
            firmware.check_identifier(b"v1.0.0+tr.0ec90837", "v1.0.0+tr.00234567")

    def test_release_requires_expected_files_and_checksums(self):
        """Check images, metadata and notices even when checksums have been regenerated."""
        target = "RAK_4631_repeater"
        tag = "v1.2.3"
        sha = "1234567890abcdef" * 2 + "12345678"
        stem = f"{target}-{tag}-{sha[:8]}"
        filenames = [stem + suffix for suffix in
                     (".zip", ".uf2", ".cdx.json", "-build.json", "-notices.zip")]
        files = [self.scratch / name for name in filenames]
        inventory = self.sdk_fixture("rak4631", target, stem, sha, f"{tag}-{sha[:8]}")
        identifier = "v1.2.3+tr.12345678"
        application = identifier.encode().ljust(256, b"\0")
        self.write_dfu_fixture(files[0], application)
        block = self.write_uf2_block(files[1])
        block[32:288] = application
        files[1].write_bytes(block)
        firmware.write_json(self.scratch / f"{stem}-build.json", {
            "commit": sha, "version": f"{tag}-{sha[:8]}", "target": target,
            "libraries": ["Adafruit TinyUSB Library"],
            "firmware_version": identifier,
            "board": "rak4631", "source_dirty": False, "size": {"flash": {"limit_bytes": 256}},
        })
        sums = self.scratch / f"{stem}.sha256"
        def update_checksums():
            sums.write_text("".join(f"{firmware.sha256(path)}  {path.name}\n" for path in files))

        update_checksums()
        with patch.object(firmware, "captured", return_value=sha):
            firmware.verify_release({target: "rak4631"}, tag, self.scratch)
            metadata = files[3].read_text()
            files[3].write_text(metadata.replace("Adafruit TinyUSB Library", "Missing child"))
            update_checksums()
            with self.assertRaisesRegex(ValueError, "Missing child"):
                firmware.verify_release({target: "rak4631"}, tag, self.scratch, metadata_only=True)
            files[3].write_text(metadata.replace(identifier, "v1.2.3+tr.00000000"))
            update_checksums()
            with self.assertRaisesRegex(ValueError, "metadata"):
                firmware.verify_release({target: "rak4631"}, tag, self.scratch, metadata_only=True)
            files[3].write_text(metadata)
            inventory["metadata"]["component"]["name"] = "different role"
            firmware.write_json(files[2], inventory)
            update_checksums()
            with self.assertRaisesRegex(ValueError, "inventory"):
                firmware.verify_release({target: "rak4631"}, tag, self.scratch)
            inventory["metadata"]["component"]["name"] = f"tannerryan/MeshCore {target}"
            firmware.write_json(files[2], inventory)
            good_notices = files[4].read_bytes()
            with ZipFile(files[4], "w") as archive:
                archive.writestr("MeshCore/LICENSE", "project terms")
            update_checksums()
            with self.assertRaisesRegex(ValueError, "notices"):
                firmware.verify_release({target: "rak4631"}, tag, self.scratch)
            files[4].write_bytes(good_notices)
            update_checksums()
            files[0].write_bytes(b"changed")
            with self.assertRaises(ValueError):
                firmware.verify_release({target: "rak4631"}, tag, self.scratch)
            for image in files[:2]:
                image.unlink()
            firmware.verify_release({target: "rak4631"}, tag, self.scratch, metadata_only=True)

    def test_release_source_rejects_dirty_files_and_local_override(self):
        """Local edits and platformio.local.ini both disqualify a release checkout."""
        with patch.object(firmware, "captured", return_value=" M README.md"):
            with self.assertRaisesRegex(ValueError, "clean source"):
                firmware.verify_clean_source(self.scratch)
        with patch.object(firmware, "captured", return_value=""):
            with patch.object(firmware.Path, "exists", return_value=True):
                with self.assertRaisesRegex(ValueError, "clean source"):
                    firmware.verify_clean_source(self.scratch)
            firmware.verify_clean_source(self.scratch)

    def test_release_source_excludes_downloaded_assets_only(self):
        """Keep the source check scoped to the whole tree except downloaded release assets."""
        assets = Path.cwd() / "release-assets"
        with patch.object(firmware, "captured", return_value="") as status:
            firmware.verify_clean_source(assets)
        self.assertEqual(status.call_args.args[-2:], (".", ":(exclude)release-assets/**"))

    def test_source_notices_preserve_terms_without_implementation(self):
        """Group identical license headers by source file and omit implementation code."""
        root = self.scratch / "src"
        root.mkdir()
        (root / "a.h").write_bytes(b"/* Copyright A */\nint foo;")
        (root / "b.cpp").write_bytes(b"// Copyright B\n// MIT license\nint bar;")
        (root / "c.h").write_bytes(b"/* Copyright A */\nint baz;")
        (root / "outside.h").symlink_to(root / "a.h")
        with ZipFile(self.scratch / "notices.zip", "w") as archive:
            firmware.add_header_notices(archive, root, "library/example")
        with ZipFile(self.scratch / "notices.zip") as archive:
            self.assertEqual(archive.read("library/example/SOURCE-NOTICES.txt"),
                             b"a.h, c.h\n/* Copyright A */\n\nb.cpp\n// Copyright B\n// MIT license\n")

    def test_notices_preserve_nested_license_paths(self):
        """Keep each bundled license under its original library path."""
        child = self.scratch / "framework" / "libraries" / "Bluefruit" / "LICENSES"
        child.mkdir(parents=True)
        (child / "BSD-3-Clause.txt").write_text("license")
        (child.parent / "module.c").write_text("source")
        package = self.scratch / "notices.zip"
        with ZipFile(package, "w") as archive:
            firmware.add_notices(archive, self.scratch / "framework", "framework/example")
        with ZipFile(package) as archive:
            name = "framework/example/libraries/Bluefruit/LICENSES/BSD-3-Clause.txt"
            self.assertEqual(archive.namelist(), [name])
            self.assertEqual(archive.read(name), b"license")


if __name__ == "__main__":
    unittest.main()

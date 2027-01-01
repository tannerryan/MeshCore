"""Build both device families and verify release artifacts."""

import argparse
import binascii
import datetime
from functools import reduce
import hashlib
import json
from operator import xor
import os
from pathlib import Path
import re
import shlex
import shutil
import struct
import subprocess
import sys
import tempfile
from zipfile import ZIP_DEFLATED, ZIP_STORED, ZipFile, ZipInfo

from platformio.project.config import ProjectConfig
from platformio.project.exception import ProjectError


BOARDS = {"rak4631": "RAK_4631_", "thinknode_m7": "ThinkNode_M7_"}
PREBUILT_TARGETS = ("RAK_4631_companion_radio_ble", "ThinkNode_M7_repeater")
COMMON_ROLES = (
    "companion_radio_ble", "companion_radio_ethernet", "companion_radio_usb",
    "kiss_modem", "repeater", "room_server",
)
BOARD_ROLES = {
    "rak4631": COMMON_ROLES + (
        "repeater_bridge_rs232_serial1", "repeater_bridge_rs232_serial2", "repeater_ethernet",
        "repeater_gps_power", "room_server_ethernet", "sensor", "terminal_chat",
    ),
    "thinknode_m7": COMMON_ROLES + ("companion_radio_wifi", "observer"),
}
VERSION = re.compile(r"[A-Za-z0-9][A-Za-z0-9._-]{0,31}")
RELEASE_TAG = re.compile(r"v(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)")
FLASH_START_NRF = 0x26000
STORAGE_START_NRF = 0xB5000
APP_OFFSET_M7 = 0x10000
PARTITION_OFFSET_M7 = 0x8000
FLASH_SIZE_M7 = 0x400000
REPOSITORY = "https://github.com/tannerryan/MeshCore"
MESHCORE_MIT = "licenses/meshcore-LICENSE"
BSEC_TERMS = "https://www.bosch-sensortec.com/en/software-tools/software/previous-bsec-software-versions"
NOTICE_FILE = re.compile(r"^(licen[cs]es?|copying|notices?|copyrights?)([ ._-].*|$)", re.IGNORECASE)


# SDK component versions and notices come from the pinned board packages.
NRF_CRYPTO = "libraries/Adafruit_nRFCrypto/src"
M7_SDK = "framework-arduinoespressif32-esp32s3-libs"
NIMBLE_REV = "685675c0128deafdd201c9eb82e61d227364646c"
NIMBLE_NOTICE = "library/NimBLE/NOTICE"
CH390_PATCH = "variants/thinknode_m7/ch390-startup.patch"
DRIVER_PATCHES = {
    "rak4631": {"RadioLib": ("SX126x", "SX126x_config"),
                "framework-arduinoadafruitnrf52": ("Uart",), "Wire": ("Wire_nRF52",)},
    "thinknode_m7": {"RadioLib": ("LR11x0",)},
}
EMBEDDED = {
    "rak4631": {
        "ARM CryptoCell CC310": (
            "0.9.13-no-interrupts", "ARM Object Code and Header Files License v1.0",
            f"{NRF_CRYPTO}/nrf_cc310/include", b"2016-2017, ARM Limited or its affiliates",
            f"{NRF_CRYPTO}/cortex-m4/fpv4-sp-d16-hard/libnrf_cc310_0.9.13-no-interrupts.a",
        ),
        "FreeRTOS": (
            "10.0.1", "MIT", "cores/nRF5/freertos/Source/include/FreeRTOS.h",
            b"2017 Amazon.com", None,
        ),
    },
    "thinknode_m7": {
        "FreeRTOS": (
            "10.5.1", "MIT", "include/freertos", b"2021 Amazon.com",
            "qio_opi/libfreertos.a",
        ),
        "lwIP": (
            "2.2.0d", "BSD-3-Clause", "include/lwip", b"Swedish Institute of Computer Science",
            "lib/liblwip.a",
        ),
        "cJSON": (
            "1.7.19", "MIT", "include/espressif__cjson/cJSON/cJSON.h", b"Dave Gamble",
            "lib/libespressif__cjson.a",
        ),
        "http-parser": (
            "2.7.0", "MIT", "include/http_parser/http_parser.h", b"Joyent, Inc.",
            "lib/libhttp_parser.a",
        ),
    },
}
LINK_PREFIX = {
    "ARM CryptoCell CC310": "CRYS_", "FreeRTOS": "xTaskGetTickCount",
    "lwIP": "lwip_", "cJSON": "cJSON_", "http-parser": "http_parser_",
    "ESP32-CH390": "esp_eth_mac_new_ch390", "Arduino_LPS22HB": "_ZN12LPS22HBClass",
    "MicroNMEA": "_ZN9MicroNMEA", "RAK13800-W5100S": "_ZN10W5100Class",
    "NimBLE": "ble_hs_conn_addrs", "TLSF": "tlsf_",
    "esp_littlefs": "esp_littlefs_", "littlefs": "lfs_",
    "wpa_supplicant": "aes_unwrap", "CayenneLPP": "_ZN10CayenneLPP",
    "Adafruit TinyUSB Library": "tu_fifo_",
    "Adafruit Bluefruit nRF52 Libraries": "_ZN13BLEConnection",
}


def captured(*command, cwd=None):
    return subprocess.check_output(command, text=True, cwd=cwd).strip()


def project_config():
    config = ProjectConfig()
    paths = {name: config.get("platformio", name) for name in ("core_dir", "build_dir")}
    targets = {name: config.get(f"env:{name}", "board") for name in config.envs()
               if name not in ("native", "native_kiss_modem")}
    expected = {BOARDS[board] + role: board for board, roles in BOARD_ROLES.items() for role in roles}
    if targets != expected:
        missing = sorted(expected.keys() - targets.keys())
        unexpected = sorted(name for name, board in targets.items() if expected.get(name, "") != board)
        raise ValueError(f"Firmware target inventory differs: missing {missing}, unexpected or misconfigured {unexpected}")
    return paths, dict(sorted(targets.items()))


def pio_build(target, environment, log_path):
    with log_path.open("w", encoding="utf-8") as log:
        command = ["pio", "run", "-e", target]
        with subprocess.Popen(command, env=environment, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, text=True) as process:
            for line in process.stdout:
                print(line, end="", flush=True)
                log.write(line)
            if process.wait():
                raise subprocess.CalledProcessError(process.returncode, command)
    return log_path.read_text(encoding="utf-8")


def size_report(log):
    resources = {}
    for field in ("RAM", "Flash"):
        match = re.search(rf"{field}:[^\n]*\(used (\d+) bytes from (\d+) bytes\)", log)
        if not match:
            raise ValueError(f"PlatformIO did not report {field} usage")
        used, limit = map(int, match.groups())
        if not 0 < used <= limit:
            raise ValueError(f"{field} usage exceeds the board limit")
        resources[field.lower()] = {"used_bytes": used, "limit_bytes": limit}
    return resources


def installed_packages(log):
    return dict(re.findall(r"^ - ([^ ]+) @ ([^\s]+)", log, flags=re.MULTILINE))


def manifest(directory):
    for filename in ("library.json", "platform.json", "package.json"):
        path = directory / filename
        if path.is_file():
            return json.loads(path.read_text(encoding="utf-8"))
    path = directory / "library.properties"
    if path.is_file():
        return dict(line.strip().split("=", 1) for line in
                    path.read_text(encoding="utf-8").splitlines() if "=" in line)
    return {}


def component(directory, kind, version=None):
    metadata = manifest(directory)
    part = {
        "type": kind,
        "name": metadata.get("name", directory.name),
    }
    if version or metadata.get("version"):
        part["version"] = version or metadata["version"]
    if (directory / ".git").exists():
        commit = captured("git", "rev-parse", "HEAD", cwd=directory)
        part.setdefault("properties", []).append({"name": "git:commit", "value": commit})
        origin = captured("git", "remote", "get-url", "origin", cwd=directory)
        part["externalReferences"] = [{"type": "vcs", "url": origin}]
    else:
        source = metadata.get("repository")
        if isinstance(source, dict) and source.get("url"):
            part["externalReferences"] = [{"type": "vcs", "url": source["url"]}]
        elif metadata.get("url"):
            part["externalReferences"] = [{"type": "website", "url": metadata["url"]}]
    license_name = metadata.get("license")
    if isinstance(license_name, str) and license_name:
        part["licenses"] = [{"license": {"name": license_name}}]
    registry = directory / ".piopm"
    if registry.is_file():
        spec = json.loads(registry.read_text(encoding="utf-8"))["spec"]
        if spec.get("owner"):
            part.setdefault("properties", []).append({
                "name": "platformio:package", "value": f"{spec['owner']}/{spec['name']}",
            })
        if spec.get("uri") and ("externalReferences" not in part or part["name"] == "RAK13800-W5100S"):
            part.setdefault("externalReferences", []).append({"type": "distribution", "url": spec["uri"]})
    return part


def add_notices(archive, directory, prefix, recursive=True):
    for root, folders, files in os.walk(directory):
        folders[:] = sorted(name for name in folders if recursive and not name.startswith("."))
        for name in sorted(files):
            path = Path(root) / name
            if (NOTICE_FILE.fullmatch(name) or path.parent.name.lower() in ("licences", "licenses")) \
                    and not path.is_symlink():
                archive.writestr(stable_zipinfo(f"{prefix}/{path.relative_to(directory).as_posix()}"),
                                 path.read_bytes())


def add_header_notices(archive, directory, prefix):
    """Preserve leading notices, including those after a file description."""
    notices = {}
    if directory.is_file():
        walk = [(directory.parent, [], [directory.name])]
        directory = directory.parent
    else:
        walk = os.walk(directory)
    for root, folders, files in walk:
        folders[:] = sorted(name for name in folders if not name.startswith(".") and name != "examples")
        for name in sorted(files):
            path = Path(root) / name
            if path.is_symlink() or path.suffix not in (".cpp", ".c", ".h", ".hpp"):
                continue
            with path.open("rb") as source:
                header = source.read(16384).removeprefix(b"\xef\xbb\xbf").lstrip()
            while match := re.match(rb"/\*.*?\*/|(?://[^\n]*(?:\n|$))+", header, re.DOTALL):
                if re.search(rb"copyright|licen[cs]e|permission is hereby", match[0], re.I):
                    notices.setdefault(match[0].strip(), []).append(path.relative_to(directory).as_posix())
                header = header[match.end():].lstrip()
    if not notices:
        raise ValueError(f"Missing source notices for {prefix}")
    text = b"\n\n".join(", ".join(names).encode() + b"\n" + notice for notice, names in notices.items())
    archive.writestr(stable_zipinfo(f"{prefix}/SOURCE-NOTICES.txt"), text + b"\n")


def installed_package(core, name, version):
    candidates = [core / "packages" / name, *sorted((core / "packages").glob(f"{name}@*"))]
    roots = [path for path in candidates if (path / "package.json").is_file()]
    if version:
        declared, _, git_prefix = version.partition("+sha.")
        roots = [path for path in roots if manifest(path).get("version") == version or
                 (git_prefix and manifest(path).get("version") == declared and
                  (path / ".git").exists() and
                  captured("git", "rev-parse", "HEAD", cwd=path).startswith(git_prefix))]
    if len(roots) != 1:
        raise ValueError(f"Could not uniquely identify installed package {name} {version or ''}".rstrip())
    return roots[0]


def linked_libraries(core, versions, board, executable):
    package, target = (("toolchain-gccarmnoneeabi", "arm-none-eabi") if board == "rak4631" else
                       ("toolchain-xtensa-esp-elf", "xtensa-esp32s3-elf"))
    toolchain = installed_package(core, package, versions[package])
    nm = toolchain / "bin" / (target + ("-nm.exe" if os.name == "nt" else "-nm"))
    output = captured(str(nm), "--defined-only", str(executable))
    symbols = re.findall(r"^\w+\s+[Tt]\s+(\S+)", output, re.MULTILINE)
    linked = {name for name, prefix in LINK_PREFIX.items() if any(s.startswith(prefix) for s in symbols)}
    bsec = False
    if board == "rak4631":
        linked.difference_update(("esp_littlefs", "littlefs"))
        bsec = bool(re.search(r"^\w+\s+[Tt]\s+bsec_(?:init|do_steps)\b", output, re.MULTILINE))
    if "FreeRTOS" not in linked or (board == "rak4631" and "ARM CryptoCell CC310" not in linked):
        raise ValueError(f"Missing expected SDK symbols in {executable}")
    return linked, bsec


def embedded_components(archive, framework, board):
    for name, (version, license_name, source, _, binary) in EMBEDDED[board].items():
        prefix = f"library/{name}"
        add_header_notices(archive, framework / source, prefix)
        member = f"{prefix}/SOURCE-NOTICES.txt"
        properties = [
            {"name": "meshcore:packaged-in", "value": framework.name},
            {"name": "meshcore:notice", "value": member},
            {"name": "meshcore:notice-sha256", "value": hashlib.sha256(archive.read(member)).hexdigest()},
        ]
        if name == "ARM CryptoCell CC310":
            license_path = framework / NRF_CRYPTO / "nrf_cc310/license.txt"
            license_text = license_path.read_bytes()
            if b"ARM Object Code and Header Files License" not in license_text:
                raise ValueError("Missing ARM CryptoCell object-code license")
            license_member = f"{prefix}/license.txt"
            archive.writestr(stable_zipinfo(license_member), license_text)
            properties.extend((
                {"name": "meshcore:license-notice", "value": license_member},
                {"name": "meshcore:license-notice-sha256", "value": hashlib.sha256(license_text).hexdigest()},
            ))
        if binary:
            properties.extend([
                {"name": "meshcore:sdk-archive", "value": binary},
                {"name": "meshcore:sdk-archive-sha256", "value": sha256(framework / binary)},
            ])
        yield {"type": "library", "name": name, "version": version,
               "licenses": [{"license": {"name": license_name}}], "properties": properties}


def library_inputs(report):
    # The normal build log lists only top-level dependencies.
    paths = json.loads(report.read_text(encoding="utf-8"))
    if not paths:
        raise ValueError("Missing PlatformIO dependencies")
    vendored = {Path("lib/ed25519").resolve(), Path("lib/nrf52").resolve()}
    libraries = {}
    for path in map(Path, paths):
        if path in vendored:
            continue  # Vendored sources are selected by board.
        name = manifest(path).get("name")
        if not name:
            raise ValueError(f"Missing dependency metadata for {path}")
        if libraries.setdefault(name, path) != path:
            raise ValueError(f"Ambiguous dependency {name}")
    return libraries


def write_inventory(directory, stem, board, paths, log, libraries, version, target, git_sha):
    core = Path(paths["core_dir"])
    platform = "nordicnrf52" if board == "rak4631" else "espressif32"
    sources = [(core / "platforms" / platform, "platform", None)]
    versions = installed_packages(log)
    tool_names = {**versions, "tool-scons": None}
    for name, version_label in sorted(tool_names.items()):
        root = installed_package(core, name, version_label)
        sources.append((root, "framework" if name.startswith("framework-") else
                        "application", version_label))
    framework = next(path for path, _, _ in sources if path.name.startswith("framework-arduino"))
    sources.extend((libraries[name], "library", None) for name in sorted(libraries))
    sources.append((Path("lib/ed25519"), "library", None))
    if board == "rak4631":
        sources.append((Path("lib/nrf52"), "library", None))
        if "Adafruit TinyUSB Library" not in libraries:
            sources.append((framework / "libraries/Adafruit_TinyUSB_Arduino", "library", None))
    build_path = Path(paths["build_dir"]) / target
    linked, bsec = linked_libraries(core, versions, board, build_path / "firmware.elf")
    components = []
    with ZipFile(directory / f"{stem}-notices.zip", "w") as archive:
        add_notices(archive, Path("."), "MeshCore", recursive=False)
        archive.writestr(stable_zipinfo(f"MeshCore/{MESHCORE_MIT}"), Path(MESHCORE_MIT).read_bytes())
        if board == "rak4631":
            add_header_notices(archive, Path("variants/rak4631"), "MeshCore/variants/rak4631")
            add_header_notices(archive, Path("src/helpers/sensors"),
                               "MeshCore/src/helpers/sensors")
            for name in ("boards/nrf52840_s140_v6-NOTICE",
                         "boards/nrf52840_s140_v6.ld",
                         "boards/nrf52840_s140_v6_extrafs.ld",
                         "bin/uf2conv/LICENSE.txt",
                         "src/helpers/sensors/RAK12035-Ingo-LICENSE.txt",
                         "src/helpers/sensors/RAK12035-RAKwireless-LICENSE.txt"):
                archive.writestr(stable_zipinfo(f"MeshCore/{name}"), Path(name).read_bytes())
            add_header_notices(
                archive, framework / "libraries/Adafruit_TinyUSB_Arduino/src/common/tusb_fifo.c",
                "framework/TinyUSB")
            add_header_notices(
                archive, framework / "libraries/Bluefruit52Lib/src/BLEConnection.cpp",
                "framework/Bluefruit52Lib")
            components.extend((
                {"type": "library", "name": "RAK12035 soil driver",
                 "licenses": [{"license": {"id": "MIT"}}],
                 "externalReferences": [
                     {"type": "vcs", "url": "https://github.com/Apollon77/I2CSoilMoistureSensor"},
                     {"type": "vcs", "url": "https://github.com/RAKWireless/RAK12035_SoilMoisture"},
                 ]},
                {"type": "application", "name": "Microsoft UF2 converter",
                 "version": "154992f860ab052304fe7758bcad644d7e7c9cd6",
                 "licenses": [{"license": {"id": "MIT"}}],
                 "externalReferences": [{"type": "vcs",
                                         "url": "https://github.com/microsoft/uf2/tree/154992f860ab052304fe7758bcad644d7e7c9cd6"}]},
            ))
            for name in ("Newlib", "Libgloss"):
                components.append({
                    "type": "library", "name": name, "version": "4.4.0",
                    "licenses": [{"license": {"name": f"{name} composite license"}}],
                    "externalReferences": [{"type": "vcs",
                                            "url": "https://sourceware.org/git/newlib-cygwin.git"}],
                    "properties": [{"name": "meshcore:packaged-in",
                                    "value": "toolchain-gccarmnoneeabi"},
                                   {"name": "meshcore:linked", "value": "true"}],
                })
        for path, kind, resolved_version in sources:
            part = component(path, kind, resolved_version)
            for driver in DRIVER_PATCHES[board].get(part["name"], ()):
                patch = f"scripts/patches/{driver}.patch"
                patched = build_path / f"drivers/{driver}.cpp"
                archive.writestr(stable_zipinfo(f"MeshCore/{patch}"), Path(patch).read_bytes())
                if part["name"] != "RadioLib":
                    add_header_notices(archive, patched, f"{kind}/{part['name']}")
                part.setdefault("properties", []).extend([
                    {"name": "meshcore:patch", "value": patch},
                    {"name": "meshcore:patched-source-sha256", "value": sha256(patched)},
                ])
            if part["name"] in ("Crypto", "Adafruit BMP085 Library", "Adafruit BMP280 Library",
                                "Adafruit_VL53L0X", "RAK13800-W5100S", "Arduino_LPS22HB", "nrf52",
                                "CayenneLPP"):
                add_header_notices(archive, path, f"{kind}/{part['name']}")
            if part["name"] == "Adafruit TinyUSB Library":
                part["licenses"] = [{"license": {"id": "MIT"}}]
            if part["name"] == "Arduino_LPS22HB":
                part["licenses"] = [{"license": {"id": "LGPL-2.1-or-later"}}]
            if part["name"] == "MicroNMEA":
                part["licenses"] = [{"license": {"id": "LGPL-2.1-only"}}]
            if part["name"] == "RAK13800-W5100S":
                part.pop("licenses", None)
                part.setdefault("properties", []).append({
                    "name": "meshcore:license-review",
                    "value": "library.json declares GPL-2.0-or-later, LICENSE states LGPL-2.1-or-later. "
                             "Individual files carry additional terms.",
                })
            if part["name"] == "ESP32-CH390" and part["name"] in linked:
                archive.writestr(stable_zipinfo(f"MeshCore/{CH390_PATCH}"), Path(CH390_PATCH).read_bytes())
                archive.writestr(stable_zipinfo("MeshCore/variants/thinknode_m7/ch390-startup-NOTICE"),
                                 Path("variants/thinknode_m7/ch390-startup-NOTICE").read_bytes())
                patched = build_path / "ch390/esp_eth_mac_ch390_arduino.cpp"
                part.setdefault("properties", []).extend([
                    {"name": "meshcore:patch", "value": CH390_PATCH},
                    {"name": "meshcore:patched-source-sha256", "value": sha256(patched)},
                ])
            components.append(part)
            if path.parent == framework / "libraries":
                part.setdefault("properties", []).append({"name": "meshcore:packaged-in", "value": framework.name})
            else:
                add_notices(archive, path, f"{kind}/{part['name']}")
            if part["name"] == "BSEC Software Library":
                part["licenses"] = [{"license": {"id": "BSD-3-Clause"}}]
                part["components"] = [{
                    "type": "library", "name": "Bosch Sensortec BSEC core", "version": "1.4.9.2",
                    "licenses": [{"license": {"name": "Bosch Sensortec BSEC Software License Agreement",
                                              "url": BSEC_TERMS}}],
                    "properties": [{"name": "meshcore:linked", "value": str(bsec).lower()}],
                }]
        if board == "thinknode_m7":
            if "NimBLE" in linked:
                archive.writestr(stable_zipinfo(NIMBLE_NOTICE), Path("variants/thinknode_m7/nimble-NOTICE").read_bytes())
                components.append({
                    "type": "library", "name": "NimBLE", "version": NIMBLE_REV,
                    "externalReferences": [{"type": "vcs", "url": f"https://github.com/espressif/esp-nimble/tree/{NIMBLE_REV}"}],
                    "properties": [{"name": "meshcore:packaged-in", "value": M7_SDK},
                                   {"name": "meshcore:notice", "value": NIMBLE_NOTICE}],
                })
            for name, sdk_version, license_id, source in (
                    ("TLSF",
                     "2867f6883a12920b1969ff9624c0ab0e4185c2ce", "BSD-3-Clause",
                     "https://github.com/espressif/tlsf/tree/2867f6883a12920b1969ff9624c0ab0e4185c2ce"),
                    ("esp_littlefs", "1.22.3", "MIT",
                     "https://github.com/joltwallet/esp_littlefs/tree/v1.22.3"),
                    ("littlefs", None, "BSD-3-Clause",
                     "https://github.com/littlefs-project/littlefs"),
                    ("wpa_supplicant",
                     "5.5.5", "BSD-3-Clause",
                     "https://github.com/espressif/esp-idf/tree/v5.5.5/components/wpa_supplicant"),
            ):
                if name not in linked:
                    continue
                sdk_part = {
                    "type": "library", "name": name,
                    "licenses": [{"license": {"id": license_id}}],
                    "externalReferences": [{"type": "vcs", "url": source}],
                    "properties": [{"name": "meshcore:packaged-in", "value": M7_SDK}],
                }
                if sdk_version:
                    sdk_part["version"] = sdk_version
                components.append(sdk_part)
            framework = installed_package(core, M7_SDK, versions[M7_SDK])
            if not re.search(r"^esp-idf: v5\.5\.5 ", (framework / "versions.txt").read_text(), re.MULTILINE):
                raise ValueError("Unexpected ESP-IDF build")
            for member, path in {
                "framework/framework-arduinoespressif32/LICENSE.md": "licenses/arduino-esp32-LICENSE.md",
                "framework/ESP-IDF/LICENSE": "licenses/esp-idf-LICENSE",
                "MeshCore/licenses/esp_littlefs-LICENSE": "licenses/esp_littlefs-LICENSE",
                "MeshCore/licenses/littlefs-LICENSE": "licenses/littlefs-LICENSE",
            }.items():
                if member not in archive.namelist():
                    archive.writestr(stable_zipinfo(member), Path(path).read_bytes())
            components.append({
                "type": "framework", "name": "ESP-IDF", "version": "5.5.5",
                "licenses": [{"license": {"id": "Apache-2.0"}}],
                "externalReferences": [{"type": "vcs", "url": "https://github.com/espressif/esp-idf/tree/v5.5.5"}],
                "properties": [{"name": "meshcore:packaged-in", "value": framework.name}],
            })
        components.extend(embedded_components(archive, framework, board))
        for part in components:
            name = part["name"]
            if name in LINK_PREFIX:
                part.setdefault("properties", []).append({
                    "name": "meshcore:linked", "value": str(name in linked).lower(),
                })
        missing = linked - {part["name"] for part in components}
        if missing:
            raise ValueError(f"Linked libraries missing from inventory: {sorted(missing)}")
    result = {
        "bomFormat": "CycloneDX",
        "specVersion": "1.6",
        "version": 1,
        "metadata": {
            "component": {
                "type": "firmware",
                "name": f"tannerryan/MeshCore {target}",
                "version": version,
                "licenses": [{"expression": "BSD-2-Clause AND MIT"}],
                "properties": [{"name": "git:commit", "value": git_sha}],
                "externalReferences": [{"type": "vcs", "url": REPOSITORY}],
            },
            "properties": [{"name": "meshcore:sbom:scope", "value":
                            "PlatformIO dependencies, board sources, build packages and selected SDK libraries. "
                            "Linked flags reflect defined text symbols in the application ELF."}],
        },
        "components": components,
    }
    write_json(directory / f"{stem}.cdx.json", result)
    validate_inventory(directory, stem, target, version, git_sha, libraries)
    return bsec


def stable_zipinfo(name, compression=ZIP_DEFLATED):
    info = ZipInfo(name, (1980, 1, 1, 0, 0, 0))
    info.compress_type = compression
    info.external_attr = 0o100644 << 16
    return info


def dfu_contents(source):
    with ZipFile(source) as archive:
        manifest_json = json.loads(archive.read("manifest.json"))["manifest"]
        if set(manifest_json) != {"application", "dfu_version"} or manifest_json["dfu_version"] != 0.5:
            raise ValueError("DFU manifest must describe one application in legacy DFU 0.5 format")
        application = manifest_json["application"]
        expected = {"manifest.json", application["bin_file"], application["dat_file"]}
        if sorted(expected) != sorted(archive.namelist()) or len(expected) != 3:
            raise ValueError("DFU must contain one application, init packet and manifest")
        entries = {}
        for name in sorted(expected):
            if Path(name).name != name or "\\" in name:
                raise ValueError("Unexpected DFU member path")
            entries[name] = archive.read(name)
            if not entries[name]:
                raise ValueError(f"Empty DFU member {name}")
        binary = entries[application["bin_file"]]
        crc = binascii.crc_hqx(binary, 0xffff)
        metadata = {
            "device_type": 0x0052, "device_revision": 0xffff, "application_version": 0xffffffff,
            "softdevice_req": [0x00b6], "firmware_crc16": crc,
        }
        init_packet = struct.pack("<HHIHHH", 0x0052, 0xffff, 0xffffffff, 1, 0x00b6, crc)
        if application.get("init_packet_data") != metadata or entries[application["dat_file"]] != init_packet:
            raise ValueError("DFU init packet or application CRC does not match the RAK4631 format")
        return entries, binary


def write_dfu(source, destination):
    entries, application = dfu_contents(source)
    with ZipFile(destination, "w") as normalized:
        for name, payload in entries.items():
            normalized.writestr(stable_zipinfo(name, ZIP_STORED), payload)
    return application


def validate_uf2(path, flash_limit, application=None):
    if flash_limit > STORAGE_START_NRF - FLASH_START_NRF:
        raise ValueError("M1 application limit overlaps storage")
    data = path.read_bytes()
    if not data or len(data) % 512:
        raise ValueError("Incomplete UF2 image")
    count = len(data) // 512
    payload = bytearray()
    for index in range(count):
        offset = index * 512
        magic1, magic2, flags, addr, size, number, total, family = struct.unpack_from(
            "<8I", data, offset)
        end_magic, = struct.unpack_from("<I", data, offset + 508)
        if (magic1, magic2, end_magic) != (0x0A324655, 0x9E5D5157, 0x0AB16F30):
            raise ValueError("Invalid UF2 magic")
        if (family != 0xADA52840 or flags != 0x2000 or total != count or number != index or
                size != 256 or addr != FLASH_START_NRF + len(payload) or
                addr + size > FLASH_START_NRF + flash_limit):
            raise ValueError("UF2 block lies outside the nRF52840 application format")
        payload.extend(data[offset + 32:offset + 32 + size])
    if application is not None:
        padding = len(payload) - len(application)
        if not 0 <= padding < 256 or payload != application + b"\xff" * padding:
            raise ValueError("nRF52840 DFU and UF2 contain different applications")


def validate_esp_image(data):
    if len(data) < 24 or data[0] != 0xe9 or data[3] >> 4 != 2 or data[12:14] != b"\x09\x00":
        raise ValueError("Expected a 4 MB ESP32-S3 image")
    if not 1 <= data[1] <= 16 or data[23] not in (0, 1):
        raise ValueError("Invalid ESP32-S3 image header")
    offset = 24
    checksum = 0xef
    for _ in range(data[1]):
        if offset + 8 > len(data):
            raise ValueError("Incomplete ESP32-S3 segment header")
        size = struct.unpack_from("<I", data, offset + 4)[0]
        offset += 8
        if size > len(data) - offset:
            raise ValueError("Incomplete ESP32-S3 image segment")
        checksum = reduce(xor, memoryview(data)[offset:offset + size], checksum)
        offset += size
    end = (offset + 16) & ~15
    if end > len(data) or data[end - 1] != checksum:
        raise ValueError("ESP32-S3 image checksum differs")
    if data[23] and data[end:end + 32] != hashlib.sha256(data[:end]).digest():
        raise ValueError("ESP32-S3 image digest differs")
    return end + 32 * data[23]


def validate_esp(app, merged, flash_limit):
    application = app.read_bytes()
    combined = merged.read_bytes()
    if len(application) > flash_limit:
        raise ValueError("ESP32-S3 application exceeds its partition")
    if not APP_OFFSET_M7 <= len(combined) <= FLASH_SIZE_M7:
        raise ValueError("ESP32-S3 merged image is invalid or exceeds flash")
    if validate_esp_image(application) != len(application):
        raise ValueError("Unexpected data after ESP32-S3 application")
    validate_esp_image(combined[:PARTITION_OFFSET_M7])
    partitions = []
    for offset in range(PARTITION_OFFSET_M7, PARTITION_OFFSET_M7 + 0xc00, 32):
        magic, kind, subtype, start, size, label = struct.unpack_from("<HBBII16s", combined, offset)
        if magic == 0xebeb:
            expected_digest = hashlib.md5(combined[PARTITION_OFFSET_M7:offset], usedforsecurity=False).digest()
            if combined[offset + 2:offset + 16] != b"\xff" * 14 or combined[offset + 16:offset + 32] != expected_digest:
                raise ValueError("ESP32-S3 partition table checksum differs")
            break
        if magic != 0x50aa or start < 0x9000 or not size or start + size > FLASH_SIZE_M7:
            raise ValueError("ESP32-S3 merged image has an invalid partition table")
        partitions.append((start, start + size, kind, subtype, label.rstrip(b"\0")))
    else:
        raise ValueError("ESP32-S3 merged image partition table is incomplete")
    partitions.sort()
    if any(first[1] > second[0] for first, second in zip(partitions, partitions[1:])):
        raise ValueError("ESP32-S3 merged image contains overlapping partitions")
    if [(start, end) for start, end, kind, _, _ in partitions if kind == 0] != [
            (APP_OFFSET_M7, APP_OFFSET_M7 + flash_limit)]:
        raise ValueError("ESP32-S3 merged image application partition does not match the board")
    # Arduino LittleFS mounts the spiffs-labelled partition in huge_app.csv.
    for entry in ((0x9000, 0xe000, 1, 2, b"nvs"), (0x310000, 0x3f0000, 1, 0x82, b"spiffs")):
        if entry not in partitions:
            raise ValueError("ESP32-S3 data partition does not match the board")
    if combined[APP_OFFSET_M7:] != application:
        raise ValueError("ESP32-S3 merged image does not contain the built application")
    return application


def write_json(path, value):
    path.write_text(json.dumps(value, indent=2, sort_keys=True) + "\n", encoding="utf-8")


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build_ref(source_dirty):
    if source_dirty:
        return "dirty"
    tags = captured("git", "tag", "--points-at", "HEAD", "--sort=-version:refname", "--list", "v*")
    for tag in tags.splitlines():
        if RELEASE_TAG.fullmatch(tag):
            return tag
    return os.environ.get("FIRMWARE_VERSION") or "dev"


def build_versions(ref):
    if not VERSION.fullmatch(ref):
        raise ValueError("FIRMWARE_VERSION must be 1–32 ASCII letters, digits, periods, hyphens or underscores")
    commit = captured("git", "rev-parse", "--verify", "HEAD^{commit}")
    short = commit[:8]
    return commit, f"{ref}-{short}", f"{ref}+tr.{short}"


def check_identifier(application, firmware_version):
    if firmware_version.encode("ascii") not in application:
        raise ValueError(f"Application is missing firmware identifier {firmware_version}")


def build(paths, board, target):
    source_dirty = Path("platformio.local.ini").exists() or bool(captured("git", "status", "--porcelain"))
    commit, version, firmware_version = build_versions(build_ref(source_dirty))
    if "_companion_radio_" in target and len(firmware_version) > 19:
        print("Warning: companion device info can show only the first 19 characters of the firmware identifier",
              file=sys.stderr)
    stem = f"{target}-{version}"
    epoch = int(os.environ.get("SOURCE_DATE_EPOCH") or captured("git", "show", "-s", "--format=%ct"))
    date = datetime.datetime.fromtimestamp(epoch, datetime.timezone.utc).date().isoformat()
    environment = os.environ.copy()
    environment["SOURCE_DATE_EPOCH"] = str(epoch)
    environment["PLATFORMIO_BUILD_FLAGS"] = " ".join((
        environment.get("PLATFORMIO_BUILD_FLAGS", ""),
        f"-DFIRMWARE_BUILD_DATE='\"{date}\"'",
        f"-DFIRMWARE_VERSION='\"{firmware_version}\"'",
        "-Wl,--undefined=meshcore_firmware_version" if target.endswith("_kiss_modem") else "",
        shlex.quote(f"-ffile-prefix-map={Path.cwd()}=/meshcore"),
        shlex.quote(f"-ffile-prefix-map={paths['core_dir']}=/platformio"),
    )).strip()
    build_path = Path(paths["build_dir"]) / target
    out = Path("out") / target
    out.parent.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=f".{target}-", dir="out") as temp:
        stage = Path(temp)
        report = stage / "libraries.json"
        log = pio_build(target, {**environment, "MESHCORE_LIBRARY_REPORT": str(report.resolve())},
                        stage / "release-build.log")
        libraries = library_inputs(report)
        resources = size_report(log)
        converter = "create_uf2" if board == "rak4631" else "mergebin"
        subprocess.run(["pio", "run", "-e", target, "-t", converter], env=environment, check=True)
        if board == "rak4631":
            application = write_dfu(build_path / "firmware.zip", stage / f"{stem}.zip")
            validate_uf2(build_path / "firmware.uf2", resources["flash"]["limit_bytes"], application)
            shutil.copyfile(build_path / "firmware.uf2", stage / f"{stem}.uf2")
        else:
            app = build_path / "firmware.bin"
            merged = build_path / "firmware-merged.bin"
            application = validate_esp(app, merged, resources["flash"]["limit_bytes"])
            shutil.copyfile(app, stage / f"{stem}.bin")
            shutil.copyfile(merged, stage / f"{stem}-merged.bin")
        check_identifier(application, firmware_version)
        bsec = write_inventory(stage, stem, board, paths, log, libraries, version, target, commit)
        write_json(stage / f"{stem}-build.json", {
            "commit": commit, "version": version, "firmware_version": firmware_version,
            "target": target, "board": board,
            "source_dirty": source_dirty,
            "source_date_epoch": epoch, "platformio": captured("pio", "--version"),
            "size": resources, "packages": installed_packages(log), "libraries": sorted(libraries),
            "bosch_bsec_linked": bsec,
        })
        generated = sorted(stage.glob(f"{stem}*"))
        sums = stage / f"{stem}.sha256"
        sums.write_text("".join(f"{sha256(p)}  {p.name}\n" for p in generated), encoding="utf-8")
        out.mkdir(exist_ok=True)
        for path in [*generated, sums]:
            path.replace(out / path.name)
    print(f"Artifacts written to {out}")


def validate_inventory(directory, stem, target, version, commit, libraries=()):
    inventory = json.loads((directory / f"{stem}.cdx.json").read_text(encoding="utf-8"))
    product = inventory["metadata"]["component"]
    if (inventory.get("bomFormat") != "CycloneDX" or inventory.get("specVersion") != "1.6" or
            not inventory.get("components") or product.get("type") != "firmware" or
            product.get("name") != f"tannerryan/MeshCore {target}" or product.get("version") != version or
            {"name": "git:commit", "value": commit} not in product.get("properties", [])):
        raise ValueError(f"Firmware inventory does not match {target}")
    with ZipFile(directory / f"{stem}-notices.zip") as archive:
        names = archive.namelist()
        required = {"MeshCore/LICENSE", f"MeshCore/{MESHCORE_MIT}"}
        parts = {part["name"]: part for part in inventory["components"]}
        if len(parts) != len(inventory["components"]):
            raise ValueError(f"Duplicate inventory component for {target}")
        missing = set(libraries) - parts.keys()
        if missing:
            raise ValueError(f"Resolved libraries missing from {target} inventory: {sorted(missing)}")
        board = "rak4631" if target.startswith(BOARDS["rak4631"]) else "thinknode_m7"
        if board == "rak4631":
            required.update(("framework/framework-arduinoadafruitnrf52/LICENSE",
                             "framework/framework-arduinoadafruitnrf52/SOURCE-NOTICES.txt",
                             "library/Wire/SOURCE-NOTICES.txt",
                             "library/ARM CryptoCell CC310/license.txt",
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
                             "framework/Bluefruit52Lib/SOURCE-NOTICES.txt"))
            if not {"RAK12035 soil driver", "Microsoft UF2 converter",
                    "Adafruit TinyUSB Library", "Adafruit Bluefruit nRF52 Libraries",
                    "Newlib", "Libgloss"} <= set(parts):
                raise ValueError("Missing vendored M1 components")
            if any(parts[name].get("version") != "4.4.0" for name in ("Newlib", "Libgloss")):
                raise ValueError("Unexpected M1 runtime version")
            if target.endswith("_ethernet") or "RAK13800-W5100S" in parts:
                required.update(("library/RAK13800-W5100S/LICENSE", "library/RAK13800-W5100S/SOURCE-NOTICES.txt"))
        else:
            role = target.removeprefix(BOARDS[board])
            if role == "companion_radio_ble" and "NimBLE" not in parts:
                raise ValueError("Missing NimBLE inventory")
            if not {"TLSF", "esp_littlefs", "littlefs"} <= set(parts):
                raise ValueError("Missing M7 filesystem or allocator inventory")
            if role in ("companion_radio_ble", "companion_radio_wifi", "observer",
                        "repeater", "room_server"):
                if "wpa_supplicant" not in parts:
                    raise ValueError("Missing WPA inventory")
            required.update(("framework/framework-arduinoespressif32/LICENSE.md", "framework/ESP-IDF/LICENSE",
                             "MeshCore/licenses/esp_littlefs-LICENSE", "MeshCore/licenses/littlefs-LICENSE"))
            if target.removeprefix(BOARDS[board]) in ("companion_radio_ble", "companion_radio_ethernet",
                                                      "observer", "repeater", "room_server") or "ESP32-CH390" in parts:
                required.update(("library/ESP32-CH390/LICENSE", "library/ESP32-CH390/NOTICE",
                                 f"MeshCore/{CH390_PATCH}",
                                 "MeshCore/variants/thinknode_m7/ch390-startup-NOTICE"))
        required.update(f"library/{name}/SOURCE-NOTICES.txt" for name in EMBEDDED[board])
        required.add("library/CayenneLPP/SOURCE-NOTICES.txt")
        if "CayenneLPP" not in parts:
            raise ValueError("Missing CayenneLPP inventory")
        expected_linked = {"CayenneLPP"}
        if board == "rak4631":
            expected_linked.update(("Adafruit TinyUSB Library",
                                    "Adafruit Bluefruit nRF52 Libraries"))
        if board == "thinknode_m7":
            expected_linked.update(("TLSF", "esp_littlefs", "littlefs"))
            if "NimBLE" in parts:
                expected_linked.add("NimBLE")
                if (parts["NimBLE"].get("version") != NIMBLE_REV or NIMBLE_NOTICE not in names or
                        archive.read(NIMBLE_NOTICE) != Path("variants/thinknode_m7/nimble-NOTICE").read_bytes()):
                    raise ValueError("Missing or mismatched NimBLE revision or notice")
            if role in ("companion_radio_ble", "companion_radio_wifi", "observer",
                        "repeater", "room_server"):
                expected_linked.add("wpa_supplicant")
        for name in expected_linked:
            properties = {entry["name"]: entry["value"] for entry in parts[name].get("properties", [])}
            if properties.get("meshcore:linked") != "true":
                raise ValueError(f"Missing linked inventory for {name}")
        if (len(set(names)) != len(names) or archive.testzip() is not None or
                any(name not in names or not archive.getinfo(name).file_size for name in required)):
            raise ValueError(f"Invalid or incomplete license notices for {target}")
        if f"MeshCore/{CH390_PATCH}" in required and (
                "ESP32-CH390" not in parts or archive.read(f"MeshCore/{CH390_PATCH}") != Path(CH390_PATCH).read_bytes()):
            raise ValueError(f"Missing or mismatched CH390 patch or inventory for {target}")
        for name, drivers in DRIVER_PATCHES[board].items():
            properties = parts.get(name, {}).get("properties", [])
            for driver in drivers:
                patch = f"scripts/patches/{driver}.patch"
                if ({"name": "meshcore:patch", "value": patch} not in properties or
                        f"MeshCore/{patch}" not in names or archive.read(f"MeshCore/{patch}") != Path(patch).read_bytes()):
                    raise ValueError(f"Invalid {driver} inventory or patch notices for {target}")
        for name, (sdk_version, _, _, copyright_text, binary) in EMBEDDED[board].items():
            part = parts.get(name, {})
            props = {p["name"]: p["value"] for p in part.get("properties", [])}
            member = f"library/{name}/SOURCE-NOTICES.txt"
            notice = archive.read(member)
            if (part.get("version") != sdk_version or props.get("meshcore:notice") != member or
                    props.get("meshcore:linked") not in ("true", "false") or copyright_text not in notice or
                    props.get("meshcore:notice-sha256") != hashlib.sha256(notice).hexdigest() or
                    (binary and (props.get("meshcore:sdk-archive") != binary or
                                 not re.fullmatch("[0-9a-f]{64}", props.get("meshcore:sdk-archive-sha256", ""))))):
                raise ValueError(f"Invalid {name} inventory or license notices for {target}")
        if board == "rak4631":
            part = parts["ARM CryptoCell CC310"]
            props = {p["name"]: p["value"] for p in part.get("properties", [])}
            member = "library/ARM CryptoCell CC310/license.txt"
            license_text = archive.read(member)
            if (props.get("meshcore:license-notice") != member or
                    props.get("meshcore:license-notice-sha256") != hashlib.sha256(license_text).hexdigest() or
                    b"ARM Object Code and Header Files License" not in license_text):
                raise ValueError("Invalid ARM CryptoCell object-code license notice")


def verify_release(targets, tag, directory, metadata_only=False):
    if not RELEASE_TAG.fullmatch(tag):
        raise ValueError("Release tags must use vMAJOR.MINOR.PATCH")
    sha, version, firmware_version = build_versions(tag)
    expected = set()
    for target, board in targets.items():
        stem = f"{target}-{version}"
        image_extensions = (".zip", ".uf2") if board == "rak4631" else (".bin", "-merged.bin")
        images = {stem + ext for ext in image_extensions}
        metadata_files = {stem + ext for ext in (".cdx.json", "-build.json", "-notices.zip")}
        names = images | metadata_files
        sums = stem + ".sha256"
        required = metadata_files if metadata_only else names
        expected.update(required | {sums})
        manifest_lines = (directory / sums).read_text(encoding="utf-8").splitlines()
        digests = dict(line.split("  ", 1)[::-1] for line in manifest_lines)
        if set(digests) != names or len(manifest_lines) != len(names) or any(
                not re.fullmatch(r"[0-9a-f]{64}", digest) for digest in digests.values()):
            raise ValueError(f"Unexpected entries in {sums}")
        for filename in required:
            if digests[filename] != sha256(directory / filename):
                raise ValueError(f"Checksum did not verify for {filename}")
        metadata = json.loads((directory / f"{stem}-build.json").read_text(encoding="utf-8"))
        if metadata["source_dirty"] or metadata.get("firmware_version") != firmware_version or (
                metadata["commit"], metadata["version"], metadata["target"], metadata["board"]) != (
                sha, version, target, board):
            raise ValueError(f"Build metadata does not match the release for {target}")
        if not metadata.get("libraries"):
            raise ValueError(f"Missing dependency metadata for {target}")
        validate_inventory(directory, stem, target, metadata["version"], sha, metadata["libraries"])
        if not metadata_only:
            flash_limit = metadata["size"]["flash"]["limit_bytes"]
            if board == "rak4631":
                _, application = dfu_contents(directory / f"{stem}.zip")
                validate_uf2(directory / f"{stem}.uf2", flash_limit, application)
            else:
                application = validate_esp(directory / f"{stem}.bin", directory / f"{stem}-merged.bin", flash_limit)
            check_identifier(application, firmware_version)
    if expected != {path.name for path in directory.iterdir()}:
        raise ValueError("Release directory contains unexpected assets")
    print(f"Verified artifacts for {len(targets)} targets")


def verify_clean_source(directory):
    """Reject local source changes while ignoring downloaded release assets."""
    try:
        assets = directory.resolve().relative_to(Path.cwd().resolve())
    except ValueError:
        assets = None
    paths = ["."]
    if assets and assets != Path("."):
        paths.append(f":(exclude){assets.as_posix()}/**")
    dirty = captured("git", "status", "--porcelain", "--untracked-files=all", "--", *paths)
    if dirty or Path("platformio.local.ini").exists():
        raise ValueError("Release verification requires a clean source checkout")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    subcommands = parser.add_subparsers(dest="command", required=True)
    listing = subcommands.add_parser("list", help="List buildable firmware")
    listing.add_argument("--json", action="store_true")
    individual = subcommands.add_parser("build-firmware", help="Build one or more targets")
    individual.add_argument("targets", nargs="+")
    subcommands.add_parser("build-firmwares", help="Build every firmware target")
    verify = subcommands.add_parser("verify-release", help="Verify a release directory")
    verify.add_argument("tag")
    verify.add_argument("directory", type=Path)
    verify.add_argument("--metadata-only", action="store_true",
                        help="Verify only the inventory, notices and build record for each target")
    for command in (listing, verify):
        command.add_argument("--prebuilt", action="store_true", help="Limit to the two prebuilt targets")
    validate = subcommands.add_parser("validate-tag", help="Validate a release version tag")
    validate.add_argument("tag")
    args = parser.parse_args()
    if args.command == "validate-tag":
        if not RELEASE_TAG.fullmatch(args.tag):
            raise ValueError("Release tags must use vMAJOR.MINOR.PATCH")
        return
    paths, targets = project_config()
    if getattr(args, "prebuilt", False):
        targets = {name: targets[name] for name in PREBUILT_TARGETS}
    if args.command == "list":
        print(json.dumps(list(targets)) if args.json else "\n".join(targets))
    elif args.command == "verify-release":
        verify_clean_source(args.directory)
        verify_release(targets, args.tag, args.directory, args.metadata_only)
    else:
        selected = getattr(args, "targets", list(targets))
        for target in selected:
            if target not in targets:
                raise ValueError(f"Unknown firmware target {target}")
        for target in selected:
            build(paths, targets[target], target)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, subprocess.CalledProcessError, KeyError, ProjectError) as error:
        sys.exit(str(error))

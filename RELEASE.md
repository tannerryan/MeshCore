# Firmware files and notices

Flashable images are available only from a [local
build](CONTRIBUTING.md#prepare-the-build-tools). The workflow uploads records,
inventories, notices and checksums.

## Check the files

1. Choose the [target for your board and
   role](docs/installation.md#choose-a-target).
2. In `out/<target>/`, match `<target>-<tag>-<sha8>` to `-build.json`. The
   firmware reports `<tag>+tr.<sha8>`. Both use the first eight characters of
   the full `commit`. Check `firmware_version`, `source_dirty` and linked
   components.
3. Run `shasum -a 256 -c FILE.sha256` there with the matching filename. Every
   local file should report `OK`. Metadata downloads lack the listed images.

Local builds use `1.0.0` unless you set `FIRMWARE_VERSION` to the tag. Tags up
to seven characters fit the [companion device
reply](docs/companion_protocol.md#device-reply-0x0d) in full.

[Choose the file and erase setting](docs/installation.md) after backing up.

Use trusted files. Checksums detect changes. The build does not sign images for
device verification or provide rollback protection.

The `.cdx.json` inventory includes build tools and libraries the linker may
omit. For selected components, `meshcore:linked` reports whether the application
ELF contains matching code symbols. The notices ZIP includes the ARM CC310
notice on M1 and FreeRTOS on both boards. M7 also includes lwIP, cJSON and HTTP
parser notices, even for roles that omit them.

## Distribution notices

Keep the [BSD-2-Clause](LICENSE) and [inherited MIT](licenses/meshcore-LICENSE)
terms and disclaimers. The notices ZIP includes `MeshCore/LICENSE` and
`MeshCore/licenses/meshcore-LICENSE`.

- M1 builds linking the Bosch BSEC core are subject to [separate
  terms](https://www.bosch-sensortec.com/en/software-tools/software/previous-bsec-software-versions).
  BSD-3-Clause covers the wrapper only.
- M1 uses the LGPL-2.1-or-later Adafruit nRF52 core, RAK4631 variant and
  Arduino_LPS22HB. Some roles link MicroNMEA under LGPL 2.1. The [W5100S
  manifest](https://github.com/RAKWireless/RAK13800-W5100S/blob/b2d6c7f8d335743845ce419ca4f3f868ff7cdd3a/library.json)
  says GPL-2.0-or-later. Its [license
  file](https://github.com/RAKWireless/RAK13800-W5100S/blob/b2d6c7f8d335743845ce419ca4f3f868ff7cdd3a/LICENSE)
  says LGPL-2.1-or-later. Distribution rights for M1 Ethernet images remain
  unclear.
- M7 uses [Arduino-ESP32](licenses/arduino-esp32-LICENSE.md) and
  [ESP-IDF](licenses/esp-idf-LICENSE). BLE and Ethernet companions, repeater,
  room server and observer use the LGPL-3.0-or-later [CH390
  driver](https://github.com/liamcottle/ESP32-CH390/blob/47b401f1de546118b03c18b5689dedec45871f2d/LICENSE)
  with a [startup patch](variants/thinknode_m7/ch390-startup.patch).

## Rebuild with a modified library

The notices ZIP alone lacks the sources and tools needed to relink. Use the
matching project checkout, including local changes, and the package versions in
the build record.

1. [Build the same target](CONTRIBUTING.md) once. With the default paths,
   dependencies are in `.pio/libdeps/<target>/`. The M1 board core is in
   `~/.platformio/packages/framework-arduinoadafruitnrf52/`.
2. In this build tree, edit a copy of the library at the resolved path. Save
   your changes separately because PlatformIO can reinstall dependencies. For
   M7, the build applies [the CH390
   patch](variants/thinknode_m7/ch390-startup.patch) to the original MAC source.
   Change the patch or its input. The generated file in the build directory is
   replaced on rebuild.
3. Run `./build.sh build-firmware <target>` again. [Check the
   files](#check-the-files) and follow the [installation
   guide](docs/installation.md).

Relinking materials include the library and application sources or applicable
objects, dated changes, patches, build and linker scripts, tools, license texts
and installation information. See [LGPL 2.1 section
6](https://spdx.org/licenses/LGPL-2.1-or-later.html) and [LGPL 3 section
4](https://spdx.org/licenses/LGPL-3.0-or-later.html) for terms covering
modification, relinking and reverse engineering for debugging.

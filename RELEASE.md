# Firmware files and notices

Flashable images are available only from a
[local build](CONTRIBUTING.md#prepare-the-build-tools). The workflow uploads
build records, inventories, notices and checksums.

## Check the files

1. [Choose the target](docs/installation.md#choose-a-target) for your board and
   role. Its files are in `out/<target>/`.
2. Match the target name and commit prefix in the filename and `-build.json`.
   Check `firmware_version` and `source_dirty`. A local build can be dirty.
3. In that directory, run the checksum command with the matching filename.

```sh
shasum -a 256 -c FILE.sha256
```

Every listed file should report `OK`. Metadata-only downloads contain no
flashable image. Local builds use a `<target>-v1.0.0-<sha8>` filename and a
`v1.0.0+tr.<sha8>` firmware identifier unless `FIRMWARE_VERSION` is set.

[Choose the file and erase setting](docs/installation.md) after backing up.

Use trusted files. Checksums detect changes. The build does not sign images for
device verification or provide rollback protection.

The `.cdx.json` file lists identified components. The notices ZIP contains
available license and attribution files.

## Licenses

Fork contributions use [BSD-2-Clause](LICENSE), and inherited MeshCore code
retains its [MIT terms](licenses/meshcore-LICENSE). The project also includes
[Arduino-ESP32](licenses/arduino-esp32-LICENSE.md) and
[ESP-IDF](licenses/esp-idf-LICENSE) license texts.

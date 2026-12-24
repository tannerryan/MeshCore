# Firmware files and notices

Flashable images are available only from a
[local build](CONTRIBUTING.md#prepare-the-build-tools). The workflow uploads
build records, inventories, notices and checksums.

## Check the files

1. [Choose the target](docs/installation.md#choose-a-target) for your board and
   role. Its files are in `out/<target>/`.
2. Match the target name and commit prefix in the filename and `-build.json`.
   Check `firmware_version` and `source_dirty`. A dirty-source build includes
   local changes, so its commit prefix does not identify the exact source.
3. With the complete local bundle, including its images, run the checksum
   command in that directory with the matching filename.

```sh
shasum -a 256 -c FILE.sha256
```

Every listed file should report `OK`. Metadata-only downloads lack the
flashable images listed in the checksum file, so the full check needs a local
bundle. Local builds use a `<target>-v1.0.0-<sha8>` filename and a
`v1.0.0+tr.<sha8>` firmware identifier unless `FIRMWARE_VERSION` is set.

[Choose the file and erase setting](docs/installation.md) before flashing.

Use trusted files. Checksums detect changes. The build does not sign images for
device verification or provide rollback protection.

Local dirty-source artifacts are development builds, not verified releases.
Their checksums confirm file integrity within the bundle, not the origin or
review status of the source changes. Review those changes before installing.

The `.cdx.json` file lists identified components. The notices ZIP contains
available license and attribution files.

## Licenses

Fork contributions use [BSD-2-Clause](LICENSE), and inherited MeshCore code
retains its [MIT terms](licenses/meshcore-LICENSE). The project also includes
[Arduino-ESP32](licenses/arduino-esp32-LICENSE.md) and
[ESP-IDF](licenses/esp-idf-LICENSE) license texts.

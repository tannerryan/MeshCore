# Firmware files and notices

Download prebuilt firmware from the
[latest release](https://github.com/tannerryan/MeshCore/releases/latest)
or [build it locally](CONTRIBUTING.md#prepare-the-build-tools).

## Check the files

1. [Choose the target](docs/installation.md#choose-a-target) for your board and
   role. Download all six files for that target into one directory. Local
   builds put them in `out/<target>/`.
2. Match the target name and commit prefix in the filename and `-build.json`.
   Check `firmware_version` and `source_dirty`. If `source_dirty` is true,
   review local changes before installing. The commit alone cannot identify
   the source of that development build.
3. Run the checksum command in that directory with the matching filename.

```sh
shasum -a 256 -c FILE.sha256
```

Every listed file should report `OK`. Use a trusted source. Checksums detect changes
within a bundle. The build provides no device signature verification or
rollback protection.

Local builds use `<target>-v1.0.0-<sha8>` filenames and a `v1.0.0+tr.<sha8>`
firmware identifier. Set `FIRMWARE_VERSION` before building to replace `v1.0.0`
with 1 to 32 ASCII characters. Start with a letter or digit. Subsequent
characters can also be periods, hyphens or underscores.
`SOURCE_DATE_EPOCH` sets the UTC build date in Unix seconds and defaults to
the commit timestamp.

[Choose the file and erase setting](docs/installation.md) before flashing.

## Licenses

Fork contributions use [BSD-2-Clause](LICENSE), and inherited MeshCore code
retains its [MIT terms](licenses/meshcore-LICENSE). The `.cdx.json` file lists
components. The notices ZIP contains available licenses and attributions,
including the [Arduino-ESP32](licenses/arduino-esp32-LICENSE.md) and
[ESP-IDF](licenses/esp-idf-LICENSE) license texts.

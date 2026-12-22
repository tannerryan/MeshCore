#!/usr/bin/python3

# Adds PlatformIO post-processing to merge all the ESP flash images into a single image.

Import("env")

firmware_bin = "${BUILD_DIR}/${PROGNAME}.bin"
merged_bin = "${BUILD_DIR}/${PROGNAME}-merged.bin"


def merge_bin_action(source, target, env):
    flash_images = [
        *(f'"{item}"' for item in env.Flatten(env.get("FLASH_EXTRA_IMAGES", []))),
        "$ESP32_APP_OFFSET",
        f'"{source[0].get_abspath()}"',
    ]
    merge_cmd = " ".join(
        [
            '"$OBJCOPY"',
            "--chip",
            "esp32s3",
            "merge-bin",
            "-o",
            f'"{merged_bin}"',
            *flash_images,
        ]
    )
    return env.Execute(merge_cmd)


env.AddCustomTarget(
    name="mergebin",
    dependencies=firmware_bin,
    actions=merge_bin_action,
    title="Merge binary",
    description="Build combined image",
    always_build=True,
)

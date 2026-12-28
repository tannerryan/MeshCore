"""Apply driver fixes to build-local copies of the pinned sources."""

from os.path import relpath
from pathlib import Path
from shutil import copyfile
from subprocess import run

Import("env")


def apply_driver_patch(target, source, env):
    output = Path(target[0].get_abspath())
    output.parent.mkdir(parents=True, exist_ok=True)
    copyfile(source[0].get_abspath(), output)
    run(
        ["git", "apply", "--no-index", "--unsafe-paths",
         f"--directory={output.parent}", source[1].get_abspath()],
        cwd=env.subst("$PROJECT_DIR"),
        check=True,
    )


def patched_source(build_env, node):
    original = node.srcnode()
    path = Path(original.get_abspath())
    if path.name == "esp_eth_mac_ch390_arduino.cpp":
        patch = build_env.File("$PROJECT_DIR/variants/thinknode_m7/ch390-startup.patch")
        folder = "ch390"
    else:
        patch = build_env.File(f"$PROJECT_DIR/scripts/patches/{path.stem}.patch")
        folder = "drivers"
    output = build_env.File(f"$BUILD_DIR/{folder}/{path.name}")
    generated_dir = Path(output.get_abspath()).parent
    # Keep quoted includes relative to the unmodified driver headers.
    build_env.AppendUnique(CPPPATH=[str(path.parent)])
    relative_dir = relpath(generated_dir, build_env.subst("$PROJECT_DIR"))
    build_env.AppendUnique(CXXFLAGS=[
        f"-ffile-prefix-map={generated_dir}=/meshcore/{folder}",
        f"-ffile-prefix-map={relative_dir}=/meshcore/{folder}",
    ])
    return build_env.Command(output, [original, patch], apply_driver_patch)[0]


if env.subst("$BOARD") == "rak4631":
    env.AddBuildMiddleware(patched_source, "*/framework-arduinoadafruitnrf52/cores/nRF5/Uart.cpp")
    env.AddBuildMiddleware(patched_source, "*/framework-arduinoadafruitnrf52/libraries/Wire/Wire_nRF52.cpp")
    env.AddBuildMiddleware(patched_source, "*/RadioLib/src/modules/SX126x/SX126x.cpp")
    env.AddBuildMiddleware(patched_source, "*/RadioLib/src/modules/SX126x/SX126x_config.cpp")
else:
    env.AddBuildMiddleware(patched_source, "*/RadioLib/src/modules/LR11x0/LR11x0.cpp")
    env.AddBuildMiddleware(patched_source, "*/ESP32-CH390/src/esp_eth_mac_ch390_arduino.cpp")

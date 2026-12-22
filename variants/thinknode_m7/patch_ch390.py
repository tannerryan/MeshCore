"""Build the pinned CH390 MAC with the M7 startup fix."""

from os.path import relpath
from pathlib import Path
from shutil import copyfile
from subprocess import run

Import("env")


def apply_ch390_patch(target, source, env):
    output = Path(target[0].get_abspath())
    output.parent.mkdir(parents=True, exist_ok=True)
    copyfile(source[0].get_abspath(), output)
    run(
        ["git", "apply", "--no-index", "--unsafe-paths",
         f"--directory={output.parent}", source[1].get_abspath()],
        cwd=env.subst("$PROJECT_DIR"),
        check=True,
    )


def patched_ch390_source(build_env, node):
    original = node.srcnode()
    patch = build_env.File("$PROJECT_DIR/variants/thinknode_m7/ch390-startup.patch")
    output = build_env.File("$BUILD_DIR/ch390/esp_eth_mac_ch390_arduino.cpp")
    generated_dir = Path(output.get_abspath()).parent
    # SCons can pass an absolute or project-relative path for the generated file.
    relative_dir = relpath(generated_dir, build_env.subst("$PROJECT_DIR"))
    build_env.AppendUnique(CXXFLAGS=[
        f"-ffile-prefix-map={generated_dir}=/meshcore/ch390",
        f"-ffile-prefix-map={relative_dir}=/meshcore/ch390",
    ])
    return build_env.Command(output, [original, patch], apply_ch390_patch)[0]


env.AddBuildMiddleware(patched_ch390_source, "*/ESP32-CH390/src/esp_eth_mac_ch390_arduino.cpp")

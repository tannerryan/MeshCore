# Build and test the firmware

## Prepare the build tools

Use a complete Git checkout of this fork, including local changes you intend to
build. Install Python 3.11 or newer and Bash. In a terminal, change to the
folder containing `platformio.ini`. These commands install PlatformIO in an
isolated environment and list the available targets.

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install --only-binary :all: --require-hashes -r requirements-build.txt
./build.sh list
```

Activate the environment again with `. .venv/bin/activate` in a new shell.

## Build an image

1. Find the [target for your board and role](docs/installation.md#choose-a-target).
2. Run `./build.sh build-firmware <target>` with the exact target name. For example,
   run `./build.sh build-firmware ThinkNode_M7_observer`. You can supply several
   names or use `./build.sh build-firmwares` for all targets. The first build
   downloads toolchains and libraries.
3. [Check the files](RELEASE.md#check-the-files) in `out/<target>/`, for example
   `out/ThinkNode_M7_observer/`. An incremental compile with `pio run -e <target>`
   skips packaging.

## Run the tests

Use a C++ compiler for native tests. MQTT tests require C99, C++17, OpenSSL
headers and libcrypto. CI uses Clang 18 with compiler-rt for fuzzing. Set
`OPENSSL_PREFIX` to the OpenSSL installation directory if the compiler cannot
find them.

```sh
pio test -e native -e native_kiss_modem
python -m unittest discover -s scripts -p 'test_*.py'
python test/observer_wire/run.py
```

For changes to radio or network behavior, include the target, steps to reproduce
and [device checks](test/HARDWARE.md) you ran. Remove keys and credentials from
logs.

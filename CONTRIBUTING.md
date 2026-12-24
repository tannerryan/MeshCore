# Build and test the firmware

## Prepare the build tools

From a complete checkout, install Python 3.11 or newer and Bash. In the project
directory, create a build environment and list the targets.

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install --only-binary :all: --require-hashes -r requirements-build.txt
./build.sh list
```

In a new shell, activate the environment again with
`. .venv/bin/activate`.

## Build an image

Choose a [target for your board and role](docs/installation.md#choose-a-target)
and build it. Replace the example target as needed.

```sh
./build.sh build-firmware ThinkNode_M7_observer
```

The first build downloads dependencies. Files appear in `out/<target>/`.
[Check the files](RELEASE.md#check-the-files) before installation. To build all
21 targets, run the following.

```sh
./build.sh build-firmwares
```

## Run the tests

Give each shared C++ declaration, local definition and test case one concise
Doxygen sentence about its behavior or invariant.

Use a C++ compiler for native tests. MQTT tests require C99, C++17, OpenSSL
headers and libcrypto. CI uses Clang 22 with compiler-rt for fuzzing. Set
`OPENSSL_PREFIX` to the OpenSSL installation directory if the compiler cannot
find them.

```sh
pio test -e native -e native_kiss_modem
python -m unittest discover -s scripts -p 'test_*.py'
python test/observer_wire/run.py
```

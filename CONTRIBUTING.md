# Build and test the firmware

## Prepare the build tools

Install Git, Bash and Python 3.11 or newer. In a Git checkout of
[tannerryan/MeshCore](https://github.com/tannerryan/MeshCore), create a build
environment and list the targets.

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install --only-binary :all: --require-hashes \
  -r requirements-build.txt
./build.sh list
```

In a new shell, activate the environment again with
`. .venv/bin/activate`.

## Build an image

To build a release, check out its tag first, for example
`git switch --detach v1.0.0`. The build detects the version automatically.
Untagged commits use `dev`. Local changes use `dirty`.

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

## CI builds

Pushes to `main` and pull requests build `RAK_4631_companion_radio_ble` and
`ThinkNode_M7_repeater`. Manual runs and version tags build and retain all
21 packages. All runs include native, sanitizer, Python and observer wire
checks.

After tests and verification pass, a `vMAJOR.MINOR.PATCH` tag push creates a
draft with the M1 companion DFU ZIP, M7 repeater merged BIN and their records.
Review and publish the draft on GitHub. Build other roles locally.

## Run the tests

Native tests require a C++17 compiler. MQTT tests also need a C99 compiler,
OpenSSL headers and libcrypto. If the compiler cannot find OpenSSL, set
`OPENSSL_PREFIX` to its installation directory. Run the wire checks with
Python assertions enabled. The sanitizer job also checks room delivery on
this fork and runs the packet and advertisement fuzz tests with Clang 22
and compiler-rt.

```sh
pio test -e native -e native_kiss_modem
python -m unittest discover -s scripts -p 'test_*.py'
python test/observer_wire/run.py
python test/room_delivery/run.py --require-delivery
```

"""Exercise the M1 BLE and companion handoff paths with a host BLE stack."""

import os
from pathlib import Path
import re
import shlex
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parent.parent
FIXTURE = ROOT / "test" / "companion_ble"


def companion_methods():
    """Compile the selected production handlers against the fixture's app state."""
    source = (ROOT / "examples/companion_radio/MyMesh.cpp").read_text()

    def extract(pattern):
        match = re.search(pattern, source, re.MULTILINE | re.DOTALL)
        if not match:
            raise ValueError(f"Missing production code matching {pattern}")
        return match.group(0)

    commands = ["CMD_GET_CONTACTS", "CMD_GET_DEVICE_TIME", "CMD_SYNC_NEXT_MESSAGE"]
    constants = commands + [
        "RESP_CODE_ERR", "RESP_CODE_CONTACTS_START", "RESP_CODE_CONTACT",
        "RESP_CODE_END_OF_CONTACTS", "RESP_CODE_CURR_TIME",
        "RESP_CODE_NO_MORE_MESSAGES", "ERR_CODE_BAD_STATE",
    ]
    definitions = [extract(rf"^#define {constant}[^\S\n][^\n]*") for constant in constants]
    handlers = [
        extract(rf"^  \}} else if \(cmd_frame\[0\] == {command}\)[^\n]*\n.*?(?=^  \}} else if)")
        for command in commands
    ]
    methods = [
        extract(rf"^void MyMesh::{method}\([^\n]*\{{\n.*?^\}}")
        for method in ("writeErrFrame", "checkSerialInterface")
    ]
    return "\n".join([
        *definitions,
        "void MyMesh::handleCmdFrame(size_t len) {\n  if (false) {",
        *handlers,
        "  }\n}",
        *methods,
    ])


class BleHandoffTest(unittest.TestCase):
    """Run the same production adapter against deterministic notification results."""

    def test_handoff(self):
        with tempfile.TemporaryDirectory(prefix="meshcore-ble-handoff-") as temporary:
            directory = Path(temporary)
            (directory / "companion.inc").write_text(companion_methods())
            binary = directory / "ble_handoff"
            subprocess.run(
                [
                    os.environ.get("CXX", "c++"), "-std=c++17", "-g",
                    *shlex.split(os.environ.get("CXXFLAGS", "")), "-UNDEBUG",
                    f"-I{directory}", f"-I{FIXTURE / 'host'}",
                    f"-I{ROOT / 'src'}", f"-I{ROOT / 'test' / 'mocks'}",
                    FIXTURE / "fixtures.cpp", ROOT / "src/helpers/nrf52/SerialBLEInterface.cpp",
                    "-o", binary,
                ],
                check=True,
            )
            for case in (
                "transient", "persistent", "ordinary", "tick-zero",
                "tracked-refusal", "partial", "partial-predecessor", "reconnect", "mtu",
            ):
                with self.subTest(case=case):
                    subprocess.run([binary, case], check=True)

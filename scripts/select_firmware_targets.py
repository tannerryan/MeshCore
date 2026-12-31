"""Select GitHub Actions firmware targets from the buildable target list."""

from fnmatch import fnmatchcase
import json
import os
from pathlib import Path
import re
import subprocess
import sys


DEFAULTS = {"RAK_4631_companion_radio_ble", "ThinkNode_M7_repeater"}
COMMIT = re.compile(r"[0-9a-f]{40}")
SHARED_SOURCE_NAMES = {
    "src": {"Dispatcher", "Identity", "Mesh", "MeshCore", "Packet", "Utils", "armstubs"},
    "src/helpers": {
        "AdvertDataHelpers", "AirtimePrefs", "ArduinoHelpers", "AutoDiscoverRTCClock", "ChannelDetails",
        "CommonGpsPrefs", "CommonRadioPrefs", "ConfigSerializer", "ContactInfo", "FileSnapshot", "GPSLocHelper",
        "IdentityStore", "LoRaProfile", "LoRaStorage", "MeshEventListener", "MonotonicMillis", "PacketLog",
        "RTC_RX8130CE", "RefCountedDigitalPin", "RoutingPolicy", "SensorManager", "SettingsValidation",
        "SimpleMeshTables", "StaticPoolPacketManager", "TransportKeyStore", "TxtDataHelpers", "UTF8Helpers",
    },
}
ROLE_RULES = (
    (("examples/companion_radio/", "src/helpers/CompanionNodePrefs.h", "src/helpers/ArduinoSerialInterface.",
      "src/helpers/MultiSerialInterface.h"), ("*_companion_radio_*",)),
    (("examples/kiss_modem/",), ("*_kiss_modem",)),
    (("examples/simple_repeater/",), ("*_repeater*", "ThinkNode_M7_observer")),
    (("examples/simple_room_server/",), ("*_room_server*",)),
    (("examples/simple_secure_chat/",), ("RAK_4631_terminal_chat",)),
    (("examples/simple_sensor/",), ("RAK_4631_sensor",)),
    (("src/helpers/BaseChatMesh.", "src/helpers/ContactSnapshot.h"),
     ("*_companion_radio_*", "RAK_4631_terminal_chat", "RAK_4631_sensor")),
    (("src/helpers/ClientACL.", "src/helpers/CommonCLI.", "src/helpers/RegionMap.",
      "src/helpers/ReplyEchoGuard.h", "src/helpers/StatsFormatHelper.h"),
     ("*_repeater*", "*_room_server*", "RAK_4631_sensor", "ThinkNode_M7_observer")),
    (("src/helpers/observer/",), ("ThinkNode_M7_observer", "ThinkNode_M7_room_server")),
    (("variants/thinknode_m7/ThinkNodeM7Ethernet.h",),
     ("ThinkNode_M7_observer", "ThinkNode_M7_room_server", "ThinkNode_M7_companion_radio_ble",
      "ThinkNode_M7_companion_radio_ethernet")),
    (("src/helpers/bridges/", "src/helpers/AbstractBridge.h"), ("RAK_4631_repeater_bridge_rs232_*",)),
    (("src/helpers/esp32/SerialBLEInterface.", "variants/thinknode_m7/nimble-NOTICE"),
     ("ThinkNode_M7_companion_radio_ble",)),
    (("src/helpers/nrf52/SerialBLEInterface.",), ("RAK_4631_companion_radio_ble",)),
    (("src/helpers/ethernet/RAK13800/", "src/helpers/nrf52/Ethernet"), ("RAK_4631_*_ethernet",)),
    (("src/helpers/ethernet/ch390/",), ("ThinkNode_M7_companion_radio_ble", "ThinkNode_M7_*_ethernet")),
    (("src/helpers/ethernet/",), ("*_ethernet", "ThinkNode_M7_companion_radio_ble")),
    (("src/helpers/LocalListener.h",),
     ("*_ethernet", "ThinkNode_M7_companion_radio_ble", "ThinkNode_M7_companion_radio_wifi")),
    (("src/helpers/TcpSerialInterface.",),
     ("*_companion_radio_ethernet", "ThinkNode_M7_companion_radio_ble", "ThinkNode_M7_companion_radio_wifi")),
    (("src/helpers/wifi/",), ("ThinkNode_M7_companion_radio_ble", "ThinkNode_M7_companion_radio_wifi")),
    (("src/helpers/ui/companion-new/",), ("RAK_4631_companion_radio_*",)),
    (("src/helpers/ui/companion-orig/",), ("ThinkNode_M7_companion_radio_*",)),
    (("src/helpers/ui/server/",), ("RAK_4631_repeater*", "RAK_4631_room_server*", "RAK_4631_sensor")),
    (("variants/rak4631/", "src/helpers/nrf52/", "src/helpers/NRF52Board."), ("RAK_4631_*",)),
    (("variants/thinknode_m7/", "src/helpers/esp32/", "src/helpers/ESP32Board."), ("ThinkNode_M7_*",)),
)


def changed_paths(event_name, event):
    """Read names from the PR merge base or the push's before and after commits."""
    if event_name == "pull_request":
        pull_request = event["pull_request"]
        before, after = pull_request["base"]["sha"], pull_request["head"]["sha"]
    else:
        before, after = event["before"], event["after"]
    if any(not COMMIT.fullmatch(sha) or sha == "0" * 40 for sha in (before, after)):
        raise ValueError("Missing comparison commit")
    if event_name == "pull_request":
        before = subprocess.check_output(
            ["git", "merge-base", before, after], stderr=subprocess.DEVNULL, text=True,
        ).strip()
        if not COMMIT.fullmatch(before):
            raise ValueError("Missing PR merge base")
    paths = subprocess.check_output(
        ["git", "diff", "--name-only", "--no-renames", "-z", before, after, "--"], stderr=subprocess.DEVNULL,
    )
    return [os.fsdecode(path) for path in paths.split(b"\0") if path]


def select_targets(targets, paths):
    """Add specialized builds for paths with known board or role impact."""
    if not DEFAULTS <= set(targets):
        return targets
    selected = DEFAULTS.copy()
    for path in paths:
        if path.endswith((".ini", ".patch", ".ld", ".py")) and not path.startswith(("docs/", "test/")):
            return targets
        for prefixes, patterns in ROLE_RULES:
            if path.startswith(prefixes):
                selected.update(target for target in targets if any(fnmatchcase(target, pattern) for pattern in patterns))
                break
        else:
            if path.startswith(("docs/", "test/")) or path in ("README.md", "CONTRIBUTING.md", "SECURITY.md"):
                continue
            source = Path(path)
            if source.suffix in (".cpp", ".h") and source.stem in SHARED_SOURCE_NAMES.get(source.parent.as_posix(), ()):
                continue
            return targets
    return [target for target in targets if target in selected]


def workflow_targets(targets, event_name, ref_type, event_path):
    """Use the full matrix when event metadata or Git history is insufficient."""
    if ref_type == "tag" or event_name not in ("pull_request", "push"):
        return targets
    try:
        event = json.loads(Path(event_path).read_text(encoding="utf-8"))
        return select_targets(targets, changed_paths(event_name, event))
    except (OSError, ValueError, KeyError, TypeError, subprocess.CalledProcessError):
        return targets


if __name__ == "__main__":
    print(json.dumps(workflow_targets(json.load(sys.stdin), os.environ.get("GITHUB_EVENT_NAME"),
                                      os.environ.get("GITHUB_REF_TYPE"), os.environ.get("GITHUB_EVENT_PATH"))))

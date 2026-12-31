#!/usr/bin/env python3
"""Build and check observer messages with a host OpenSSL adapter for the ESP SDK."""

import base64
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
ED25519 = ROOT / "lib" / "ed25519"
IDENTIFIER = "v1.0.0+tr.0ec90837"


def build_fixture(directory):
    openssl = os.environ.get("OPENSSL_PREFIX")
    headers = [f"-I{ROOT / 'src'}", f"-I{HERE / 'host'}", f"-I{ROOT / 'test' / 'mocks'}", f"-I{ED25519}"]
    link = ["-lcrypto"]
    if openssl:
        headers.insert(0, f"-I{openssl}/include")
        link.insert(0, f"-L{openssl}/lib")

    objects = []
    for name in ("fe", "ge", "key_exchange", "keypair", "sc", "sha512", "sign", "verify"):
        obj = directory / f"{name}.o"
        subprocess.run(
            [os.environ.get("CC", "cc"), "-std=c99", "-O2", "-c", ED25519 / f"{name}.c", "-o", obj],
            check=True,
        )
        objects.append(obj)

    fixture = directory / "observer-wire"
    subprocess.run(
        [
            os.environ.get("CXX", "c++"), "-std=c++17", "-O2", *headers,
            f'-DFIRMWARE_VERSION="{IDENTIFIER}"',
            HERE / "fixtures.cpp", ROOT / "src" / "Identity.cpp", ROOT / "src" / "Packet.cpp",
            ROOT / "src" / "Utils.cpp", ROOT / "src/helpers/AdvertDataHelpers.cpp",
            ROOT / "src/helpers/observer/ObserverWire.cpp",
            *objects, *link, "-o", fixture,
        ],
        check=True,
    )
    return subprocess.check_output([fixture], text=True).splitlines()


def check_output(lines):
    # Golden token bytes from agessaman/MeshCore at 70078b0b7efc122b9aee7dba568d94f84151a8a8.
    # Source: test/test_jwt_helper/test_jwt_helper.cpp
    tokens = json.loads((HERE / "tokens.json").read_text())
    assert lines[:2] == [tokens["minimal"], tokens["all_claims"]]

    claims = json.loads(base64.urlsafe_b64decode(lines[2].split(".")[1] + "=="))
    received, transmitted, raw, online, offline, empty, nearby, full = map(json.loads, lines[3:])
    name = 'Mesh "site" \\ \n café\x01'
    raw_hex = "0F3412785642ABCD01EF9AB2C3D4"
    key = "79B5562E8FE654F94078B112E8A98BA7901F853AE695BED7E0E3910BAD049664"
    timestamp = "2023-11-14T22:13:20.123000+00:00"
    origin = {"origin": name, "origin_id": key, "timestamp": timestamp}
    packet_hash = hashlib.sha256(bytes.fromhex("039AB2C3D4")).hexdigest()[:16].upper()
    common_packet = {
        **origin,
        "type": "PACKET",
        "radio": "910.525024,62.5,7,5",
        "time": "22:13:20",
        "date": "14/11/2023",
        "len": "14",
        "packet_type": "3",
        "route": "D",
        "payload_len": "4",
        "hash": packet_hash,
        "raw": raw_hex,
        "path": ["abcd", "01ef"],
    }
    assert received == {**common_packet, "direction": "rx", "SNR": "12.5", "RSSI": "-65", "score": "234"}
    assert transmitted == {**common_packet, "direction": "tx"}
    assert raw == {**origin, "type": "RAW", "data": raw_hex}
    common_status = {
        **origin,
        "model": "Elecrow ThinkNode M7",
        "firmware_version": IDENTIFIER,
        "radio": "800.125,62.5,7,5",
        "client_version": "meshcore/" + IDENTIFIER,
    }
    assert claims["client"] == online["client_version"]
    assert claims["publicKey"] == online["origin_id"]
    assert offline == {**common_status, "status": "offline", "repeat": "off"}
    assert online == {
        **common_status,
        "status": "online",
        "repeat": "on",
        "stats": {
            "uptime_secs": 42,
            "packets_received": 7,
            "packets_sent": 4,
            "battery_mv": 0,
            "errors": 8,
            "tx_air_secs": 12,
            "rx_air_secs": 34,
            "recv_errors": 5,
            "noise_floor": -119,
            "reset_reason": "poweron",
            "heap_largest": 19000,
            "mqtt_slots_up": 1,
            "mqtt_slots_total": 2,
            "mqtt_connect_failures": 4,
            "mqtt_outage_secs": 90,
            "internal_heap": 50000,
            "heap_min": 30000,
            "queue_len": 2,
        },
    }

    neighbor_origin = {
        **origin,
        "queried_neighbors": 0,
        "self": {"scopes": "", "default_scope": ""},
    }
    assert empty == {**neighbor_origin, "total_neighbors": 0, "truncated": False, "neighbors": []}
    assert nearby == {
        **neighbor_origin,
        "total_neighbors": 2,
        "truncated": False,
        "neighbors": [
            {"pubkey": key, "snr": -3.25, "heard_secs_ago": 1, "scopes": "", "status": "unqueried"},
            {"pubkey": "22" * 32, "snr": 2.5, "heard_secs_ago": None, "scopes": "", "status": "unqueried"},
        ],
    }
    assert full == {
        **neighbor_origin,
        "total_neighbors": 20,
        "truncated": True,
        "neighbors": [
            {"pubkey": f"{value:02X}" * 32, "snr": -12.5, "heard_secs_ago": value,
             "scopes": "", "status": "unqueried"}
            for value in range(21, 1, -1)
        ],
    }


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("Observer wire checks require assertions. Run Python without optimization.")
    with tempfile.TemporaryDirectory(prefix="meshcore-observer-wire-") as temporary:
        check_output(build_fixture(Path(temporary)))
    print("Observer wire fixture passed")

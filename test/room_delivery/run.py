#!/usr/bin/env python3
"""Exercise room delivery with production role methods and a simulated radio."""

import argparse
import os
from pathlib import Path
import shlex
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent


def between(text, start, stop):
    """Read through the marker immediately before the end of a section."""
    offset = text.index(start)
    return text[offset:text.index(stop, offset)]


def method(text, signature):
    """Read one complete, top-level C++ method as written in the source file."""
    return between(text, signature, "\n}") + "\n}"


def generate(source, peer_source, scratch, stock):
    """Extract production role methods whose other dependencies need Arduino."""
    room = (source / "examples/simple_room_server/MyMesh.cpp").read_text()
    header = (source / "examples/simple_room_server/MyMesh.h").read_text()
    cli = (source / "src/helpers/CommonCLI.cpp").read_text()
    client = (peer_source / "src/helpers/BaseChatMesh.cpp").read_text()
    definitions = between(room, "#define REPLY_DELAY_MILLIS", "/// Binary status")
    definitions += between(header, "#ifndef MAX_UNSYNCED_POSTS", "/// Room server")
    methods = [
        between(room, "void MyMesh::reconcileSync", "mesh::Packet *MyMesh::createSelfAdvert"),
        between(room, "void MyMesh::onAnonDataRecv", "MyMesh::MyMesh("),
        # Host roles have no packet log filesystem.
        "\n".join(line for line in between(
            room, "void MyMesh::logTx", "int MyMesh::calcRxDelay"
        ).splitlines() if not line.strip().startswith("if (_logging) _logging = packet_log::record(")),
        method(room, "bool MyMesh::saveFilter"),
        method(client, "void BaseChatMesh::sendAckTo"),
        method(client, "int BaseChatMesh::sendLogin"),
        method(client, "mesh::Packet* BaseChatMesh::composeMsgPacket"),
    ]
    if not stock:
        companion = (source / "examples/companion_radio/MyMesh.cpp").read_text()
        definitions += "\n".join(line for line in companion.splitlines() if line.startswith((
            "#define RESP_CODE_CONTACT_MSG_RECV", "#define RESP_CODE_CHANNEL_MSG_RECV",
            "#define RESP_CODE_CHANNEL_DATA_RECV", "#define PUSH_CODE_MSG_WAITING",
        ))) + "\n"
        methods += [method(companion, signature).replace("MyMesh::", "BaseChatMesh::", 1)
                    for signature in (
                        "bool MyMesh::Frame::isChannelMsg", "bool MyMesh::Frame::isSignedPost",
                        "void MyMesh::finishInboxReply", "bool MyMesh::addToOfflineQueue",
                        "bool MyMesh::queueMessage", "void MyMesh::armRoomRetry",
                        "bool MyMesh::retryDuplicatePeerText", "bool MyMesh::claimSignedPostRetry",
                    )]
        methods += [method(client, signature) for signature in (
            "ContactInfo* BaseChatMesh::uniqueInboxRoom", "void BaseChatMesh::commitRoomHandoff",
            "void BaseChatMesh::ackSignedPost", "void BaseChatMesh::onPeerTextRetry",
        )]

    implementation = {
        "definitions.inc": definitions,
        "roles.inc": "\n\n".join(methods),
        "read_only.inc": between(cli, '  if (memcmp(config, "allow.read.only "', "  } else if") + "  }",
        "push_loop.inc": between(
            room,
            "  if (!acl.getNumClients()) next_push",
            "  if (_radio->txAllowed() && _prefs.flood_advert_interval",
        ),
        "signed_post.inc": (
            between(client, "    data[len] = 0", "    } else if (flags == TXT_TYPE_PLAIN)")
            + between(
                client,
                "    } else if (flags == TXT_TYPE_SIGNED_PLAIN) {",
                '    } else {\n      MESH_DEBUG_PRINTLN("onPeerDataRecv: unsupported message type',
            )
            + "    }"
        ),
    }
    if stock:
        mesh = (peer_source / "src/Mesh.cpp").read_text()
        implementation["stock_receive.inc"] = between(
            mesh, "    case PAYLOAD_TYPE_ACK: {", "    case PAYLOAD_TYPE_ANON_REQ: {"
        )
        implementation["stock_send.inc"] = between(
            mesh, "#define MAX_COMBINED_PATH", "Packet* Mesh::createPathReturn"
        ) + "\n\n".join(
            method(mesh, signature).replace(" Mesh::", " BaseChatMesh::", 1)
            for signature in (
                "Packet* Mesh::createPathReturn(const uint8_t*",
                "Packet* Mesh::createPathReturn(const Identity&",
                "Packet* Mesh::createAck(const uint8_t*",
                "Packet* Mesh::createDatagram(",
                "Packet* Mesh::createAnonDatagram(",
            )
        )
        utf8 = (peer_source / "src/helpers/UTF8Helpers.h").read_text()
        implementation["stock_utf8.inc"] = utf8.replace("namespace mesh", "namespace stock")
        implementation["signed_post.inc"] = implementation["signed_post.inc"].replace(
            "mesh::isValidUtf8TextAndPadding", "stock::isValidUtf8TextAndPadding"
        )
        tables = (peer_source / "src/helpers/SimpleMeshTables.h").read_text()
        implementation["stock_tables.inc"] = tables.replace("SimpleMeshTables", "StockMeshTables")
    implementation["SHA256.h"] = (source / "test/observer_wire/host/SHA256.h").read_text()
    for name, code in implementation.items():
        (scratch / name).write_text(code + "\n")


def main():
    """Build the host driver outside the source tree and run selected cases."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=HERE.parents[1])
    parser.add_argument("--stock", type=Path, help="Local stock source tree")
    parser.add_argument("--require-delivery", action="store_true",
                        help="Require 102 acceptance and ACK while 101 is retained after four lost 101 ACKs")
    parser.add_argument("--case", action="append", help="Run a named driver case (repeatable)")
    args = parser.parse_args()
    source = args.source.resolve()
    peer_source = args.stock.resolve() if args.stock else source
    with tempfile.TemporaryDirectory(prefix="meshcore-room-") as directory:
        scratch = Path(directory)
        generate(source, peer_source, scratch, args.stock)
        command = shlex.split(os.environ.get("CXX", "c++")) + [
            "-std=c++17", "-g", "-O1", "-Wall", "-Wextra", "-Wno-unused-parameter",
            "-Wno-deprecated-declarations", "-Wno-reorder-ctor", "-Wno-sign-compare", "-fsanitize=address,undefined",
            "-fno-omit-frame-pointer", "-fno-sanitize-recover=undefined",
            f"-I{scratch}", f"-I{source / 'src'}", f"-I{source / 'examples/simple_room_server'}",
            f"-I{source / 'examples/simple_secure_chat'}", f"-I{source / 'test/mocks'}",
        ]
        if prefix := os.environ.get("OPENSSL_PREFIX"):
            command += [f"-I{prefix}/include", f"-L{prefix}/lib"]
        if args.stock:
            command += ["-DSTOCK_PEER"]
        target = scratch / "room-delivery"
        command += [
            str(HERE / "fixtures.cpp"),
            *(str(source / "src" / name) for name in (
                "Dispatcher.cpp", "Mesh.cpp", "Packet.cpp",
                "helpers/StaticPoolPacketManager.cpp", "helpers/TxtDataHelpers.cpp",
            )),
            "-lcrypto", "-o", str(target),
        ]
        print(shlex.join(command), flush=True)
        subprocess.run(command, check=True)
        cases = args.case or ["controls", "duplicates", "duty", "rewind"]
        if args.require_delivery:
            cases += ["four-loss", "four-loss-churn"]
        statuses = [subprocess.run([target, case], check=False).returncode for case in cases]
        return int(any(status != 0 for status in statuses))


if __name__ == "__main__":
    raise SystemExit(main())

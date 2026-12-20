"""PatPat's messages between the client mod and the server.

They travel in ScriptMessagePacket (id 177): two strings, a message id and a value. Vanilla clients and
servers ignore message ids they don't know, and the plugin cancels the ones it handles.

    client -> server  patpat:hello   "<protocol>|<mod version>"
    server -> client  patpat:hello   "<protocol>|<plugin version>"
    client -> server  patpat:pat     "<patted runtime id>"
    server -> client  patpat:patted  "<patted runtime id>|<patting player runtime id>|<patting player name>"
"""

from __future__ import annotations

SCRIPT_MESSAGE_PACKET = 177
PROTOCOL_VERSION = 1

HELLO = "patpat:hello"
PAT = "patpat:pat"
PATTED = "patpat:patted"


def _read_varuint(data: bytes, offset: int) -> tuple[int, int]:
    value = 0
    shift = 0
    while True:
        if offset >= len(data):
            raise ValueError("truncated varint")
        byte = data[offset]
        offset += 1
        value |= (byte & 0x7F) << shift
        if not byte & 0x80:
            return value, offset
        shift += 7
        if shift > 35:
            raise ValueError("varint too long")


def _write_varuint(value: int) -> bytes:
    out = bytearray()
    while True:
        byte = value & 0x7F
        value >>= 7
        if value:
            out.append(byte | 0x80)
        else:
            out.append(byte)
            return bytes(out)


def _read_string(data: bytes, offset: int) -> tuple[str, int]:
    length, offset = _read_varuint(data, offset)
    end = offset + length
    if end > len(data):
        raise ValueError("truncated string")
    return data[offset:end].decode("utf-8"), end


def _write_string(text: str) -> bytes:
    raw = text.encode("utf-8")
    return _write_varuint(len(raw)) + raw


def decode(payload: bytes) -> tuple[str, str] | None:
    """Message id and value of a ScriptMessagePacket payload, or None if it isn't one."""
    try:
        message_id, offset = _read_string(payload, 0)
        value, offset = _read_string(payload, offset)
    except (ValueError, UnicodeDecodeError):
        return None
    if offset != len(payload):
        return None
    return message_id, value


def encode(message_id: str, value: str) -> bytes:
    return _write_string(message_id) + _write_string(value)

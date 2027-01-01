#!/usr/bin/env python3
"""Writes the compiled .pex of a script that only declares global native functions.

usage: make_pex.py <in.psc> <out.pex>
Enough for RoadsideEncounters.psc without the Creation Kit; it is not a Papyrus compiler.
"""
import re
import struct
import sys

SIGNATURE = re.compile(r"^\s*(?:(\w+)\s+)?Function\s+(\w+)\s*\(([^)]*)\)\s+global\s+native\s*$", re.I)


def build(source_path):
    lines = open(source_path, encoding="utf-8").read().splitlines()
    head = re.match(r"^\s*Scriptname\s+(\w+)(\s+Hidden)?\s*$", lines[0], re.I)
    if not head:
        raise SystemExit("first line must be: Scriptname <name> [Hidden]")
    name, hidden = head.group(1), bool(head.group(2))
    functions = []
    for number, line in enumerate(lines[1:], 2):
        text = line.split(";")[0].strip()
        if not text or text.startswith("{"):
            continue
        match = SIGNATURE.match(text)
        if not match:
            raise SystemExit(f"line {number}: only 'global native' functions are supported")
        params = [tuple(p.split()) for p in match.group(3).split(",") if p.strip()]
        functions.append((match.group(2), match.group(1) or "None", [(n, t) for t, n in params]))

    strings = []

    def s(value):
        if value not in strings:
            strings.append(value)
        return struct.pack(">H", strings.index(value))

    def wstr(value):
        data = value.encode("utf-8")
        return struct.pack(">H", len(data)) + data

    state = s("") + struct.pack(">H", len(functions))
    for fname, returns, params in functions:
        state += s(fname) + s(returns) + s("") + struct.pack(">IB", 0, 3)  # 3: global | native
        state += struct.pack(">H", len(params)) + b"".join(s(n) + s(t) for n, t in params)
        state += struct.pack(">HH", 0, 0)  # no locals, no code
    body = s("") + s("") + struct.pack(">I", 1 if hidden else 0) + s("") + struct.pack(">HHH", 0, 0, 1) + state
    obj = s(name) + struct.pack(">I", len(body) + 4) + body
    flags = struct.pack(">H", 2) + s("hidden") + b"\x00" + s("conditional") + b"\x01"

    out = struct.pack(">IBBHQ", 0xFA57C0DE, 3, 2, 1, 0) + wstr(name + ".psc") + wstr("") + wstr("")
    out += struct.pack(">H", len(strings)) + b"".join(wstr(v) for v in strings)
    out += b"\x00" + flags + struct.pack(">H", 1) + obj
    return out


if __name__ == "__main__":
    open(sys.argv[2], "wb").write(build(sys.argv[1]))

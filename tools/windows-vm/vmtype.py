#!/usr/bin/env python3
"""Type text into the dormer-win VM through `virsh send-key` (US layout).

  vmtype.py "some text"        types it
  vmtype.py --enter "cmd"      types it and presses Enter
  vmtype.py --keys KEY_LEFTMETA KEY_R   presses one chord
"""
import subprocess
import sys
import time

VIRSH = ["virsh", "-c", "qemu:///session", "send-key", "dormer-win", "--holdtime", "30"]

PLAIN = {c: "KEY_" + c.upper() for c in "abcdefghijklmnopqrstuvwxyz"}
PLAIN.update({str(d): f"KEY_{d}" for d in range(10)})
PLAIN.update({" ": "KEY_SPACE", "-": "KEY_MINUS", "=": "KEY_EQUAL", "[": "KEY_LEFTBRACE", "]": "KEY_RIGHTBRACE",
              "\\": "KEY_BACKSLASH", ";": "KEY_SEMICOLON", "'": "KEY_APOSTROPHE", "`": "KEY_GRAVE",
              ",": "KEY_COMMA", ".": "KEY_DOT", "/": "KEY_SLASH", "\n": "KEY_ENTER", "\t": "KEY_TAB"})
SHIFTED = {c.upper(): "KEY_" + c.upper() for c in "abcdefghijklmnopqrstuvwxyz"}
SHIFTED.update(dict(zip('!@#$%^&*()', [f"KEY_{d}" for d in "1234567890"])))
SHIFTED.update({"_": "KEY_MINUS", "+": "KEY_EQUAL", "{": "KEY_LEFTBRACE", "}": "KEY_RIGHTBRACE", "|": "KEY_BACKSLASH",
                ":": "KEY_SEMICOLON", '"': "KEY_APOSTROPHE", "~": "KEY_GRAVE", "<": "KEY_COMMA", ">": "KEY_DOT",
                "?": "KEY_SLASH"})


def send(*keys):
    subprocess.run(VIRSH + list(keys), check=True, stdout=subprocess.DEVNULL)


def type_text(text):
    for ch in text:
        if ch in PLAIN:
            send(PLAIN[ch])
        elif ch in SHIFTED:
            send("KEY_LEFTSHIFT", SHIFTED[ch])
        else:
            raise SystemExit(f"no key for {ch!r}")
        time.sleep(0.01)


if __name__ == "__main__":
    args = sys.argv[1:]
    if args and args[0] == "--keys":
        send(*args[1:])
    elif args and args[0] == "--enter":
        type_text(" ".join(args[1:]))
        send("KEY_ENTER")
    else:
        type_text(" ".join(args))

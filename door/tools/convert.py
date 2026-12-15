#!/usr/bin/env python3
"""Convert Last Logon's upstream content for the OpenDoors door.

  convert.py <last-logon checkout> <door folder>

- config/*.hjson and config/last-logon/*.hjson -> data/*.json (UTF-8 JSON;
  the door converts strings to CP437 when it shows them).
- art/*.ans (UTF-8 text with |nn pipe codes) -> art/*.ans in CP437, same
  pipe codes. Characters with no CP437 form become '?'.
"""
import json
import os
import sys

import hjson


def to_cp437(text):
    out = []
    for ch in text:
        try:
            out.append(ch.encode("cp437"))
        except UnicodeEncodeError:
            out.append(b"?")
    return b"".join(out)


def main():
    src, dst = sys.argv[1], sys.argv[2]
    os.makedirs(os.path.join(dst, "data"), exist_ok=True)
    os.makedirs(os.path.join(dst, "art"), exist_ok=True)
    for rel in ("config", os.path.join("config", "last-logon")):
        folder = os.path.join(src, rel)
        for name in sorted(os.listdir(folder)):
            if not name.endswith(".hjson"):
                continue
            with open(os.path.join(folder, name), encoding="utf-8") as f:
                data = hjson.load(f)
            out = os.path.join(dst, "data", name[:-6] + ".json")
            with open(out, "w", encoding="utf-8") as f:
                json.dump(data, f, ensure_ascii=False, indent=1)
            print("data", out)
    art = os.path.join(src, "art")
    for name in sorted(os.listdir(art)):
        if not name.lower().endswith(".ans"):
            continue
        with open(os.path.join(art, name), encoding="utf-8") as f:
            text = f.read().replace("\r\n", "\n")
        out = os.path.join(dst, "art", name)
        with open(out, "wb") as f:
            f.write(to_cp437(text).replace(b"\n", b"\r\n"))
        print("art ", out)


if __name__ == "__main__":
    main()

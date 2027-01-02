#!/usr/bin/env python3
"""Refresh embedded credit assets before every build.

Scans resources/avatar/*.png and resources/*.yaml, then regenerates the
pre-decoded RGBA assets, the RCDATA id header, the name/id table used at
runtime, and the generated blocks inside the three .rc scripts. Adding an
avatar PNG (and referencing it from a credit list) needs no manual edits.
"""
import os
import re
import struct
import sys
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RES = os.path.join(ROOT, "resources")
AVATARS = os.path.join(RES, "avatar")
EMBEDDED = os.path.join(RES, "embedded")

BEGIN = "// BEGIN GENERATED ASSETS (resources/generate_assets.py)"
END = "// END GENERATED ASSETS"

LOCALE_FILES = [
    ("CEA_RES_LOCALE_ZH_TW", 1001, "zh-TW.json"),
    ("CEA_RES_LOCALE_ZH_CN", 1002, "zh-CN.json"),
    ("CEA_RES_LOCALE_EN_US", 1003, "en-US.json"),
    ("CEA_RES_LOCALE_JA_JP", 1005, "ja-JP.json"),
]
FIXED_IDS = [(key, rid) for key, rid, _ in LOCALE_FILES] + [
    ("CEA_RES_LOCALE_NOTE", 1006),
    ("CEA_RES_VERSION", 1004),
    ("CEA_RES_ICON_FONT", 1040),
    ("CEA_RES_APP_ICON", 1045),
    ("CEA_RES_RGBA_APP_WIN32", 1050),
    ("CEA_RES_RGBA_APP_RELIVE", 1055),
]
LIST_IDS = {
    "author.yaml": "CEA_RES_AUTHOR",
    "specthanks.yaml": "CEA_RES_THANKS",
    "contributors.yaml": "CEA_RES_CONTRIBUTORS",
    "trailblazers.yaml": "CEA_RES_TRAILBLAZERS",
}


def macro(stem):
    return re.sub(r"[^A-Z0-9]", "_", stem.upper())


def read_png(path):
    data = open(path, "rb").read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG: " + path)
    pos = 8
    idat = bytearray()
    width = height = depth = color = interlace = 0
    while pos < len(data):
        length = struct.unpack(">I", data[pos:pos + 4])[0]
        kind = data[pos + 4:pos + 8]
        chunk = data[pos + 8:pos + 8 + length]
        pos += 12 + length
        if kind == b"IHDR":
            width, height, depth, color, _, _, interlace = struct.unpack(">IIBBBBB", chunk)
        elif kind == b"IDAT":
            idat += chunk
        elif kind == b"IEND":
            break
    if depth != 8 or color != 6 or interlace != 0:
        raise ValueError("only 8-bit RGBA PNGs are supported: " + path)
    raw = zlib.decompress(bytes(idat))
    bpp = 4
    stride = width * bpp
    out = bytearray()
    prev = bytearray(stride)
    cursor = 0
    for _ in range(height):
        filter_type = raw[cursor]
        cursor += 1
        line = bytearray(raw[cursor:cursor + stride])
        cursor += stride
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if filter_type == 1:
                line[i] = (line[i] + a) & 255
            elif filter_type == 2:
                line[i] = (line[i] + b) & 255
            elif filter_type == 3:
                line[i] = (line[i] + (a + b) // 2) & 255
            elif filter_type == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pr = a if pa <= pb and pa <= pc else (b if pb <= pc else c)
                line[i] = (line[i] + pr) & 255
            elif filter_type != 0:
                raise ValueError("bad PNG filter: " + path)
        out += line
        prev = line
    return width, height, bytes(out)


def build_rgba(png_path, size=96):
    width, height, pixels = read_png(png_path)
    out = bytearray(struct.pack("<II", size, size))
    for y in range(size):
        y0, y1 = y * height // size, max(y * height // size + 1, (y + 1) * height // size)
        for x in range(size):
            x0, x1 = x * width // size, max(x * width // size + 1, (x + 1) * width // size)
            r = g = b = a = 0
            count = 0
            for sy in range(y0, y1):
                for sx in range(x0, x1):
                    o = (sy * width + sx) * 4
                    r += pixels[o]
                    g += pixels[o + 1]
                    b += pixels[o + 2]
                    a += pixels[o + 3]
                    count += 1
            r, g, b, a = r // count, g // count, b // count, a // count
            out += bytes((b * a // 255, g * a // 255, r * a // 255, a))
    return bytes(out)


def write_if_changed(path, text):
    old = ""
    if os.path.exists(path):
        with open(path, "r", encoding="utf-8", newline="") as f:
            old = f.read()
    if old != text:
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
        return True
    return False


def replace_block(path, body):
    with open(path, "r", encoding="utf-8", newline="") as f:
        text = f.read()
    start = text.find(BEGIN)
    end = text.find(END)
    if start < 0 or end < 0 or end < start:
        raise ValueError("missing generated markers: " + path)
    updated = text[:start] + BEGIN + "\n" + body + END + text[end + len(END):]
    return write_if_changed(path, updated)


def main():
    avatars = sorted(f for f in os.listdir(AVATARS) if f.lower().endswith(".png"))
    lists = sorted(f for f in os.listdir(RES) if f.lower().endswith(".yaml"))
    if not os.path.isdir(EMBEDDED):
        os.makedirs(EMBEDDED)

    # Every YAML avatar reference must resolve to an embedded asset.
    missing = []
    for name in lists:
        with open(os.path.join(RES, name), "r", encoding="utf-8-sig") as f:
            for ref in re.findall(r'"avatar"\s*:\s*"([^"]+)"', f.read()):
                base = os.path.basename(ref)
                if base not in avatars:
                    missing.append(name + " -> " + ref)
    if missing:
        print("Missing avatar files referenced by credit lists:", file=sys.stderr)
        for item in missing:
            print("  " + item, file=sys.stderr)
        return 1

    # Always decode every avatar and compare bytes: copied PNGs can carry older timestamps.
    made = []
    for name in avatars:
        stem = os.path.splitext(name)[0]
        rgba = os.path.join(EMBEDDED, "avatar_" + stem + ".rgba")
        png = os.path.join(AVATARS, name)
        fresh = build_rgba(png)
        old = open(rgba, "rb").read() if os.path.exists(rgba) else b""
        if old != fresh:
            with open(rgba, "wb") as f:
                f.write(fresh)
            made.append("embedded/avatar_" + stem + ".rgba")

    ids = list(FIXED_IDS)
    for i, name in enumerate(lists):
        stem = os.path.splitext(name)[0]
        ids.append((LIST_IDS.get(name, "CEA_RES_LIST_" + macro(stem)), 1010 + i))
    for i, name in enumerate(avatars):
        ids.append(("CEA_RES_AVATAR_" + macro(os.path.splitext(name)[0]), 1020 + i))
    for i, name in enumerate(avatars):
        ids.append(("CEA_RES_RGBA_AVATAR_" + macro(os.path.splitext(name)[0]), 1100 + i))
    ids.sort(key=lambda pair: (pair[1], pair[0]))
    if len(set(v for _, v in ids)) != len(ids):
        raise ValueError("duplicate RCDATA ids")

    header = ["// Generated by resources/generate_assets.py; do not edit.",
              "// Numeric RT_RCDATA ids shared by the .rc scripts and the runtime asset table.",
              "#ifndef CEA_ASSET_IDS_H", "#define CEA_ASSET_IDS_H", ""]
    width = max(len(k) for k, _ in ids)
    for key, value in ids:
        header.append("#define %-*s %d" % (width, key, value))
    header += ["", "#endif", ""]
    changed = [write_if_changed(os.path.join(RES, "asset_ids.h"), "\n".join(header))]

    table = ["// Generated by resources/generate_assets.py; do not edit.",
             "#ifndef CEA_GENERATED_ASSET_TABLE_H",
             "#define CEA_GENERATED_ASSET_TABLE_H", "",
             "#define CEA_ASSET_TABLE(X) \\"]
    rows = []
    for key, _, name in LOCALE_FILES:
        rows.append((key, name))
    rows.append(("CEA_RES_LOCALE_NOTE", "note.txt"))
    rows.append(("CEA_RES_VERSION", "version.txt"))
    rows.append(("CEA_RES_APP_ICON", "Square150x150Logo.scale-200.png"))
    rows += [("CEA_RES_RGBA_APP_WIN32", "app_win32.rgba"),
             ("CEA_RES_RGBA_APP_RELIVE", "app_relive.rgba")]
    for name in lists:
        key = LIST_IDS.get(name, "CEA_RES_LIST_" + macro(os.path.splitext(name)[0]))
        rows.append((key, name))
    for name in avatars:
        rows.append(("CEA_RES_AVATAR_" + macro(os.path.splitext(name)[0]), name))
        rows.append(("CEA_RES_RGBA_AVATAR_" + macro(os.path.splitext(name)[0]),
                     "avatar_" + os.path.splitext(name)[0] + ".rgba"))
    for i, (key, name) in enumerate(rows):
        tail = " \\" if i + 1 < len(rows) else ""
        table.append("  X(%s, \"%s\")%s" % (key, name, tail))
    table += ["", "#endif", ""]
    changed.append(write_if_changed(os.path.join(RES, "asset_table.h"), "\n".join(table)))

    def rc_block(prefix, modern):
        lines = []
        def add(key, path):
            lines.append("%s RCDATA \"%s%s\"\n" % (key, prefix, path))
        for key, name in rows[:len(LOCALE_FILES) + 2]:
            add(key, "lang/" + name if name != "version.txt" else name)
        for name in lists:
            add(LIST_IDS.get(name, "CEA_RES_LIST_" + macro(os.path.splitext(name)[0])), name)
        for name in avatars:
            add("CEA_RES_AVATAR_" + macro(os.path.splitext(name)[0]), "avatar/" + name)
        if modern:
            lines.append("%s RCDATA \"Assets/Square150x150Logo.scale-200.png\"\n" %
                         "CEA_RES_APP_ICON")
            return "".join(lines)
        add("CEA_RES_ICON_FONT", "fonts/FluentSystemIcons-CEA.ttf")
        add("CEA_RES_RGBA_APP_WIN32", "embedded/app_win32.rgba")
        add("CEA_RES_RGBA_APP_RELIVE", "embedded/app_relive.rgba")
        for name in avatars:
            add("CEA_RES_RGBA_AVATAR_" + macro(os.path.splitext(name)[0]),
                "embedded/avatar_" + os.path.splitext(name)[0] + ".rgba")
        return "".join(lines)

    for path, prefix, modern in [
            (os.path.join(RES, "cea.rc"), "", False),
            (os.path.join(RES, "relive.rc"), "", False),
            (os.path.join(RES, "reliveex.rc"), "", False),
            (os.path.join(ROOT, "modern", "CEA_modern", "cea_modern.rc"),
             "../../resources/", True)]:
        changed.append(replace_block(path, rc_block(prefix, modern)))

    print("==> assets: %d avatars, %d credit lists, %d RCDATA ids; refreshed %d RGBA" %
          (len(avatars), len(lists), len(ids), len(made)))
    for item in made:
        print("    " + item)
    if any(changed):
        print("==> asset ids / resource scripts refreshed")
    return 0


if __name__ == "__main__":
    sys.exit(main())

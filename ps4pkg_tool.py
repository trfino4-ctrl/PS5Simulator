#!/usr/bin/env python3
"""PS4 PKG/PARAM.SFO diagnostic & generator for homebrew packaging.

Verified formats:
  - PS4 PKG header (big-endian): magic @0x00 (7F 43 4E 54), content_id[36] @0x40,
    file_count @0x0C, entry_count @0x10, entry table offset @0x18.
  - PARAM.SFO: header 0x14, index entries 0x10 each (keyOffset u16, fmt u16,
    len u32, maxLen u32, dataOffset u32), fmt 0x0204=utf8, 0x0404=uint32.
"""
import re
import struct
import sys

CONTENT_ID_RE = re.compile(r"^[A-Z0-9]{6}-[A-Z0-9]{9}_00-[A-Z0-9]{16}$")
PKG_MAGIC = b"\x7fCNT"
SFO_MAGIC = b"\x00PSF"

FMT_UTF8_SPECIAL = 0x0004
FMT_UTF8 = 0x0204
FMT_UINT32 = 0x0404


def parse_sfo(data):
    if len(data) < 0x14 or data[:4] != SFO_MAGIC:
        raise ValueError("not a PARAM.SFO (bad magic)")
    version, key_off, data_off, count = struct.unpack_from("<IIII", data, 4)
    params = {}
    for i in range(count):
        key_off_i, fmt, plen, maxlen, doff = struct.unpack_from("<HHIII", data, 0x14 + i * 0x10)
        kend = data.index(b"\x00", key_off + key_off_i)
        key = data[key_off + key_off_i:kend].decode("utf-8", "replace")
        raw = data[data_off + doff:data_off + doff + plen]
        if fmt == FMT_UTF8 or fmt == FMT_UTF8_SPECIAL:
            params[key] = raw.split(b"\x00", 1)[0].decode("utf-8", "replace")
        elif fmt == FMT_UINT32:
            params[key] = struct.unpack("<I", raw[:4])[0]
        else:
            params[key] = raw
    return version, params


def make_sfo(params):
    """params: dict key -> (fmt, value, maxlen). Builds a canonical SFO."""
    keys = sorted(params)
    key_table = b""
    key_offsets = []
    for k in keys:
        key_offsets.append(len(key_table))
        key_table += k.encode() + b"\x00"
    if len(key_table) % 4:
        key_table += b"\x00" * (4 - len(key_table) % 4)

    data_table = b""
    data_offsets = []
    for k in keys:
        fmt, val, maxlen = params[k]
        pad = (-len(data_table)) % 4
        data_table += b"\x00" * pad
        data_offsets.append(len(data_table))
        if fmt == FMT_UINT32:
            data_table += struct.pack("<I", val)
        else:
            b = val.encode() + b"\x00"
            data_table += b
    key_start = 0x14 + 0x10 * len(keys)
    data_start = key_start + len(key_table)

    out = bytearray(struct.pack("<4sIIII", SFO_MAGIC, 0x00000101, key_start, data_start, len(keys)))
    for i, k in enumerate(keys):
        fmt, val, maxlen = params[k]
        if fmt == FMT_UINT32:
            plen, maxlen = 4, 4
        else:
            plen = len(val.encode()) + 1
        out += struct.pack("<HHIII", key_offsets[i], fmt, plen, maxlen, data_offsets[i])
    out += key_table
    out += data_table
    return bytes(out)


def default_sfo_params(title, title_id, content_id, app_ver="01.00"):
    p = {}
    p["APP_TYPE"] = (FMT_UINT32, 1, 4)              # paid standalone full app
    p["APP_VER"] = (FMT_UTF8, app_ver, 8)
    p["ATTRIBUTE"] = (FMT_UINT32, 0, 4)
    p["CATEGORY"] = (FMT_UTF8, "gd", 4)             # digital game/app
    p["CONTENT_ID"] = (FMT_UTF8, content_id, 48)
    p["FORMAT"] = (FMT_UINT32, 0, 4)
    p["PARENTAL_LEVEL"] = (FMT_UINT32, 0, 4)
    p["PUBTOOLINFO"] = (FMT_UTF8, "ps4pkg_tool", 64)
    p["PUBTOOL_VERSION"] = (FMT_UTF8, "01.00", 8)
    p["SYSTEM_VER"] = (FMT_UINT32, 0, 4)
    p["TITLE"] = (FMT_UTF8, title, 128)
    p["TITLE_ID"] = (FMT_UTF8, title_id, 12)
    p["VERSION"] = (FMT_UTF8, app_ver, 8)
    return p


def check_pkg(path):
    with open(path, "rb") as f:
        blob = f.read()
    problems = []
    if len(blob) < 0x1000:
        print("FATAL: file smaller than a PKG header (0x1000). Not a PS4 PKG.")
        return 2
    if blob[:4] != PKG_MAGIC:
        print("FATAL: bad magic %r (expected 7F 43 4E 54). Not a PS4 PKG." % blob[:4])
        return 2
    pkg_type, = struct.unpack_from(">I", blob, 4)
    file_count, entry_count = struct.unpack_from(">II", blob, 0x0C)
    table_off, = struct.unpack_from(">I", blob, 0x18)
    content_id = blob[0x40:0x64].rstrip(b"\x00").decode("ascii", "replace")
    drm_type, content_type = struct.unpack_from(">II", blob, 0x70)

    print("== PKG header ==")
    print("  pkg_type        : 0x%08X" % pkg_type)
    print("  file_count      : %d" % file_count)
    print("  entry_count     : %d" % entry_count)
    print("  drm/content type: 0x%08X / 0x%08X" % (drm_type, content_type))
    print("  content_id @0x40: %r" % content_id)

    if not content_id or not content_id.isprintable():
        problems.append("PKG header content_id is empty/garbage -> BGFT rejects with 0x80990055")
    elif len(content_id) != 36:
        problems.append("PKG header content_id length is %d, must be 36" % len(content_id))
    elif not CONTENT_ID_RE.match(content_id):
        problems.append("PKG header content_id does not match IV0000-XXXX00000_00-XXXXXXXXXXXXXXXX pattern")

    # entry table
    entries = {}
    for i in range(entry_count):
        off = table_off + i * 32
        if off + 32 > len(blob):
            break
        eid, fno, fl1, fl2, eoff, esz = struct.unpack_from(">IIIIII", blob, off)
        entries[eid] = (eoff, esz, fl1, fl2)

    sfo_params = None
    if 0x1000 in entries:
        eoff, esz, fl1, fl2 = entries[0x1000]
        print("  param.sfo entry : id=0x1000 off=0x%X size=0x%X flags=0x%X/0x%X" % (eoff, esz, fl1, fl2))
        try:
            ver, sfo_params = parse_sfo(blob[eoff:eoff + esz])
            print("== PARAM.SFO (version 0x%04X) ==" % ver)
            for k in sorted(sfo_params):
                print("  %-18s= %r" % (k, sfo_params[k]))
        except Exception as e:
            problems.append("param.sfo unreadable: %s" % e)
    else:
        problems.append("no param.sfo entry (0x1000) in PKG entry table")

    if sfo_params:
        sfo_cid = sfo_params.get("CONTENT_ID")
        sfo_tid = sfo_params.get("TITLE_ID")
        sfo_cat = sfo_params.get("CATEGORY")
        print("== Cross-checks ==")
        if sfo_cid != content_id:
            problems.append("MISMATCH: PKG header content_id %r != PARAM.SFO CONTENT_ID %r"
                            % (content_id, sfo_cid))
        else:
            print("  header content_id == SFO CONTENT_ID: OK")
        if sfo_cid and CONTENT_ID_RE.match(str(sfo_cid)):
            tid_part = sfo_cid[7:16]
            if sfo_tid and tid_part != sfo_tid:
                problems.append("MISMATCH: CONTENT_ID title segment %r != TITLE_ID %r" % (tid_part, sfo_tid))
            else:
                print("  CONTENT_ID <-> TITLE_ID: OK")
        if sfo_cat not in ("gd", "gda", "gdb", "gdp"):
            problems.append("SFO CATEGORY=%r is not a full-app category (gd*)" % sfo_cat)
        else:
            print("  CATEGORY %r: OK" % sfo_cat)

    print("== VERDICT ==")
    if problems:
        for p in problems:
            print("  FAIL: " + p)
        print("  => SCE_BGFT_ERROR_INVALID_CONTENTID (0x80990055 / CE-32957-6) muhtemel sebebi yukarida.")
        return 1
    print("  All content-id checks passed. 0x80990055 nedeni burada gorunmuyor;")
    print("  sonraki supheli: gp4 content_id, eboot.bin/FSELF, PFS imzasi.")
    return 0


def cmd_sfo(args):
    if "--out" not in args:
        print("usage: ps4pkg_tool.py sfo --out param.sfo --title 'PS5 Simulator' "
              "--title-id PS5S00001 --content-id IV0000-PS5S00001_00-PS5SIMULATOR0001 [--app-ver 01.00]")
        return 2
    def opt(name, default=None):
        return args[args.index(name) + 1] if name in args else default
    out = opt("--out")
    title = opt("--title", "PS5 Simulator")
    tid = opt("--title-id", "PS5S00001")
    cid = opt("--content-id")
    ver = opt("--app-ver", "01.00")
    if not cid or not CONTENT_ID_RE.match(cid):
        print("ERROR: content-id format invalid: %r" % cid)
        return 2
    if tid != cid[7:16]:
        print("ERROR: TITLE_ID %r does not match content-id segment %r" % (tid, cid[7:16]))
        return 2
    sfo = make_sfo(default_sfo_params(title, tid, cid, ver))
    with open(out, "wb") as f:
        f.write(sfo)
    rv, params = parse_sfo(sfo)
    print("Wrote %s (%d bytes). Round-trip check:" % (out, len(sfo)))
    for k in sorted(params):
        print("  %-18s= %r" % (k, params[k]))
    return 0


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    cmd = sys.argv[1]
    if cmd == "check":
        return check_pkg(sys.argv[2])
    if cmd == "sfo":
        return cmd_sfo(sys.argv[2:])
    print("unknown command: %s (use 'check' or 'sfo')" % cmd)
    return 2


if __name__ == "__main__":
    sys.exit(main())

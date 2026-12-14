#!/usr/bin/env python3
"""
Extract YYC GML function symbols and exact function bounds (.eh_frame FDEs)
from the stripped non-PIE Linux x86-64 Nuclear Throne ELF binary.
"""
import os
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent
BIN_PATH = ROOT.parent / "nuclear-throne" / "nuclearthrone"
OUT_TSV = ROOT / "symbols.tsv"
OUT_BUILTINS = ROOT / "builtin_table.json"


def parse_sections(path):
    out = subprocess.check_output(["readelf", "-SW", path], text=True)
    sections = {}
    for line in out.splitlines():
        line = line.strip()
        if not line.startswith("["):
            continue
        # Remove leading [ N]
        rb = line.find("]")
        if rb == -1:
            continue
        rest = line[rb + 1 :].split()
        if len(rest) < 6:
            continue
        name = rest[0]
        try:
            addr = int(rest[2], 16)
            off = int(rest[3], 16)
            size = int(rest[4], 16)
        except ValueError:
            continue
        sections[name] = (addr, off, size)
    return sections


def read_eh_frame_fdes(data, eh_va, eh_off, eh_size):
    """Parse x86-64 .eh_frame FDEs to get exact (start_va, end_va) for every function."""
    fdes = {}
    pos = eh_off
    end_off = eh_off + eh_size
    cies = {}  # cie_file_off -> (fde_enc,)

    while pos + 4 <= end_off:
        length = struct.unpack_from("<I", data, pos)[0]
        if length == 0:
            break
        entry_start = pos + 4
        if length == 0xFFFFFFFF:
            length = struct.unpack_from("<Q", data, pos + 4)[0]
            entry_start = pos + 12
        next_pos = entry_start + length
        if next_pos > end_off:
            break

        cie_id = struct.unpack_from("<I", data, entry_start)[0]
        if cie_id == 0:
            # CIE: parse augmentation string to find 'R' pointer encoding
            p = entry_start + 4
            version = data[p]
            p += 1
            aug_end = data.find(b"\x00", p, next_pos)
            aug = data[p:aug_end].decode("ascii", errors="ignore")
            p = aug_end + 1
            # skip code_align (uleb128) and data_align (sleb128)
            for _ in range(2):
                while data[p] & 0x80:
                    p += 1
                p += 1
            # return address reg
            if version == 1:
                p += 1
            else:
                while data[p] & 0x80:
                    p += 1
                p += 1
            fde_enc = 0x00  # DW_EH_PE_absptr default
            if aug.startswith("z"):
                # augmentation data length (uleb128)
                while data[p] & 0x80:
                    p += 1
                p += 1
                for ch in aug[1:]:
                    if ch == "L":
                        p += 1
                    elif ch == "P":
                        enc = data[p]
                        p += 1
                        fmt = enc & 0x0F
                        if fmt in (0x02, 0x0A):
                            p += 2
                        elif fmt in (0x03, 0x0B):
                            p += 4
                        elif fmt in (0x04, 0x0C, 0x00):
                            p += 8
                    elif ch == "R":
                        fde_enc = data[p]
                        p += 1
                    elif ch == "S":
                        pass
            cies[pos] = fde_enc
        else:
            cie_pos = entry_start - cie_id
            fde_enc = cies.get(cie_pos, 0x1B)  # sdata4 pcrel default on x86-64
            p = entry_start + 4
            pc_va_at_p = eh_va + (p - eh_off)
            fmt = fde_enc & 0x0F
            app = fde_enc & 0x70
            if fmt == 0x0B:  # sdata4
                rel, rng = struct.unpack_from("<iI", data, p)
            elif fmt == 0x03:  # udata4
                rel, rng = struct.unpack_from("<II", data, p)
            elif fmt in (0x04, 0x0C, 0x00):  # 8-byte
                rel, rng = struct.unpack_from("<qQ", data, p)
            else:
                rel, rng = struct.unpack_from("<iI", data, p)
            if app == 0x10:  # pcrel
                start_va = (pc_va_at_p + rel) & 0xFFFFFFFFFFFFFFFF
            else:
                start_va = rel & 0xFFFFFFFFFFFFFFFF
            if rng > 0:
                fdes[start_va] = start_va + rng
        pos = next_pos
    return fdes


def main():
    with open(BIN_PATH, "rb") as f:
        data = f.read()

    secs = parse_sections(BIN_PATH)
    text_va, text_off, text_sz = secs[".text"]
    ro_va, ro_off, ro_sz = secs[".rodata"]
    data_va, data_off, data_sz = secs[".data"]
    eh_va, eh_off, eh_sz = secs[".eh_frame"]

    def read_cstr(va):
        if not (ro_va <= va < ro_va + ro_sz):
            return None
        off = ro_off + (va - ro_va)
        end = data.find(b"\x00", off, min(off + 256, ro_off + ro_sz))
        if end == -1 or end == off:
            return None
        raw = data[off:end]
        if all(32 <= b < 127 for b in raw):
            return raw.decode("ascii")
        return None

    print("Parsing .eh_frame FDEs...")
    fdes = read_eh_frame_fdes(data, eh_va, eh_off, eh_sz)
    print(f"  Found {len(fdes)} function FDEs in .eh_frame")

    # Find anchor string to locate YYC function table dynamically
    anchor = b"gml_Object_EnemyBullet2_Create_0\x00"
    anchor_off = data.find(anchor)
    assert anchor_off != -1, "Anchor string not found"
    anchor_va = ro_va + (anchor_off - ro_off)
    anchor_ptr = struct.pack("<Q", anchor_va)

    table_va = None
    idx = data_off
    while True:
        hit = data.find(anchor_ptr, idx, data_off + data_sz)
        if hit == -1:
            break
        p_name, p_func, p_ref = struct.unpack_from("<QQQ", data, hit)
        if text_va <= p_func < text_va + text_sz and data_va <= p_ref < data_va + data_sz:
            table_va = data_va + (hit - data_off)
            break
        idx = hit + 8
    assert table_va is not None, "YYC function table not found"

    def parse_entry(va):
        if not (data_va <= va <= data_va + data_sz - 24):
            return None
        off = data_off + (va - data_va)
        p_name, p_func, p_ref = struct.unpack_from("<QQQ", data, off)
        name = read_cstr(p_name)
        if name and (text_va <= p_func < text_va + text_sz) and (data_va <= p_ref < data_va + data_sz):
            return (va, name, p_func, p_ref)
        return None

    t_start = table_va
    while parse_entry(t_start - 24):
        t_start -= 24
    t_end = table_va
    while parse_entry(t_end + 24):
        t_end += 24

    yyc_funcs = {}
    for va in range(t_start, t_end + 1, 24):
        entry = parse_entry(va)
        if entry:
            _, name, func_va, _ = entry
            yyc_funcs[func_va] = (name, va)

    print(f"  Found {len(yyc_funcs)} YYC GML functions (table 0x{t_start:x}..0x{t_end:x})")

    # Also grab .dynsym defined functions
    dynsym_out = subprocess.check_output(["nm", "-D", "--defined-only", BIN_PATH], text=True)
    dyn_funcs = {}
    for line in dynsym_out.splitlines():
        parts = line.split()
        if len(parts) >= 3 and parts[1] in ("T", "t", "W", "w"):
            va = int(parts[0], 16)
            if text_va <= va < text_va + text_sz:
                dyn_funcs[va] = parts[2]
    print(f"  Found {len(dyn_funcs)} .dynsym text symbols")

    # Combine all FDEs with names where known
    rows = []
    matched_yyc = 0
    for start_va, end_va in sorted(fdes.items()):
        if start_va in yyc_funcs:
            name, tbl_va = yyc_funcs[start_va]
            kind = "yyc"
            matched_yyc += 1
        elif start_va in dyn_funcs:
            name = dyn_funcs[start_va]
            kind = "dynsym"
            tbl_va = 0
        else:
            name = f"runner_0x{start_va:x}"
            kind = "runner"
            tbl_va = 0
        rows.append((start_va, end_va, end_va - start_va, kind, tbl_va, name))

    # Add any YYC funcs that somehow lacked an FDE
    for func_va, (name, tbl_va) in yyc_funcs.items():
        if func_va not in fdes:
            rows.append((func_va, func_va + 16, 16, "yyc_nofde", tbl_va, name))

    rows.sort(key=lambda r: r[0])
    os.makedirs(os.path.dirname(OUT_TSV), exist_ok=True)
    with open(OUT_TSV, "w") as f:
        f.write("start_va\tend_va\tsize\tkind\ttable_va\tname\n")
        for s, e, sz, kind, tbl, name in rows:
            f.write(f"0x{s:x}\t0x{e:x}\t{sz}\t{kind}\t0x{tbl:x}\t{name}\n")

    print(f"  Matched {matched_yyc}/{len(yyc_funcs)} YYC functions to exact .eh_frame FDEs")
    print(f"  Wrote {len(rows)} total symbols to {OUT_TSV}")

    # Locate runtime builtin function pointer table ({ const char *name; void *fn; } around place_meeting)
    pm_off = data.find(b"place_meeting\x00")
    pm_va = ro_va + (pm_off - ro_off)
    pm_ptr = struct.pack("<Q", pm_va)
    b_va = None
    idx = data_off
    while True:
        hit = data.find(pm_ptr, idx, data_off + data_sz)
        if hit == -1:
            break
        val = struct.unpack_from("<Q", data, hit + 8)[0]
        if val == 0:
            b_va = data_va + (hit - data_off)
            break
        idx = hit + 8
    if b_va:
        def is_b(va):
            if not (data_va <= va <= data_va + data_sz - 16):
                return False
            off = data_off + (va - data_va)
            p_n, p_f = struct.unpack_from("<QQ", data, off)
            return p_f == 0 and read_cstr(p_n) is not None
        bs = b_va
        while is_b(bs - 16):
            bs -= 16
        be = b_va
        while is_b(be + 16):
            be += 16
        bcount = (be - bs) // 16 + 1
        print(f"  Found runtime GML builtin table: 0x{bs:x}..0x{be:x} ({bcount} builtins)")
        import json
        with open(OUT_BUILTINS, "w") as f:
            json.dump({"yyc_table_start": t_start, "yyc_table_end": t_end, "builtin_table_start": bs, "builtin_count": bcount}, f, indent=2)


if __name__ == "__main__":
    main()

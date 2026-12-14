#!/usr/bin/env python3
"""
Inspect GameMaker game.unx OBJT and SPRT chunks for projectile/frog/scorpion objects,
including parent chains, sprite mask modes (precise vs bbox!), and events.
"""
import struct
from pathlib import Path

UNX_PATH = Path(__file__).resolve().parent.parent / "nuclear-throne" / "assets" / "game.unx"

TARGETS = {
    "projectile", "EnemyBullet1", "EnemyBullet2", "EnemyBullet3", "EnemyBullet4",
    "ToxicGas", "AcidStreak", "ScorpionBulletHit", "EBulletHit",
    "GoldScorpion", "Scorpion", "SuperFrog", "FrogQueen", "FrogQueenBall",
    "Exploder", "hitme", "enemy", "Wall", "TopCont", "BackCont", "GameCont",
}

def read_gm_str(data, ptr):
    # GameMaker string pointers in FORM files point directly to the null-terminated chars (length is 4 bytes before)
    if ptr <= 4 or ptr >= len(data):
        return ""
    end = data.find(b"\x00", ptr, min(ptr + 256, len(data)))
    if end == -1:
        return ""
    return data[ptr:end].decode("utf-8", errors="replace")

def parse_chunks(data):
    chunks = {}
    pos = 8
    while pos + 8 <= len(data):
        name = data[pos:pos+4].decode("ascii", errors="replace")
        size = struct.unpack_from("<I", data, pos+4)[0]
        chunks[name] = (pos+8, size)
        pos += 8 + size
    return chunks

def parse_list(data, off):
    count = struct.unpack_from("<I", data, off)[0]
    ptrs = struct.unpack_from(f"<{count}I", data, off + 4)
    return list(ptrs)

def main():
    with open(UNX_PATH, "rb") as f:
        data = f.read()
    chunks = parse_chunks(data)

    # Parse SPRT
    sprt_off, _ = chunks["SPRT"]
    sprt_ptrs = parse_list(data, sprt_off)
    sprites = []
    for idx, p in enumerate(sprt_ptrs):
        name_ptr, w, h, left, right, bottom, top, transparent, smooth, preload, bbox_mode, sep_masks, orig_x, orig_y = struct.unpack_from("<14i", data, p)
        # In GMS2.3+, after orig_y there's -1 (special version marker), sprite_type, ...
        # Let's check sep_masks & bbox_mode!
        # sep_masks: 0=AxisAlignedRect, 1=Precise, 2=RotatedRect
        name = read_gm_str(data, name_ptr)
        sprites.append({
            "id": idx, "name": name, "w": w, "h": h,
            "bbox": (left, top, right, bottom),
            "bbox_mode": bbox_mode, "sep_masks": sep_masks,
        })

    # Parse OBJT
    objt_off, _ = chunks["OBJT"]
    objt_ptrs = parse_list(data, objt_off)
    objects = []
    for idx, p in enumerate(objt_ptrs):
        # GMS2 OBJT entry:
        # name_ptr, sprite_id, visible, managed(GMS2.2.5+?), solid, depth, persistent, parent_id, mask_id, ...
        vals = struct.unpack_from("<12i", data, p)
        name = read_gm_str(data, vals[0])
        objects.append({"id": idx, "name": name, "raw": vals})

    # Detect whether 'managed' field is present (check if Wall has solid=1 or EnemyBullet1 has parent=projectile)
    by_name = {o["name"]: o for o in objects}
    eb2 = by_name.get("EnemyBullet2")
    eb1 = by_name.get("EnemyBullet1")
    proj = by_name.get("projectile")
    print("Raw header check:")
    for nm in ("projectile", "EnemyBullet1", "EnemyBullet2", "ToxicGas", "GoldScorpion", "SuperFrog", "Wall"):
        if nm in by_name:
            o = by_name[nm]
            print(f"  [{o['id']:4d}] {nm:16s} raw={o['raw'][:10]}")

    # Check sprite IDs & parent IDs with both offsets (managed present vs not)
    # If managed is present: [0]=name, [1]=sprite, [2]=visible, [3]=managed, [4]=solid, [5]=depth, [6]=persistent, [7]=parent, [8]=mask
    # Else:                  [0]=name, [1]=sprite, [2]=visible, [3]=solid, [4]=depth, [5]=persistent, [6]=parent, [7]=mask
    has_managed = (eb2["raw"][7] == eb1["id"])
    print(f"\nDetected GMS2.2.5+ managed field: {has_managed}")
    if has_managed:
        I_SPR, I_VIS, I_SOL, I_DEP, I_PER, I_PAR, I_MSK = 1, 2, 4, 5, 6, 7, 8
    else:
        I_SPR, I_VIS, I_SOL, I_DEP, I_PER, I_PAR, I_MSK = 1, 2, 3, 4, 5, 6, 7

    MASK_NAMES = {0: "AxisAlignedRect", 1: "PRECISE (per-pixel!)", 2: "RotatedRect"}

    print("\n=== Target Objects ===")
    for nm in sorted(TARGETS):
        o = by_name.get(nm)
        if not o:
            continue
        r = o["raw"]
        spr_id = r[I_SPR]
        par_id = r[I_PAR]
        msk_id = r[I_MSK]
        spr = sprites[spr_id] if 0 <= spr_id < len(sprites) else None
        msk = sprites[msk_id] if 0 <= msk_id < len(sprites) else spr
        # Build parent chain
        chain = []
        cur = par_id
        seen = set()
        while 0 <= cur < len(objects) and cur not in seen:
            seen.add(cur)
            chain.append(objects[cur]["name"])
            cur = objects[cur]["raw"][I_PAR]
        spr_desc = f"{spr['name']} ({spr['w']}x{spr['h']}, mask={MASK_NAMES.get(spr['sep_masks'], spr['sep_masks'])})" if spr else "None"
        msk_desc = f"{msk['name']} ({MASK_NAMES.get(msk['sep_masks'], msk['sep_masks'])})" if (msk and msk != spr) else "(same)"
        print(f"  {nm:18s} id={o['id']:3d} depth={r[I_DEP]:5d} vis={r[I_VIS]} sol={r[I_SOL]} parent={' -> '.join(chain) or 'None'}")
        print(f"      sprite: {spr_desc} | mask_override: {msk_desc}")

    # Also list ALL sprites matching EnemyBullet / Toxic / Scorpion / Frog
    print("\n=== Relevant Sprites ===")
    for s in sprites:
        low = s["name"].lower()
        if any(k in low for k in ("enemybullet", "toxic", "scorp", "frog", "acid", "glow")):
            print(f"  [{s['id']:4d}] {s['name']:30s} {s['w']:3d}x{s['h']:<3d} bbox={s['bbox']} bbox_mode={s['bbox_mode']} mask={MASK_NAMES.get(s['sep_masks'], s['sep_masks'])}")

if __name__ == "__main__":
    main()

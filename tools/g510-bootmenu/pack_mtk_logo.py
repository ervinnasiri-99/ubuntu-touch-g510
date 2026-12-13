#!/usr/bin/env python3
"""Pack a custom 720x1600 minimal splash into MediaTek logo.bin (replacing boot logo slots 0 and 38)."""
import pathlib
import struct
import zlib

STOCK_LOGO = pathlib.Path("/mnt/d/g510-ubports/backups/logo_stock.bin")
PPM_SPLASH = pathlib.Path("/tmp/bm_official/official_android.ppm")
OUT_LOGO = pathlib.Path("/mnt/d/g510-ubports/out/logo_g510_custom.bin")
MAX_PART_SIZE = 14 * 1024 * 1024


def ppm_to_mtk_bgra(ppm_path: pathlib.Path) -> bytes:
    raw = ppm_path.read_bytes()
    idx = raw.index(b"\n255\n") + 5
    rgb = raw[idx:]
    assert len(rgb) == 720 * 1600 * 3
    out = bytearray(720 * 1600 * 4)
    # MTK logo.bin 32bpp is BGRA (B, G, R, 0xFF)
    out[0::4] = rgb[2::3]
    out[1::4] = rgb[1::3]
    out[2::4] = rgb[0::3]
    out[3::4] = b"\xff" * (720 * 1600)
    return bytes(out)


def main():
    b = STOCK_LOGO.read_bytes()
    mtk_hdr = bytearray(b[:512])
    cnt, totsize = struct.unpack_from("<II", b, 512)
    offs = list(struct.unpack_from(f"<{cnt}I", b, 520)) + [totsize]

    blobs = [b[512 + offs[i]:512 + offs[i + 1]] for i in range(cnt)]
    custom_z = zlib.compress(ppm_to_mtk_bgra(PPM_SPLASH), 9)
    print(f"Custom compressed splash size: {len(custom_z)} B (stock[0]={len(blobs[0])} B, stock[38]={len(blobs[38])} B)")

    # Replace slot 0 (primary uboot splash) and slot 38 (secondary kernel splash)
    blobs[0] = custom_z
    if len(blobs) > 38:
        blobs[38] = custom_z

    header_tbl_sz = 8 + 4 * cnt
    new_offs = []
    cur = header_tbl_sz
    for bl in blobs:
        new_offs.append(cur)
        cur += len(bl)

    payload = struct.pack(f"<II{cnt}I", cnt, cur, *new_offs) + b"".join(blobs)
    assert len(payload) == cur
    # Update dsize in 512-byte MTK header
    struct.pack_into("<I", mtk_hdr, 4, len(payload))
    out_bytes = bytes(mtk_hdr) + payload
    assert len(out_bytes) <= MAX_PART_SIZE, f"Logo too large: {len(out_bytes)}"
    OUT_LOGO.write_bytes(out_bytes)
    print(f"Packed {OUT_LOGO} ({len(out_bytes)} B, {len(out_bytes)/1048576:.2f} MiB)")


if __name__ == "__main__":
    main()

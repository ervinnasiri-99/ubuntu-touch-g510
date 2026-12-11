#!/usr/bin/env python3
"""Pack an Android boot image (header v2, page_size=2048) for General Mobile GM 21 Plus (G510)."""
import argparse
import hashlib
import pathlib
import struct
import sys

BOOT_MAGIC = b"ANDROID!"
HEADER_SIZE_V2 = 1660
MAX_BOOT_PART_SIZE = 32 * 1024 * 1024


def align(n: int, page: int) -> int:
    return ((n + page - 1) // page) * page


def pad(data: bytes, page: int) -> bytes:
    rem = len(data) % page
    return data if rem == 0 else data + b"\x00" * (page - rem)


def extract_stock_fields(stock_boot: pathlib.Path):
    b = stock_boot.read_bytes()
    magic, ksz, kaddr, rsz, raddr, ssz, saddr, tags, pagesz, hdrver, osver = struct.unpack_from("<8s10I", b, 0)
    if magic != BOOT_MAGIC or hdrver != 2:
        raise ValueError(f"Unexpected stock boot header: magic={magic!r}, version={hdrver}")
    name = b[48:64]
    cmdline = b[64:64 + 512]
    extra_cmdline = b[608:608 + 1024]
    rdtbo_sz, rdtbo_off = struct.unpack_from("<IQ", b, 1632)
    dtbsz, dtbaddr = struct.unpack_from("<IQ", b, 1648)
    k_off = pagesz
    r_off = k_off + align(ksz, pagesz)
    s_off = r_off + align(rsz, pagesz)
    dtb_off = s_off + align(ssz, pagesz) + align(rdtbo_sz, pagesz)
    return {
        "kernel_addr": kaddr,
        "ramdisk_addr": raddr,
        "second_addr": saddr,
        "tags_addr": tags,
        "page_size": pagesz,
        "os_version": osver,
        "name": name,
        "cmdline": cmdline,
        "extra_cmdline": extra_cmdline,
        "dtb_addr": dtbaddr,
        "stock_ramdisk": b[r_off:r_off + rsz],
        "stock_dtb": b[dtb_off:dtb_off + dtbsz],
    }


def main():
    ap = argparse.ArgumentParser(description="Pack G510 Android boot.img (header v2)")
    ap.add_argument("--stock-boot", required=True, type=pathlib.Path, help="Read-only stock boot_a.img for header/ramdisk/DTB defaults")
    ap.add_argument("--kernel", required=True, type=pathlib.Path, help="Compiled Image.gz")
    ap.add_argument("--ramdisk", type=pathlib.Path, default=None, help="Optional custom ramdisk (defaults to stock ramdisk)")
    ap.add_argument("--dtb", type=pathlib.Path, default=None, help="Optional custom DTB (defaults to stock DTB)")
    ap.add_argument("--cmdline", type=str, default=None, help="Optional cmdline override")
    ap.add_argument("--out", required=True, type=pathlib.Path, help="Output boot.img path")
    args = ap.parse_args()

    meta = extract_stock_fields(args.stock_boot)
    kernel = args.kernel.read_bytes()
    ramdisk = args.ramdisk.read_bytes() if args.ramdisk else meta["stock_ramdisk"]
    dtb = args.dtb.read_bytes() if args.dtb else meta["stock_dtb"]
    pagesz = meta["page_size"]

    if args.cmdline is not None:
        raw_cmd = args.cmdline.encode("ascii")
        cmdline = raw_cmd[:512].ljust(512, b"\x00")
        extra_cmdline = raw_cmd[512:1536].ljust(1024, b"\x00")
    else:
        cmdline = meta["cmdline"]
        extra_cmdline = meta["extra_cmdline"]

    sha = hashlib.sha1()
    for blob in (kernel, ramdisk, b"", b"", dtb):
        sha.update(blob)
        sha.update(struct.pack("<I", len(blob)))
    digest = sha.digest().ljust(32, b"\x00")

    hdr = bytearray(pagesz)
    struct.pack_into(
        "<8s10I",
        hdr,
        0,
        BOOT_MAGIC,
        len(kernel),
        meta["kernel_addr"],
        len(ramdisk),
        meta["ramdisk_addr"],
        0,
        meta["second_addr"],
        meta["tags_addr"],
        pagesz,
        2,
        meta["os_version"],
    )
    hdr[48:64] = meta["name"]
    hdr[64:576] = cmdline
    hdr[576:608] = digest
    hdr[608:1632] = extra_cmdline
    struct.pack_into("<IQI", hdr, 1632, 0, 0, HEADER_SIZE_V2)
    struct.pack_into("<IQ", hdr, 1648, len(dtb), meta["dtb_addr"])

    out_bytes = bytes(hdr) + pad(kernel, pagesz) + pad(ramdisk, pagesz) + pad(dtb, pagesz)
    if len(out_bytes) > MAX_BOOT_PART_SIZE:
        sys.exit(f"ERROR: boot image {len(out_bytes)} B exceeds 32 MiB partition limit!")

    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes(out_bytes)
    h = hashlib.sha256(out_bytes).hexdigest()
    print(
        f"Packed {args.out} ({len(out_bytes)} B, {len(out_bytes)/1048576:.2f} MiB, sha256={h})\n"
        f"  kernel={len(kernel)} B @ 0x{meta['kernel_addr']:08x} | ramdisk={len(ramdisk)} B @ 0x{meta['ramdisk_addr']:08x} | dtb={len(dtb)} B @ 0x{meta['dtb_addr']:08x}"
    )


if __name__ == "__main__":
    main()

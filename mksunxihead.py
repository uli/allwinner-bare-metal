#!/usr/bin/env python3
"""Fill in the Allwinner "eGON.BT0" head of an SPL image (H616 SD boot).

Usage:  mksunxihead.py [--head-size N] [--block-size N] [--sram-size N]
                      in.bin out.bin

The vendor BROM of the H616 loads the first 32 KiB of SD-card sector 16
(byte 8 KiB) into SRAM A1, checks the head that starts at that offset for the
"eGON"/"BT0" magic and executes the image's first instruction, which therefore
has to be a branch over the head (u-boot/board/sunxi/README.sunxi64,
u-boot/include/sunxi_image.h).

The SPL's own assembly head (h616_spl_head.S) emits every field of
struct boot_file_head, so this tool only has to compute the values that depend
on the final image size:

  b_instruction  offset 0x00:  "b" over the head,
                               0xea000000 | (head_size / 4 - 2)
  magic          offset 0x04:  "eGON.BT0"
  length         offset 0x0c:  the size of the padded image, a multiple of the
                               block size (u-boot/tools/mksunxiboot.c: 0x2000;
                               u-boot/tools/sunxi_egon.c requires % 512 == 0)
  spl_signature  offset 0x14:  "SPL" + SPL_DRAM_HEADER_VERSION (the vendor
                               pub_head_size field; 0x18/0x1c are the
                               fel_script_address / fel_uEnv_length fields,
                               written by sunxi-fel)
  check_sum      offset 0x08:  the sum of all 32-bit little-endian words of
                               the padded image, with this field set to
                               BROM_STAMP_VALUE 0x5f0a6c39 while summing
                               (u-boot/tools/mksunxiboot.c: gen_check_sum())

Everything else - dram_size, dt_name_offset, the string pool - is left exactly
as the SPL emitted it. The image is padded with zero bytes to a multiple of
the block size; zeros do not change the sum, so the checksum is the same for
the padded and the unpadded image (that is what makes the BROM's and the
tool's sums agree).
"""

import argparse
import struct
import sys

# u-boot/include/sunxi_image.h
BOOT0_MAGIC = b"eGON.BT0"
BROM_STAMP_VALUE = 0x5F0A6C39
SPL_SIGNATURE = b"SPL"
SPL_MAJOR_BITS = 3
SPL_MINOR_BITS = 5
SPL_DRAM_HEADER_VERSION = ((0 & ((1 << SPL_MAJOR_BITS) - 1)) << SPL_MINOR_BITS) | (
    3 & ((1 << SPL_MINOR_BITS) - 1)
)
# u-boot/tools/mksunxiboot.c: SD images are fine with 512 B blocks, NAND needs
# 8 KiB; u-boot pads to the larger value, which is also the size of SRAM A1.
BLOCK_SIZE = 0x2000
# u-boot: SUNXI_SRAM_SIZE / CONFIG_SUNXI_SRAM_ADDRESS for SUN50I_GEN_H6.
SRAM_SIZE = 0x8000
HEAD_ALIGN = 32  # "The header must be a multiple of 32 bytes" (VBAR alignment)


def parse_number(text):
    try:
        return int(text, 0)
    except ValueError:
        raise argparse.ArgumentTypeError("not a number: %s" % text)


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("in_file", help="flat binary that starts with the head")
    ap.add_argument("out_file", help="padded image with the head filled in")
    ap.add_argument("--head-size", type=parse_number, default=0x60,
                    help="sizeof(struct boot_file_head), default 0x60")
    ap.add_argument("--block-size", type=parse_number, default=BLOCK_SIZE,
                    help="padding granularity, default 0x2000")
    ap.add_argument("--sram-size", type=parse_number, default=SRAM_SIZE,
                    help="size the BROM loads, default 0x8000")
    args = ap.parse_args(argv)

    if args.head_size % HEAD_ALIGN or args.head_size < 0x18:
        return "head size %#x is not a multiple of %d or too small" % (
            args.head_size, HEAD_ALIGN)
    if args.block_size % 512 or args.block_size < 512:
        return "block size %#x is not a multiple of 512" % args.block_size

    with open(args.in_file, "rb") as f:
        data = bytearray(f.read())

    if len(data) < args.head_size:
        return "%s is smaller than the head (%d < %#x)" % (
            args.in_file, len(data), args.head_size)
    # u-boot/tools/sunxi_egon.c: egon_verify_header()
    if struct.unpack_from("<I", data, 0)[0] & 0xFF000000 != 0xEA000000:
        return "%s does not start with an ARM branch instruction" % args.in_file
    if len(data) > args.sram_size:
        return "%s (%#x bytes) does not fit into the %#x bytes the BROM loads" % (
            args.in_file, len(data), args.sram_size)

    padded = max(args.block_size,
                 ((len(data) + args.block_size - 1) // args.block_size)
                 * args.block_size)
    payload = len(data)
    data += bytes(padded - payload)

    # b_instruction: "b" to the first instruction behind the head. The BROM
    # runs this at vector offset 0x0, where ARM's prefetch-abort vector is,
    # hence the branch; the offset is relative to the instruction's own PC + 8.
    struct.pack_into("<I", data, 0,
                     0xEA000000 | ((args.head_size // 4 - 2) & 0x00FFFFFF))
    data[4:12] = BOOT0_MAGIC
    struct.pack_into("<I", data, 0x0C, padded)
    data[0x14:0x18] = SPL_SIGNATURE + bytes([SPL_DRAM_HEADER_VERSION])

    # gen_check_sum() of u-boot/tools/mksunxiboot.c
    struct.pack_into("<I", data, 8, BROM_STAMP_VALUE)
    checksum = sum(struct.unpack("<%dI" % (padded // 4), data)) & 0xFFFFFFFF
    struct.pack_into("<I", data, 8, checksum)

    with open(args.out_file, "wb") as f:
        f.write(data)

    print("mksunxihead: %s: image %#x bytes (payload %#x), check_sum %#010x"
          % (args.out_file, padded, payload, checksum))
    return 0


if __name__ == "__main__":
    result = main(sys.argv[1:])
    if result:
        print("mksunxihead.py: %s" % result, file=sys.stderr)
        sys.exit(1)


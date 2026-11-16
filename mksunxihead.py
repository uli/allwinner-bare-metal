#!/usr/bin/env python3
"""Fill in the Allwinner "eGON.BT0" head of an SPL image (H616 SD boot).

Usage:  mksunxihead.py [--head-size N] [--block-size N] [--sram-size N]
                      in.bin out.bin
        mksunxihead.py --check image.bin   # audit only, writes nothing

The vendor BROM of the H616 loads the first 32 KiB of SD-card sector 16
(byte 8 KiB) into SRAM A1, checks the head that starts at that offset for the
"eGON"/"BT0" magic and executes the image's first instruction, which therefore
has to be a branch over the head (u-boot/board/sunxi/README.sunxi64,
u-boot/include/sunxi_image.h).

The SPL's own assembly head (h616_spl_head.S) emits every field of
struct boot_file_head, so this tool only has to compute the values that depend
on the final image size:

  b_instruction  offset 0x00 (OFF_BRANCH):  "b" over the head,
                               0xea000000 | (head_size / 4 - 2)
  magic[8]       offset 0x04..0x0b (OFF_MAGIC): the 8 bytes "eGON.BT0", and
                               nothing else - the BROM compares all 8 bytes
                               with the 8-byte BOOT0_MAGIC (mksunxiboot.c:
                               memcpy(img.header.magic, BOOT0_MAGIC, 8);
                               sunxi_egon.c: memcmp(header->magic, BOOT0_MAGIC,
                               sizeof(header->magic))), so writing anything
                               into 0x08..0x0b destroys ".BT0" and the image
                               is rejected without a diagnostic
  check_sum      offset 0x0c (OFF_CHECK_SUM): the sum of all 32-bit
                               little-endian words of the padded image, with
                               this field set to BROM_STAMP_VALUE 0x5f0a6c39
                               while summing (u-boot/tools/mksunxiboot.c:
                               gen_check_sum(); the sum is written back as it
                               is, it is NOT "BROM_STAMP_VALUE - sum")
  length         offset 0x10 (OFF_LENGTH): the size of the padded image, a
                               multiple of the block size
                               (u-boot/tools/mksunxiboot.c: 0x2000;
                               u-boot/tools/sunxi_egon.c requires % 512 == 0)
  spl_signature  offset 0x14 (OFF_SIGNATURE): "SPL" + SPL_DRAM_HEADER_VERSION
                               (the vendor pub_head_size field; 0x18/0x1c are
                               the fel_script_address / fel_uEnv_length
                               fields, written by sunxi-fel)

Everything else - dram_size, dt_name_offset, the string pool - is left exactly
as the SPL emitted it. The image is padded with zero bytes to a multiple of
the block size; zeros do not change the sum, so the checksum is the same for
the padded and the unpadded image (that is what makes the BROM's and the
tool's sums agree).

The offsets above are the field offsets of struct boot_file_head
(u-boot/include/sunxi_image.h), which h616_spl_head.S mirrors field by field
and size-checks with ".if (. - spl_head) != AWBM_BOARD_SPL_HEAD_SIZE .error".
They are named as the OFF_* constants below, derived from the order of the
struct's fields, checked against each other before anything is written
(head_layout_is_consistent()), and the image this tool writes is re-read and
run through the BROM's own checks (verify()). The reason for the checks is the
failure mode: a head the BROM rejects is answered with a fall-through to the
next boot device, i.e. a board that prints NOTHING and lights nothing, so a
head that does not satisfy the BROM has to fail this build.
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
# The field offsets of struct boot_file_head (u-boot/include/sunxi_image.h),
# derived from the struct's own field order and NOT from memory:
#   uint32_t b_instruction;
#   uint8_t  magic[8];                      "eGON.BT0", all 8 bytes
#   uint32_t check_sum;
#   uint32_t length;
#   union { uint32_t pub_head_size; uint8_t spl_signature[4]; };
#   uint32_t fel_script_address, fel_uEnv_length, dt_name_offset, dram_size,
#            boot_media;
#   uint32_t string_pool[13];
# => check_sum 0x0c, length 0x10, spl_signature 0x14, sizeof() 0x60.
# h616_spl_head.S emits the same layout and main() verifies the result.
MAGIC_LEN = 8  # the BROM's magic compare is 8 bytes wide
OFF_BRANCH = 0x00
OFF_MAGIC = OFF_BRANCH + 4
OFF_CHECK_SUM = OFF_MAGIC + MAGIC_LEN
OFF_LENGTH = OFF_CHECK_SUM + 4
OFF_SIGNATURE = OFF_LENGTH + 4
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


def brom_check(data, head_size):
    """Run the boot ROM's own list of checks over the bytes of an image.

    This is the list the BROM applies before it executes a single instruction
    of the image (u-boot/tools/sunxi_egon.c egon_verify_header() is u-boot's
    copy of it): an ARM branch at 0x00, the MAGIC_LEN magic bytes at OFF_MAGIC
    equal to BOOT0_MAGIC, a 512-byte-aligned "length" at OFF_LENGTH that the
    image reaches, and the check_sum relation of gen_check_sum(). A head that
    fails any of it is answered by the BROM with a silent fall-through to the
    next boot device (SD sector 16, then MMC2, then SPI NOR, then the USB FEL
    loop - u-boot/board/sunxi/README.sunxi64), i.e. a board that prints
    NOTHING and lights nothing. That failure mode is why this file can run the
    checks over any image: its own output (verify()) and a foreign image
    (--check).

    Returns (None, fields) when the head passes and (error, fields) when it
    does not. `fields` says what the head reads: branch, magic, length,
    check_sum, and "sum" = the BROM's sum over the whole 32-bit words of
    `data` with the check_sum field replaced by the stamp. Trailing bytes that
    do not form a word are ignored, and zero padding - the kind this tool
    appends - does not change the sum, so the sum over the 32 KiB the BROM
    loads equals the sum over the image it loaded.
    """
    fields = {}
    if len(data) < head_size:
        return ("the image is %#x bytes, shorter than the head %#x"
                % (len(data), head_size)), fields

    fields["branch"] = struct.unpack_from("<I", data, OFF_BRANCH)[0]
    fields["magic"] = bytes(data[OFF_MAGIC:OFF_MAGIC + MAGIC_LEN])
    fields["length"] = struct.unpack_from("<I", data, OFF_LENGTH)[0]
    fields["check_sum"] = struct.unpack_from("<I", data, OFF_CHECK_SUM)[0]
    stamped = bytearray(data)
    struct.pack_into("<I", stamped, OFF_CHECK_SUM, BROM_STAMP_VALUE)
    fields["sum"] = (sum(struct.unpack("<%dI" % (len(stamped) // 4), stamped))
                     & 0xFFFFFFFF)

    if fields["branch"] & 0xFF000000 != 0xEA000000:
        return ("offset %#x is not an ARM branch instruction (%#010x), and the "
                "BROM runs it" % (OFF_BRANCH, fields["branch"])), fields
    if fields["magic"] != BOOT0_MAGIC:
        return (
            "the %d magic bytes at %#x are %r, not %r - the BROM compares all "
            "%d bytes and rejects the image, which boots NOTHING"
            % (MAGIC_LEN, OFF_MAGIC, fields["magic"], BOOT0_MAGIC, MAGIC_LEN)
        ), fields
    if fields["length"] & 511:
        return ("length %#x at %#x is not 512-byte aligned"
                % (fields["length"], OFF_LENGTH)), fields
    if len(data) < fields["length"]:
        return ("the image is %#x bytes, short of the %#x bytes its length "
                "field announces" % (len(data), fields["length"])), fields
    if fields["sum"] != fields["check_sum"]:
        return ("check_sum at %#x is %#010x, the BROM's sum over the image is "
                "%#010x" % (OFF_CHECK_SUM, fields["check_sum"], fields["sum"])
                ), fields
    return None, fields


def verify(path, length, check_sum, head_size):
    """Re-read the image this tool just wrote and audit it as the BROM would.

    brom_check() over the file, plus the two fields the tool computed: the
    length in the head must be the size that was written, the stored check_sum
    must be the sum that was computed (brom_check() already relates it to the
    file). Returns None on success, the error text otherwise, which main()
    turns into exit(1): a head the BROM rejects is a board that prints
    nothing, so it has to be a build error.
    """
    with open(path, "rb") as f:
        data = bytearray(f.read())

    error, fields = brom_check(data, head_size)
    if error:
        return "%s: %s" % (path, error)
    if fields["length"] != length:
        return "%s: length at %#x is %#x, expected %#x" % (
            path, OFF_LENGTH, fields["length"], length)
    if fields["check_sum"] != check_sum:
        return "%s: check_sum at %#x is %#010x, expected %#010x" % (
            path, OFF_CHECK_SUM, fields["check_sum"], check_sum)
    return None


def check_head(path, head_size):
    """The --check mode: audit an existing image with the BROM's rules.

    Nothing is written. This is the host-side check of an image that is about
    to go onto a card, and the way to compare a foreign, known-good SPL (for
    instance a working distro's, with the 32 KiB the BROM loads taken out of
    the card at byte 8192: bs=1024 skip=8 count=32) against the head this
    repository produces.
    """
    with open(path, "rb") as f:
        data = bytearray(f.read())

    error, fields = brom_check(data, head_size)
    if fields:
        print("mksunxihead: %s: %d bytes, branch %#010x, magic %r, "
              "length %#x, check_sum %#010x, BROM sum %#010x"
              % (path, len(data), fields.get("branch", 0),
                 fields.get("magic", b""), fields.get("length", 0),
                 fields.get("check_sum", 0), fields.get("sum", 0)))
    if error:
        return "%s: %s" % (path, error)
    return None


def head_layout_is_consistent(head_size):
    """The OFF_* constants have to describe one struct boot_file_head.

    A constant that drifted is a head the BROM rejects, i.e. a board that
    prints nothing, so it is checked here, on every build.
    """
    if not (
        OFF_MAGIC == OFF_BRANCH + 4
        and OFF_CHECK_SUM == OFF_MAGIC + MAGIC_LEN
        and OFF_LENGTH == OFF_CHECK_SUM + 4
        and OFF_SIGNATURE == OFF_LENGTH + 4
        and OFF_SIGNATURE + 4 <= head_size
    ):
        return ("the head field offsets (%#x %#x %#x %#x %#x) are not the "
                "layout of struct boot_file_head"
                % (OFF_BRANCH, OFF_MAGIC, OFF_CHECK_SUM, OFF_LENGTH,
                   OFF_SIGNATURE))
    return None


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("in_file", help="flat binary that starts with the head")
    ap.add_argument("out_file", nargs="?",
                    help="padded image with the head filled in "
                         "(omit it with --check)")
    ap.add_argument("--check", action="store_true",
                    help="only audit in_file with the BROM's checks (see "
                         "check_head()); writes nothing")
    ap.add_argument("--head-size", type=parse_number, default=0x60,
                    help="sizeof(struct boot_file_head), default 0x60")
    ap.add_argument("--block-size", type=parse_number, default=BLOCK_SIZE,
                    help="padding granularity, default 0x2000")
    ap.add_argument("--sram-size", type=parse_number, default=SRAM_SIZE,
                    help="size the BROM loads, default 0x8000")
    args = ap.parse_args(argv)

    layout_error = head_layout_is_consistent(args.head_size)
    if layout_error:
        return layout_error
    if args.head_size % HEAD_ALIGN or args.head_size < 0x18:
        return "head size %#x is not a multiple of %d or too small" % (
            args.head_size, HEAD_ALIGN)
    if args.block_size % 512 or args.block_size < 512:
        return "block size %#x is not a multiple of 512" % args.block_size

    if args.check:
        return check_head(args.in_file, args.head_size)
    if not args.out_file:
        return "an output file is needed (or use --check to only audit one)"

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
    struct.pack_into("<I", data, OFF_BRANCH,
                     0xEA000000 | ((args.head_size // 4 - 2) & 0x00FFFFFF))
    # The magic is 8 bytes and the BROM compares all of them, so this write
    # must stay exactly [OFF_MAGIC, OFF_MAGIC + MAGIC_LEN): 0x08..0x0b is
    # ".BT0", not padding, and clobbering it is what makes the BROM reject the
    # image and the board stay silent.
    data[OFF_MAGIC:OFF_MAGIC + MAGIC_LEN] = BOOT0_MAGIC
    # length (offset 0x10): the size of the padded image, u-boot
    # mksunxiboot.c's ALIGN(file_size + sizeof(head), BLOCK_SIZE); the tool
    # pads the image itself, so "padded" already includes the head.
    struct.pack_into("<I", data, OFF_LENGTH, padded)
    data[OFF_SIGNATURE:OFF_SIGNATURE + 4] = (
        SPL_SIGNATURE + bytes([SPL_DRAM_HEADER_VERSION]))

    # gen_check_sum() of u-boot/tools/mksunxiboot.c, on the check_sum field at
    # offset 0x0c: fill it with the stamp, sum the length/4 words of the
    # padded image, write the sum back into that same field.
    struct.pack_into("<I", data, OFF_CHECK_SUM, BROM_STAMP_VALUE)
    checksum = sum(struct.unpack("<%dI" % (padded // 4), data)) & 0xFFFFFFFF
    struct.pack_into("<I", data, OFF_CHECK_SUM, checksum)

    with open(args.out_file, "wb") as f:
        f.write(data)

    # The BROM's checks over the file that was just written (see brom_check()
    # and verify()): this is the gate that turns a head the BROM rejects -
    # total silence on the board - into a build failure.
    error = verify(args.out_file, padded, checksum, args.head_size)
    if error:
        return error

    print("mksunxihead: %s: image %#x bytes (payload %#x), check_sum %#010x"
          % (args.out_file, padded, payload, checksum))
    return 0


if __name__ == "__main__":
    result = main(sys.argv[1:])
    if result:
        print("mksunxihead.py: %s" % result, file=sys.stderr)
        sys.exit(1)


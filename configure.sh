#!/bin/bash

# configurable parameters
test -n "$STACK_PROT" && STACK_PROT_FLAGS="-fstack-protector-strong"
test -n "$UBSAN" && UBSAN_FLAGS="-fsanitize=object-size -fsanitize=null -fsanitize=bounds -fsanitize=alignment -fsanitize-address-use-after-scope"
test -n "$UBSAN_FULL" && UBSAN_FLAGS="-fsanitize=undefined -fno-sanitize=float-cast-overflow -fno-sanitize=pointer-overflow -fsanitize=vptr -fsanitize=bounds-strict"
test "$GDBSTUB" == "on" && GDB=1 || GDB=0
test "$LIBH3_MMC" == "off" && LIBH3_MMC=0 || LIBH3_MMC=1
test -n "$PLATFORM" && PLATFORM="$PLATFORM" || PLATFORM="h3"

test -z "$OSDIR" && OSDIR=`pwd`
test -z "$LIBH3DIR" && LIBH3DIR=$OSDIR/lib-h3
test -z "$LWIPDIR" && LWIPDIR=$OSDIR/lwip/src
test -z "$SYSROOT" && SYSROOT=~/x-tools/arm-unknown-eabihf/arm-unknown-eabihf
test -z "$CROSS_COMPILE" && CROSS_COMPILE=~/x-tools/arm-unknown-eabihf/bin/arm-unknown-eabihf-
test -z "$CROSS_COMPILE_AARCH64" && CROSS_COMPILE_AARCH64=aarch64-linux-gnu-
test -z "$OBJDIR" && OBJDIR=$OSDIR/build

# The lib-h3 SD backend (lib-h3/lib-hal/src/h3/sdcard/diskio.c, added to
# SOURCES below when LIBH3_MMC is on) is H3-only: on the H616 the fatfs
# disk_* entry points are provided by fs.c plus fatfs/mmc_sunxi.c, so lib-h3's
# file would duplicate them. -DLIBH3_MMC also guards the lib-h3 pin setup in
# fs.c.
test "$PLATFORM" == h616 && LIBH3_MMC=0
test "$LIBH3_MMC" == 1 && LIBH3_MMC_FLAGS="-DLIBH3_MMC -DSD_WRITE_SUPPORT"
test "$PLATFORM" == h3 && LIBH3_LDFLAGS="-lh3" || LIBH3_LDFLAGS=""

test "$GDB" == 1 && GDB_FLAGS="-DGDBSTUB"

# Platform-specific build parameters.
# lib-h3 (drivers: codec, SD, VE, ...) and lib-arm (startup/cache asm) are
# H3-only; the H616 build drives the hardware directly and has no ARMv7
# hyp-mode gdb stub. lwIP runs in cooperative mainloop mode (NO_SYS=1), so
# its OS abstraction is compiled out on both platforms; network.c talks to
# the lib-h3 EMAC driver on H3 and to emac_h616.c on H616.
if test "$PLATFORM" == h616; then
  AWBM_CPUFLAGS="-mcpu=cortex-a53 -mfpu=neon-vfpv4"
  # Application base = the DRAM base, the same on both platforms (h616 used
  # 0x49000000, a hole kept free for Jailhouse, which is not supported).
  # Must match AWBM_BASE_ADDR in fixed_addr.h, the ". =" of the linker
  # script and AWBM_BOARD_LOAD_ADDR in the board header.
  AWBM_LOAD_ADDR="0x40000000"
  LIBH3_LDFLAGS=""
  LIBARM_LDFLAGS=""
  GDB=0
  GDB_FLAGS=""
else
  AWBM_CPUFLAGS="-mcpu=cortex-a7 -mfpu=neon"
  AWBM_LOAD_ADDR="0x40000000"
  LIBARM_LDFLAGS="-larm"
fi

if test "$PLATFORM" == h616; then
  LINKER_LD="linker_h616.ld"
else
  LINKER_LD="linker.ld"
fi

# Board-specific settings (console and SD pins, MDIO address, RGMII/RMII mode
# and delays, VBUS, LEDs, DRAM parameters, CPU frequency, ...). One board per
# file: the framework's reference board, the OrangePi Zero2, is board_opiz2.h
# and is board.h's built-in board of PLATFORM=h616 (board_h3.h is the built-in
# board of PLATFORM=h3). BOARD=<board> selects a board file, which board.h
# includes as AWBM_BOARD_HEADER in place of its built-in board - a board file
# describes a whole board, it is not a diff against the reference board (board.h
# explains why, and board_x96q.h is the example). Spellings:
#
#   BOARD=x96q                 short name  -> $OSDIR/board_x96q.h
#   BOARD=board_x96q.h         file name   -> $OSDIR/board_x96q.h
#   BOARD=../mybox/board_foo.h path, quoted include, resolved as written
#
# A name that resolves to no readable file is an error: silently keeping the
# built-in board would build a description of the wrong hardware. The single
# quotes keep the inner quotes intact for the compiler, so
# "#include AWBM_BOARD_HEADER" expands to a quoted file name.
if test -n "$BOARD"; then
  case "$BOARD" in
  */*) BOARD_FILE="$BOARD" ;;
  *.h) BOARD_FILE="$OSDIR/$BOARD" ;;
  *) BOARD_FILE="$OSDIR/board_${BOARD}.h" ;;
  esac
  if ! test -r "$BOARD_FILE"; then
    echo "configure.sh: BOARD=$BOARD: no board file \"$BOARD_FILE\"" >&2
    echo -n "configure.sh: boards this tree has:" >&2
    for f in "$OSDIR"/board_*.h; do
      test -f "$f" && echo -n " ${f#"$OSDIR"/board_}"
    done
    echo -n " (as .h files in $OSDIR)" >&2
    echo >&2
    exit 1
  fi
  BOARD_FLAGS="-DAWBM_BOARD_HEADER='\"$BOARD_FILE\"'"
  BOARD_SELECTED="$BOARD_FILE"
else
  # No BOARD= : board.h includes the built-in board of the platform, which is
  # the OrangePi Zero2 (board_opiz2.h) on the H616 and a generic H3 board
  # (board_h3.h) on the H3.
  test "$PLATFORM" == h616 &&
    BOARD_SELECTED="built-in reference board (OrangePi Zero2, board_opiz2.h)" ||
    BOARD_SELECTED="built-in board (generic Allwinner H3 board, board_h3.h)"
fi

OPT_FLAGS="$STACK_PROT_FLAGS $UBSAN_FLAGS $GDB_FLAGS $LIBH3_MMC_FLAGS $BOARD_FLAGS -DAWBM_PLATFORM_${PLATFORM}"

test -z "$MAKE" && MAKE=make

test -z "$CC" && CC=${CROSS_COMPILE}gcc
test -z "$CXX" && CXX=${CROSS_COMPILE}g++
test -z "$OBJCOPY" && OBJCOPY=${CROSS_COMPILE}objcopy
test -z "$AR" && AR=${CROSS_COMPILE}ar


test -e build.ninja && ninja -t clean

if [[ "$CC" == *clang* ]]; then
  CC="$CC -target arm-none-eabihf --sysroot $SYSROOT"
  COMPILER_LDFLAGS="`find $SYSROOT/.. -name libgcc.a` -L $SYSROOT/lib"
  COMPILER_CFLAGS="-fno-delete-null-pointer-checks"
else
  COMPILER_LDFLAGS="-lgcc"
fi
[[ "$CXX" == *clang++* ]] && CXX="$CXX -target arm-none-eabihf --sysroot $SYSROOT"

cat <<EOT >build.ninja.common
aw_cc = $CC
aw_cxx = $CXX

aw_common_flags = -g -O2 $AWBM_CPUFLAGS -mfloat-abi=hard -ffreestanding \$
  -DREENTRANT_SYSCALLS_PROVIDED -D__DYNAMIC_REENT__ -DALLWINNER_BARE_METAL \$
  -I $LIBH3DIR/lib-h3/include -I $LIBH3DIR/lib-arm/include -I $LIBH3DIR/lib-hal/include -DORANGE_PI_ONE \$
  -I $LWIPDIR/include $OPT_FLAGS

aw_cflags = \$aw_common_flags -Wall -Wextra -I $OSDIR -I $OSDIR/tinyusb/src

aw_cxxflags = \$aw_common_flags -nostdlib -Wall -Wextra -I $OSDIR -I $OSDIR/tinyusb/src

aw_ldflags = -T $OSDIR/$LINKER_LD -nostdlib

aw_sysroot = $SYSROOT

rule cc
  depfile = \$out.d
  command = $CC -MD -MF \$out.d \$aw_cflags \$cflags -c \$in -o \$out
rule cxx
  depfile = \$out.d
  command = $CXX -MD -MF \$out.d \$aw_cxxflags \$cxxflags -c \$in -o \$out
# Applications in examples/ are compiled with "-I $OSDIR" PREPENDED:
# aw_cflags appends -I $OSDIR only *after* the three lib-h3 include
# directories, and lib-h3 ships incompatible uart.h / rtc.h copies that a
# quoted #include "uart.h" in an application would otherwise resolve to.
rule example_cc
  depfile = \$out.d
  command = $CC -MD -MF \$out.d -I $OSDIR \$aw_cflags \$cflags -c \$in -o \$out
rule example_cxx
  depfile = \$out.d
  command = $CXX -MD -MF \$out.d -I $OSDIR \$aw_cxxflags \$cxxflags -c \$in -o \$out
rule link
  command = $CC \$aw_cflags \$cflags \$aw_ldflags -o \$out \$in -Wl,--wrap,__stack_chk_fail -Wl,-wrap,__malloc_lock -Wl,-wrap,__malloc_unlock -Wl,-wrap,system -lc \$
            -L$OSDIR -L$LIBH3DIR/lib-h3/lib_h3 -L$LIBH3DIR/lib-arm/lib_h3 \$libs -los $LIBH3_LDFLAGS $LIBARM_LDFLAGS -lc -lm $COMPILER_LDFLAGS

rule bin
  command = $OBJCOPY -O binary --remove-section .uncached \$in \$out
EOT

# ---------------------------------------------------------------------------
# THE H616 SD-CARD BOOT STAGE (the SPL) - emitted for PLATFORM=h616 only.
#
# The H616 BROM runs in AArch32 at EL3: it loads the first 32 KiB of SD-card
# sector 16 (byte 8 KiB) into SRAM A1 at 0x00020000 and jumps into it when the
# 96-byte head there says "eGON.BT0", so a bootable SD card needs a first
# stage of this repository. It initializes the clocks and
# the DRAM, loads the application image from sector 80 (byte 40 KiB, the slot
# rule sdimg writes it to) and enters it at AArch32 EL1 - no U-Boot, no ARM
# Trusted Firmware, no AArch64 (the U-Boot + aarch64_shim.S path stays
# available and unchanged).
#
# The SPL is linked at the base of SRAM A1 by linker_h616_spl.ld and has to
# stay below the 32 KiB the BROM loads. It links no library at all, so its
# objects come from a separate source list and separate rules:
#   h616_spl_head.S  the eGON head, the entry code and the EL3 -> EL1 hand-off
#   h616_spl.c       clocks -> DRAM -> SD card -> application
#   h616_spl_sys.c   console, fatal, memcpy/memset, udelay, fatfs glue
#   h616_dram.c      the DRAM controller/PHY bring-up (u-boot port)
#   ports.c          set_pin_mode()/set_pin_pull()/set_pin_drive()
#   fatfs/mmc_sunxi.c the SMHC card driver (its own disk_status() is in
#                    h616_spl_sys.c, fatfs itself is not linked)
# The objects go to $OBJDIR/spl/, so they can never collide with the
# framework's objects of the same source (ports.o, fatfs/mmc_sunxi.o).
#
# "-fno-stack-protector" and "-fno-sanitize=undefined" neutralize the
# OPT_FLAGS of STACK_PROT=1 / UBSAN=1: the guards and the sanitizer handlers
# live in a library the SPL does not link. The link is -nostdlib and the
# entry point is _start of h616_spl_head.S.
# ---------------------------------------------------------------------------
if test "$PLATFORM" == h616; then
SPL_SOURCES="h616_spl_head.S h616_spl.c h616_spl_sys.c h616_dram.c ports.c fatfs/mmc_sunxi.c"
cat <<EOT >>build.ninja.common
rule spl_cc
  depfile = \$out.d
  command = $CC -MD -MF \$out.d \$aw_cflags -fno-stack-protector -fno-sanitize=undefined -ffreestanding -c \$in -o \$out

rule spl_link
  command = $CC \$aw_cflags -nostdlib -T $OSDIR/linker_h616_spl.ld -Wl,--build-id=none -o \$out \$in

rule spl_bin
  command = $OBJCOPY -O binary \$in \$out

# The last step of the SPL image: pad it, fill in the head's branch, length,
# "SPL" signature and check_sum (mksunxihead.py; head size 0x60 =
# AWBM_BOARD_SPL_HEAD_SIZE of the board file's section 7b = sizeof(struct
# boot_file_head)).
rule spl_head
  command = python3 $OSDIR/mksunxihead.py \$in \$out

EOT
fi

# THE AArch64 SECONDARY-CORE TRAMPOLINE (PLATFORM=h616 only).
#
# smp_h616.c has to release the core in 64-bit mode into smp_a64_trampoline.S,
# which ERETs from AArch64 EL3 to the AArch32 EL3 entry of boot.S. The
# three rules below turn that source into an AArch32 data object: as an
# AArch64 object, objcopy'd to a raw image, and that image wrapped as an ARM
# object whose symbols _binary_smp_a64_trampoline_bin_start
# / _end smp_h616.c reads. The last rule works inside $OBJDIR with plain file
# names so that objcopy derives those symbols from the basename, whatever
# $OBJDIR is. a64_bin rejects a blob with relocations: objcopy -O binary
# does not apply them, so such a blob silently runs with their fields left
# at 0.

if test "$PLATFORM" == h616; then
cat <<EOT >>build.ninja.common
rule a64_cc
  command = ${CROSS_COMPILE_AARCH64}gcc -c -x assembler-with-cpp -ffreestanding -mgeneral-regs-only -D__ASSEMBLY__ -DAWBM_PLATFORM_h616 $BOARD_FLAGS -I $OSDIR -o \$out \$in

rule a64_bin
  command = ${CROSS_COMPILE_AARCH64}readelf -r \$in | grep -q R_AARCH64 && { echo "ERROR: \$in has a relocation; objcopy -O binary would leave it zero" >&2; exit 1; }; ${CROSS_COMPILE_AARCH64}objcopy -O binary \$in \$out

rule a64_blob
  command = bash -c "cd $OBJDIR && $OBJCOPY -I binary -O elf32-littlearm -B arm smp_a64_trampoline.bin smp_a64_trampoline_blob.o"

EOT
fi

# IMAGE GENERATION: "rule uimg" wraps an application .bin in the legacy
# image header (mkimage -A arm -O u-boot -T firmware -C none -a <load
# address>) that the SPL of both platforms loads as its second stage, and
# "rule sdimg" produces a bootable SD-card image: the SPL at byte 8 KiB
# (sector 16, where every Allwinner BROM looks), the .uimg at byte 40 KiB
# (sector 80, the slot both SPLs read) and a FAT32 filesystem from 4 MiB.
# The two platforms differ only in the SPL they write at 8 KiB: the
# prebuilt H3 $OSDIR/sunxi-spl.bin, or the H616 $OBJDIR/h616_spl.bin that
# the rules above build. Both are 32 KiB images with an "eGON.BT0" head.

if test "$PLATFORM" != h616; then
cat <<EOT >>build.ninja.common
rule uimg
  command = mkimage -A arm -O u-boot -T firmware -d \$in \$out -C none -a $AWBM_LOAD_ADDR

# SD-card image: a FAT filesystem, the sunxi SPL at 8 KiB and the .uimg at
# 40 KiB. $initfs_dir (the directory copied into the filesystem) is a
# top-level ninja variable, defined in build.ninja - ninja aborts a command
# that references an undefined variable; an edge may override it.
# The last command is "test ! -e ... || mcopy" on purpose: the "test -e ...
# && mcopy" form exits 1 when the directory does not exist and thereby fails
# the whole edge.
rule sdimg
  command = dd status=none if=/dev/zero of=\$out.fs bs=1M count=60 ; \$
            mkfs.vfat -F 32 \$out.fs ; \$
            dd status=none if=/dev/zero of="\$out" bs=1M count=4 ; \$
            cat \$out.fs >>"\$out" ; \$
            rm -f \$out.fs ; \$
            parted -s "\$out" mklabel msdos ; \$
            parted -s "\$out" mkpart primary fat32 4 67 ; \$
            dd status=none if=$OSDIR/sunxi-spl.bin of="\$out" conv=notrunc bs=1024 seek=8 ; \$
            dd status=none if="\$in" of="\$out" conv=notrunc bs=1024 seek=40 ; \$
            test ! -e "\$initfs_dir" || mcopy -s -i \${out}@@4M \$initfs_dir/* ::

EOT
else
cat <<EOT >>build.ninja.common
rule uimg
  command = mkimage -A arm -O u-boot -T firmware -d \$in \$out -C none -a $AWBM_LOAD_ADDR

# SD-card image, H616: the layout is the H3 one (see above) - the SPL built
# by the spl_* rules at byte 8 KiB, the .uimg the SPL loads at byte 40 KiB,
# the FAT filesystem from 4 MiB. dd writes the .bin of the whole SPL image,
# head included, conv=notrunc keeps the rest of the card.
rule sdimg
  command = dd status=none if=/dev/zero of=\$out.fs bs=1M count=60 ; \$
            mkfs.vfat -F 32 \$out.fs ; \$
            dd status=none if=/dev/zero of="\$out" bs=1M count=4 ; \$
            cat \$out.fs >>"\$out" ; \$
            rm -f \$out.fs ; \$
            parted -s "\$out" mklabel msdos ; \$
            parted -s "\$out" mkpart primary fat32 4 67 ; \$
            dd status=none if=$OBJDIR/h616_spl.bin of="\$out" conv=notrunc bs=1024 seek=8 ; \$
            dd status=none if="\$in" of="\$out" conv=notrunc bs=1024 seek=40 ; \$
            test ! -e "\$initfs_dir" || mcopy -s -i \${out}@@4M \$initfs_dir/* ::

EOT
fi

cat <<EOT >>build.ninja.common
# THE UPLOAD RULE - DOCUMENTATION ONLY, no edge of the generated build.ninja
# uses it: it runs "sudo sunxi-fel" in the console pool (a prompt on stdin,
# 5 retries), so flashing a board is a deliberate host command, exactly like
# build.mk's separate "install" target:
#   sudo sunxi-fel -v -p spl $OSDIR/sunxi-spl.bin write $AWBM_LOAD_ADDR \\
#        $OBJDIR/<name>.bin exe $AWBM_LOAD_ADDR
rule upload
  command = for i in 1 2 3 4 5 ; do sudo sunxi-fel -v -p spl $OSDIR/sunxi-spl.bin write $AWBM_LOAD_ADDR \$
            \$in exe $AWBM_LOAD_ADDR && break ; sleep .5 ; done
  pool = console
EOT

# convert LWIP file list from make to shell format
tr '()\t' '{} ' <$LWIPDIR/Filelists.mk |grep -v '#'|grep -v '^$'|sed 's, ,\\ ,g' >lwip.files
. lwip.files
rm lwip.files

SOURCES="boot.S startup.c uart.c ports.c mmu.c mmu_h3.c system.c display.c display_de.c display_h3.c \
	interrupts.c interrupts_h3.c \
	audio_hdmi.c audio_i2s.c exceptions.c cache.S display_filter.c \
	dma.c rtc.c smp.c smp_h3.c spinlock.c ubsan.c tve.c \
	libc_common.c libc_io.c"

SOURCES="$SOURCES \
	network.c ${COREFILES} ${CORE4FILES} ${NETIFFILES} ${HTTPFILES} ${TFTPFILES} $LWIPDIR/api/err.c \
	usb.c fs.c \
	tinyusb/src/host/ohci/ohci1.c tinyusb/src/host/ohci/ohci2.c tinyusb/src/host/ohci/ohci3.c\
	tinyusb/src/host/usbh1.c tinyusb/src/host/usbh2.c tinyusb/src/host/usbh3.c \
	tinyusb/src/host/hub1.c tinyusb/src/host/hub2.c tinyusb/src/host/hub3.c \
	tinyusb/src/class/hid/hid_host1.c tinyusb/src/class/hid/hid_host2.c tinyusb/src/class/hid/hid_host3.c \
	tinyusb/src/common/tusb_fifo.c \
	tinyusb/src/tusb1.c tinyusb/src/tusb2.c tinyusb/src/tusb3.c \
	tinyusb/src/class/msc/msc_host1.c tinyusb/src/class/msc/msc_host2.c tinyusb/src/class/msc/msc_host3.c \
	tinyusb/lib/fatfs/diskio1.c tinyusb/lib/fatfs/diskio2.c tinyusb/lib/fatfs/diskio3.c \
	fatfs/ff.c fatfs/ffunicode.c"

test "$GDB" == 1 && SOURCES="$SOURCES gdb/tzvecs.S gdb/gdbstub.c gdb/string.c gdb/printk.c"

if test "$LIBH3_MMC" == 1; then
  SOURCES="$SOURCES lib-h3/lib-hal/src/h3/sdcard/diskio.c"
else
  SOURCES="$SOURCES fatfs/mmc_sunxi.c"
fi

# The H616 build contains the framework core, the fatfs glue and the USB
# host stack:
#  - the lwIP file lists are the ones the H3 build uses; lwIP runs with
#    NO_SYS=1, so its OS abstraction (sys_arch, tcpip, netconn, sockets) is
#    not compiled at all,
#  - usb.c + tinyusb are platform-aware: usb.h picks the module base
#    addresses (H616: 0x05200000, 0x05310000, 0x05311000 - not uniformly
#    spaced), tinyusb's ohci.c reaches the controller through
#    AWBM_OHCI_BASE_FOR(n), and the OHCI SPIs come from interrupts_h616.h,
#  - fatfs/mmc_sunxi.c is platform-aware (H616: SMHC0 at 0x04020000),
#  - the fatfs disk_* entry points come from fs.c on both platforms
#    (drives 0/1 -> mmc_disk_*, the USB drives -> usb_disk_*),
#  - libc_common.c + libc_io.c are the framework's newlib backend and have to
#    be in BOTH lists: libc_io.c provides __getreent() (one struct _reent per
#    core), the fatfs *_r file syscalls and the sbrk glue (current_brk,
#    max_brk, libc_set_heap), so dropping it leaves the H616 link with no libc
#    at all - the H3 link does not notice, libh3.a/libarm.a provide syscalls,
#  - gdb/tzvecs.S is an ARMv7 hyp-mode vector table (not available on
#    Cortex-A53 in AArch32).
if test "$PLATFORM" == h616; then
  SOURCES="boot.S startup.c uart.c ports.c mmu.c mmu_h616.c system.c display.c display_de.c display_h616.c \
      interrupts.c interrupts_h616.c \
      audio_hdmi.c audio_i2s.c exceptions.c cache.S display_filter.c \
      dma.c rtc.c smp.c smp_h616.c spinlock.c ubsan.c tve.c emac_h616.c fs.c usb.c \
      network.c ${COREFILES} ${CORE4FILES} ${NETIFFILES} ${HTTPFILES} \
      ${TFTPFILES} $LWIPDIR/api/err.c \
      tinyusb/src/host/ohci/ohci1.c tinyusb/src/host/ohci/ohci2.c \
      tinyusb/src/host/ohci/ohci3.c \
      tinyusb/src/host/usbh1.c tinyusb/src/host/usbh2.c tinyusb/src/host/usbh3.c \
      tinyusb/src/host/hub1.c tinyusb/src/host/hub2.c tinyusb/src/host/hub3.c \
      tinyusb/src/class/hid/hid_host1.c tinyusb/src/class/hid/hid_host2.c \
      tinyusb/src/class/hid/hid_host3.c \
      tinyusb/src/common/tusb_fifo.c \
      tinyusb/src/tusb1.c tinyusb/src/tusb2.c tinyusb/src/tusb3.c \
      tinyusb/src/class/msc/msc_host1.c tinyusb/src/class/msc/msc_host2.c \
      tinyusb/src/class/msc/msc_host3.c \
      tinyusb/lib/fatfs/diskio1.c tinyusb/lib/fatfs/diskio2.c \
      tinyusb/lib/fatfs/diskio3.c \
      fatfs/ff.c fatfs/ffunicode.c fatfs/mmc_sunxi.c \
      libc_common.c libc_io.c"
fi

# ---------------------------------------------------------------------------
# Applications: every examples/<name>/ directory that contains a "sources"
# file is built by ninja. The file lists the sources, one path per line,
# relative to that directory, '#' starts a comment (examples/demo has no such
# file and therefore stays Makefile-only).
#
# Layout of the generated edges (see the emission loop at the end of this
# script for the details):
#   objects    $OBJDIR/examples/<name>/<file>.o
#   artifacts  $OBJDIR/<name>.elf .bin  (both platforms)
#   artifacts  $OBJDIR/<name>.uimg .sdimg  (both platforms: the .uimg is the
#              SPL's second stage, the .sdimg is a bootable card image - the
#              H3 SPL is the prebuilt $OSDIR/sunxi-spl.bin, the H616 SPL is
#              built here as $OBJDIR/h616_spl.bin)
#   artifacts  $OBJDIR/h616_spl.elf .raw .bin  (H616 ONLY: the SD-card boot
#              stage, part of the default target "all")
#   phony      examples/<name>/<name>  the packaging chain, opt-in
#   phony      examples/<name>/<name>.upload  (a phony on the .bin; NO edge
#              uses the upload rule, flashing a board is a host command)
#   phony      "all" = libos.a (+ libh3.a/libarm.a on H3, + h616_spl.bin on
#              H616) + the .bin of every example  <- default
#   phony      "examples" = the packaging chain of every example, opt-in
#
# This loop only *collects* the names: ninja's default target has to be the
# first edge of build.ninja, so it must be known before the file is written;
# the edges themselves are appended later.
example_names=""
example_bins=""
example_phonies=""
for example_dir in "$OSDIR"/examples/*/; do
  test -f "${example_dir}sources" || continue
  example_name="$(basename "$example_dir")"
  # strip comments and CR, then require at least one source line
  example_srcs="$(sed -e 's/#.*//' -e 's/\r$//' "${example_dir}sources")"
  test -n "${example_srcs//[[:space:]]/}" || continue
  example_names="$example_names $example_name"
  example_bins="$example_bins $OBJDIR/$example_name.bin"
  example_phonies="$example_phonies examples/$example_name/$example_name"
done

# H3: libh3.a / libarm.a stay part of the default target "all". The H616
# build links neither -lh3 nor -larm and emits no rules for them.
test "$PLATFORM" != h616 && lib_phony_targets=" lib-h3/lib-h3/lib_h3/libh3.a lib-h3/lib-arm/lib_h3/libarm.a"

# H616: the SD-card boot stage is part of the default target as well - it is
# built from this repository (unlike the prebuilt H3 $OSDIR/sunxi-spl.bin that
# rule sdimg consumes), so "ninja" alone has to produce a flashable SPL.
test "$PLATFORM" == h616 && spl_phony_targets=" $OBJDIR/h616_spl.bin"

cat <<EOT >build.ninja
cflags = $COMPILER_CFLAGS

include build.ninja.common

rule link_lib
  command = bash -c "rm -f \$out; $AR rc \$out \$in"

# Directory whose contents the sdimg rule copies into the FAT partition.
# Defined at the top level of build.ninja because ninja aborts a command
# that references an undefined variable; an edge may override it.
initfs_dir = $OSDIR/initfs

# ninja's DEFAULT TARGET IS THE FIRST EDGE of the build file, so "all" is
# written first: the framework library plus the .bin of every example -
# objcopy and the cross toolchain only, plus (H616) the SD-card boot stage.
# The packaging chain (mkimage, parted, mkfs.vfat, mcopy) is reached only
# through the explicitly named target examples/<name>/<name>, and no edge uses
# the upload rule.
build all: phony libos.a$lib_phony_targets$spl_phony_targets$example_bins

# Pin the default target explicitly (ninja >= 1.11 keyword), so the default
# build is "all" independently of the order of the edges below.
default all

EOT

# The comments of the heredoc above are shared by both platforms; the H616
# configuration also builds the SD-card boot stage, so add a H616-only note
# to the generated file.
if test "$PLATFORM" == h616; then
cat >>build.ninja <<EOT
# H616: "all" additionally builds $OBJDIR/h616_spl.bin, the SD-card boot
# stage of h616_spl_head.S / h616_spl.c: the BROM loads it
# from byte 8 KiB of the card, it brings up the clocks and the DRAM, loads the
# .uimg from byte 40 KiB and enters the application at AArch32 EL1.
# "ninja examples/<name>/<name>" produces <name>.sdimg, a complete bootable
# card image; "ninja examples/<name>/<name>.upload" stays a U-Boot/FEL
# convenience for the .bin (see rule upload). The U-Boot + aarch64_shim.S
# path is unaffected:
#   fatload mmc 0 $AWBM_LOAD_ADDR <name>.bin
#   fatload mmc 0 0x4ff00000 aarch64_shim.bin
#   go 0x4ff00000

EOT
fi

# lib-h3 and lib-arm are H3 libraries built out-of-tree; the H616 build links
# neither of them (-lh3 / -larm are empty), so no build rules are emitted.
if test "$PLATFORM" != h616; then
cat <<EOT >>build.ninja
rule libh3
  command = $MAKE -C $LIBH3DIR/lib-h3 -f Makefile.H3 PREFIX=$CROSS_COMPILE PLATFORM=ORANGE_PI_ONE
rule libarm
  command = $MAKE -C $LIBH3DIR/lib-arm -f Makefile.H3 PREFIX=$CROSS_COMPILE PLATFORM=ORANGE_PI_ONE

build lib-h3/lib-h3/lib_h3/libh3.a: libh3
build lib-h3/lib-arm/lib_h3/libarm.a: libarm

EOT
fi

{
echo -n "build libos.a: link_lib "
for s in $SOURCES ; do
  echo -n "$OBJDIR/${s%.*}.o "
done
# H616: the AArch64 trampoline travels as data, and smp_h616.c pulls it out of
# libos.a through its _binary_smp_a64_trampoline_bin_* symbols.
test "$PLATFORM" == h616 && echo -n "$OBJDIR/smp_a64_trampoline_blob.o"
echo

for s in $SOURCES ; do
  echo "build $OBJDIR/${s%.*}.o: cc $s"
done

if test "$PLATFORM" == h616; then
  echo "build $OBJDIR/smp_a64_trampoline.o: a64_cc smp_a64_trampoline.S"
  echo "build $OBJDIR/smp_a64_trampoline.bin: a64_bin $OBJDIR/smp_a64_trampoline.o"
  echo "build $OBJDIR/smp_a64_trampoline_blob.o: a64_blob $OBJDIR/smp_a64_trampoline.bin"
fi
} >>build.ninja

# ---------------------------------------------------------------------------
# The H616 SD-card boot stage (see the spl_* rules in build.ninja.common):
#   $OBJDIR/spl/<src>.o   the objects of $SPL_SOURCES
#   $OBJDIR/h616_spl.elf  linked at AWBM_BOARD_SPL_LOAD_ADDR (SRAM A1)
#   $OBJDIR/h616_spl.raw  objcopy -O binary, the head not filled in yet
#   $OBJDIR/h616_spl.bin  mksunxihead.py: padded, head filled in - this is
#                         what rule sdimg writes at byte 8 KiB, and what
#                         "ninja" builds as part of "all"
# The .raw is kept as a debugging artifact: the .bin differs from it only in
# the head's branch, length, signature and check_sum.
# ---------------------------------------------------------------------------
if test -n "$SPL_SOURCES"; then
{
  spl_obj_list=""
  for s in $SPL_SOURCES ; do
    spl_obj_list="$spl_obj_list $OBJDIR/spl/${s%.*}.o"
    echo "build $OBJDIR/spl/${s%.*}.o: spl_cc $s"
  done
  echo "build $OBJDIR/h616_spl.elf: spl_link$spl_obj_list"
  echo "build $OBJDIR/h616_spl.raw: spl_bin $OBJDIR/h616_spl.elf"
  echo "build $OBJDIR/h616_spl.bin: spl_head $OBJDIR/h616_spl.raw"
} >>build.ninja
fi


# ---------------------------------------------------------------------------
# The example edges (layout: see the collection loop above). Per example with
# a sources file:
#
#   build $OBJDIR/examples/<name>/<file>.o: example_cc examples/<name>/<file>.c
#   build $OBJDIR/<name>.elf:  link <objects> | libos.a
#   build $OBJDIR/<name>.bin:  bin   $OBJDIR/<name>.elf   <- the only part of "all"
#   build $OBJDIR/<name>.uimg: uimg  $OBJDIR/<name>.bin    <- opt-in
#   build $OBJDIR/<name>.sdimg: sdimg $OBJDIR/<name>.uimg  <- opt-in
#     (the SPL is an order-only input of the H616 .sdimg edge)
#   build examples/<name>/<name>: phony $OBJDIR/<name>.sdimg
#   build examples/<name>/<name>.upload: phony $OBJDIR/<name>.bin
#
# The object path is derived ONCE (the "obj=" line) and used for the compile
# edge *and* for the link input, so the two can never disagree.
#
# libos.a is an ORDER-ONLY input of the link: the application links against
# it through "-L$OSDIR ... -los" of rule link, so the archive has to be
# current before the link runs, but it is not an input file of the command
# line and must therefore not be a plain input.
#
# The "upload" rule is used by no edge at all: examples/<name>/<name>.upload
# is a phony on the .bin, so the documented target name keeps working without
# ever running "sudo sunxi-fel" (flashing a board is a host command).
#
# THE DEFAULT TARGET "all" (the first edge of build.ninja) ends at the .bin of
# every example: objcopy and the cross toolchain only, plus (H616) the
# SD-card boot stage $OBJDIR/h616_spl.bin. .uimg/.sdimg (mkimage, parted,
# mkfs.vfat, mcopy, dd) are reachable only through
# "ninja examples/<name>/<name>" / "ninja examples".

if test -n "$example_names"; then
  echo >>build.ninja
  for example_name in $example_names; do
    example_srcs="$(sed -e 's/#.*//' -e 's/\r$//' "$OSDIR/examples/$example_name/sources")"
    example_objs=""
    example_edges=""
    for src in $example_srcs; do
      obj="$OBJDIR/examples/$example_name/${src%.*}.o"
      case "$src" in
        *.cpp|*.cxx|*.cc) example_rule=example_cxx ;;
        *)                example_rule=example_cc ;;
      esac
      example_edges="$example_edges
build $obj: $example_rule examples/$example_name/$src"
      example_objs="$example_objs $obj"
    done
    cat >>build.ninja <<EOT
$example_edges
build $OBJDIR/$example_name.elf: link$example_objs | libos.a
  libs = -L$OBJDIR
build $OBJDIR/$example_name.bin: bin $OBJDIR/$example_name.elf
EOT
if test "$PLATFORM" != h616; then
cat >>build.ninja <<EOT
build $OBJDIR/$example_name.uimg: uimg $OBJDIR/$example_name.bin
build $OBJDIR/$example_name.sdimg: sdimg $OBJDIR/$example_name.uimg
build examples/$example_name/$example_name: phony $OBJDIR/$example_name.sdimg
EOT
else
cat >>build.ninja <<EOT
# The H616 SD-card chain: the .uimg is the application image the SPL loads
# from byte 40 KiB (mkimage -A arm, -a $AWBM_LOAD_ADDR), and the .sdimg
# contains the SPL at byte 8 KiB plus that .uimg plus the FAT partition. The
# SPL is an ORDER-ONLY input: rule sdimg reads it, it is not a file of its
# command line. Flash the .sdimg with
#   dd if=$OBJDIR/<name>.sdimg of=/dev/sdX bs=1M
build $OBJDIR/$example_name.uimg: uimg $OBJDIR/$example_name.bin
build $OBJDIR/$example_name.sdimg: sdimg $OBJDIR/$example_name.uimg | $OBJDIR/h616_spl.bin
build examples/$example_name/$example_name: phony $OBJDIR/$example_name.sdimg
EOT
fi
cat >>build.ninja <<EOT
# NO EDGE USES THE "upload" RULE: this target is a phony on the .bin, and
# flashing a board is a host command (see rule upload's comment).
build examples/$example_name/$example_name.upload: phony $OBJDIR/$example_name.bin

EOT
  done
  echo "build examples: phony$example_phonies" >>build.ninja
fi


# ---------------------------------------------------------------------------
# One terse line naming the board of this configuration: the fact a user can
# act on (a BOARD= typo is visible here; the BOARD= syntax is documented at
# its use site above and in the README). The SD-card build and flash
# commands, the card layout and the U-Boot fatload commands used to be
# printed here as well; they are documentation, they live in the README, and
# configure.sh prints nothing else.
# ---------------------------------------------------------------------------
if test "$PLATFORM" == h616; then
  echo "configure.sh: PLATFORM=$PLATFORM board: $BOARD_SELECTED"
fi


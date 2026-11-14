#!/bin/bash

# configurable parameters
test -n "$STACK_PROT" && STACK_PROT_FLAGS="-fstack-protector-strong"
test -n "$UBSAN" && UBSAN_FLAGS="-fsanitize=object-size -fsanitize=null -fsanitize=bounds -fsanitize=alignment -fsanitize-address-use-after-scope"
test -n "$UBSAN_FULL" && UBSAN_FLAGS="-fsanitize=undefined -fno-sanitize=float-cast-overflow -fno-sanitize=pointer-overflow -fsanitize=vptr -fsanitize=bounds-strict"
test "$GDBSTUB" == "on" && GDB=1 || GDB=0
test "$LIBH3_MMC" == "off" && LIBH3_MMC=0 || LIBH3_MMC=1
test -n "$JAILHOUSE" && JAILHOUSE=1 || JAILHOUSE=0
test -n "$PLATFORM" && PLATFORM="$PLATFORM" || PLATFORM="h3"

test -z "$OSDIR" && OSDIR=`pwd`
test -z "$LIBH3DIR" && LIBH3DIR=$OSDIR/lib-h3
test -z "$LWIPDIR" && LWIPDIR=$OSDIR/lwip/src
test -z "$SYSROOT" && SYSROOT=~/x-tools/arm-unknown-eabihf/arm-unknown-eabihf
test -z "$CROSS_COMPILE" && CROSS_COMPILE=~/x-tools/arm-unknown-eabihf/bin/arm-unknown-eabihf-
test -z "$OBJDIR" && OBJDIR=$OSDIR/build

# The lib-h3 SD backend (lib-h3/lib-hal/src/h3/sdcard/diskio.c, added to
# SOURCES below when LIBH3_MMC is on) is H3-only: on the H616 the fatfs
# disk_* entry points are provided by fs.c plus fatfs/mmc_sunxi.c, so the
# lib-h3 file would add five duplicate symbols and an application link
# against libos.a would fail. The H616 build therefore always uses the
# built-in SMHC driver, and -DLIBH3_MMC stays off (it also guards the
# lib-h3 pin setup in fs.c).
test "$PLATFORM" == h616 && LIBH3_MMC=0
test "$LIBH3_MMC" == 1 && LIBH3_MMC_FLAGS="-DLIBH3_MMC -DSD_WRITE_SUPPORT"
test "$PLATFORM" == h3 && LIBH3_LDFLAGS="-lh3" || LIBH3_LDFLAGS=""

test "$GDB" == 1 && GDB_FLAGS="-DGDBSTUB"

# Platform-specific build parameters.
# lib-h3 (drivers: codec, SD, VE, ...) and lib-arm (H3 startup/cache asm) are
# H3-only; the H616 build reaches the hardware directly. The ARMv7 hyp-mode
# gdb stub is not available on H616. lwIP is: it is configured for the
# cooperative mainloop mode (NO_SYS=1 in lwip/src/include/lwip/lwipopts.h),
# so the OS abstraction (sys_arch, tcpip thread, netconn, sockets) is
# compiled out entirely and there is nothing to port - the FreeRTOS
# sys_arch that ships as lwip/src/include/arch/sys_arch.h is not used by
# either platform. network.c talks to the H3 EMAC driver from lib-h3 and to
# emac_h616.c on H616. usb.c + tinyusb are platform-aware (module bases,
# clocks, PHY, interrupt numbers) - see the H616 SOURCES block below.
if test "$PLATFORM" == h616; then
  AWBM_CPUFLAGS="-mcpu=cortex-a53 -mfpu=neon-vfpv4"
  AWBM_LOAD_ADDR="0x49000000"
  LIBH3_LDFLAGS=""
  LIBARM_LDFLAGS=""
  GDB=0
  GDB_FLAGS=""
else
  AWBM_CPUFLAGS="-mcpu=cortex-a7 -mfpu=neon"
  AWBM_LOAD_ADDR="0x40000000"
  LIBARM_LDFLAGS="-larm"
fi

test -z "$JAILHOUSE_SYSROOT" && JAILHOUSE_SYSROOT=../buildroot_jh/output/host/arm-buildroot-linux-gnueabihf/sysroot
test -z "$JAILHOUSE_CROSS_COMPILE" && JAILHOUSE_CROSS_COMPILE=../buildroot_jh/output/host/bin/arm-buildroot-linux-gnueabihf-
test -z "$JAILHOUSE_CC" && JAILHOUSE_CC=${JAILHOUSE_CROSS_COMPILE}gcc

test "$JAILHOUSE" == 1 && JAILHOUSE_FLAGS="-DJAILHOUSE -DJAILHOUSE_SDL_HEADER=\\\"$JAILHOUSE_SYSROOT/usr/include/SDL2/SDL_events.h\\\""
test "$JAILHOUSE" == 1 && LIBC_IO_FILES="libc_io_jh.c" || LIBC_IO_FILES="libc_io.c"
if test "$JAILHOUSE" == 1; then
  LINKER_LD="linker_jh.ld"
elif test "$PLATFORM" == h616; then
  LINKER_LD="linker_h616.ld"
else
  LINKER_LD="linker.ld"
fi

# Board-specific settings (pins, MDIO address, RGMII delays, VBUS, LEDs, ...).
# The framework's reference board is the OrangePi Zero2, whose values are the
# defaults in board.h. BOARD=<file> selects another board file for
# board.h's -DAWBM_BOARD_HEADER include; the single quotes keep the inner
# quotes intact for the compiler (so "#include AWBM_BOARD_HEADER" expands to
# a quoted file name).
test -n "$BOARD" && BOARD_FLAGS="-DAWBM_BOARD_HEADER='\"${BOARD}\"'"

OPT_FLAGS="$STACK_PROT_FLAGS $UBSAN_FLAGS $GDB_FLAGS $LIBH3_MMC_FLAGS $JAILHOUSE_FLAGS $BOARD_FLAGS -DAWBM_PLATFORM_${PLATFORM}"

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
# directories, and lib-h3 ships its own incompatible uart.h / rtc.h, so a
# quoted #include "uart.h" in an application would resolve to lib-h3's copy
# (the framework's own sources are unaffected, a quoted include is first
# searched in the directory of the source).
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
# IMAGE GENERATION ("rule uimg" + "rule sdimg" below) IS H3-ONLY AND IS NOT
# EMITTED FOR PLATFORM=h616, because that chain is the H3 SD-card BOOT flow,
# not generic packaging:
#   - rule sdimg writes $OSDIR/sunxi-spl.bin at byte 8 KiB. That file is the
#     H3 SPL: build.mk's "install" target feeds the same file to
#     "sunxi-fel -p spl ... write 0x40000000 <app>.bin exe 0x40000000", and
#     attic/mmc_contents.txt (hexdump of the H3 card) shows its AArch32
#     "eGON.BT0" head at 0x2000 with load address 0x6000 = H3 SRAM A1. The
#     H616 is a 4x Cortex-A53 / arm64 part whose BROM (H616 manual 3.4)
#     loads an arm64 BOOT0; an H3 SPL carrying H3 DRAM initialization cannot
#     boot an H616.
#   - the app .uimg is written at byte 40 KiB, the slot the sunxi SPL uses
#     for its second stage; on H3 that IS the boot mechanism (the SPL loads
#     the image there and jumps to the uImage load address 0x40000000).
#   - mkimage -A arm tags the image as 32-bit ARM while the H616 is an arm64
#     SoC, and $AWBM_LOAD_ADDR is 0x49000000.
#   - the H616 boot path of this repository is the opposite one: AArch64
#     U-Boot, "fatload mmc 0 0x49000000 <app>.bin; fatload mmc 0
#     0x4ff00000 aarch64_shim.bin; go 0x4ff00000" (see the aarch64_shim.S
#     header). The application needs the shim (D-cache writeback by set/way,
#     ICC_SRE_EL3, SCR_EL3, ERET to AArch32 EL1), no SPL consumes a uImage at
#     40 KiB and the shim is not part of the .sdimg at all.
#   => an .sdimg generated for PLATFORM=h616 is not bootable on a board and
#      building it drags mkimage/parted/mkfs.vfat/mcopy into a target that
#      cannot work, so the H616 build.ninja.common gets neither rule and no
#      edge can reference one (the edges are guarded identically in the
#      example emission loop at the end of this script).
# The H3 output of this script stays byte for byte unchanged.
# ---------------------------------------------------------------------------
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
  command = dd if=/dev/zero of=\$out.fs bs=1M count=60 ; \$
            mkfs.vfat -F 32 \$out.fs ; \$
            dd if=/dev/zero of="\$out" bs=1M count=4 ; \$
            cat \$out.fs >>"\$out" ; \$
            rm -f \$out.fs ; \$
            parted -s "\$out" mklabel msdos ; \$
            parted -s "\$out" mkpart primary fat32 4 67 ; \$
            dd if=$OSDIR/sunxi-spl.bin of="\$out" conv=notrunc bs=1024 seek=8 ; \$
            dd if="\$in" of="\$out" conv=notrunc bs=1024 seek=40 ; \$
            test ! -e "\$initfs_dir" || mcopy -s -i \${out}@@4M \$initfs_dir/* ::

EOT
fi

cat <<EOT >>build.ninja.common
# THE UPLOAD RULE - kept as DOCUMENTATION ONLY, no edge of the generated
# build.ninja uses it (see the emission loop at the end of configure.sh).
# It runs "sudo sunxi-fel" in the console pool: a prompt on stdin, so any
# unattended build that ever reaches it hangs (and the command retries 5
# times). "sudo" also makes it non-reproducible. Uploading to a board is
# therefore a deliberate host command, exactly like build.mk's separate
# "install" target (build.mk: all = \$(TARGET).bin, install = this loop):
#   sudo sunxi-fel -v -p spl $OSDIR/sunxi-spl.bin write $AWBM_LOAD_ADDR \\
#        $OBJDIR/<name>.bin exe $AWBM_LOAD_ADDR
# NOTE about the two escapes above: this is an UNQUOTED heredoc, so bash
# performs parameter expansion, command substitution and line continuation
# inside its body. The backslash in front of the "\$(" above keeps make's
# TARGET reference literal: unescaped, that reference is executed as a shell
# command, configure.sh reports "TARGET: command not found" (at the line of
# the "cat" that owns the heredoc, not at the reference) and writes
# "all = .bin" into build.ninja.common. The doubled backslash of the
# sunxi-fel example above keeps the line break in the comment - a single
# trailing backslash continues the heredoc line and merges the two comment
# lines. The three variables of the sunxi-fel example above are escaped in
# THIS note only, so that the note can name them: \$OSDIR, \$AWBM_LOAD_ADDR
# and \$OBJDIR. In the example they are deliberately unescaped, i.e. they
# expand to the values of this script, because the example documents the
# rule below with the paths this configuration really uses.
rule upload
  command = for i in 1 2 3 4 5 ; do sudo sunxi-fel -v -p spl $OSDIR/sunxi-spl.bin write $AWBM_LOAD_ADDR \$
            \$in exe $AWBM_LOAD_ADDR && break ; sleep .5 ; done
  pool = console
EOT

# convert LWIP file list from make to shell format
tr '()\t' '{} ' <$LWIPDIR/Filelists.mk |grep -v '#'|grep -v '^$'|sed 's, ,\\ ,g' >lwip.files
. lwip.files
rm lwip.files

SOURCES="boot.S startup.c uart.c ports.c mmu.c system.c display.c interrupts.c \
	audio_hdmi.c audio_i2s.c exceptions.c cache.S display_filter.c \
	dma.c rtc.c smp.c spinlock.c ubsan.c tve.c \
	libc_common.c ${LIBC_IO_FILES}"

test "$JAILHOUSE" == 1 || SOURCES="$SOURCES \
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
test "$GDB" == 1 && test "$JAILHOUSE" == 1 && SOURCES="$SOURCES gdb/gdbstub_jh.c"

if test "$JAILHOUSE" == 0; then
  if test "$LIBH3_MMC" == 1; then
    SOURCES="$SOURCES lib-h3/lib-hal/src/h3/sdcard/diskio.c"
  else
    SOURCES="$SOURCES fatfs/mmc_sunxi.c"
  fi
fi

# The H616 build contains the framework core, the fatfs glue and the USB
# host stack:
#  - network.c + the lwIP file lists are built on both platforms (the same
#    lists the H3 build uses: COREFILES, CORE4FILES, NETIFFILES, HTTPFILES,
#    TFTPFILES plus api/err.c). lwIP is configured for the cooperative
#    mainloop mode (NO_SYS=1), so the OS abstraction layer that the FreeRTOS
#    header lwip/src/include/arch/sys_arch.h describes is not compiled at
#    all and there is nothing to port; the only platform piece is the driver
#    below,
#  - usb.c + tinyusb are platform-aware now: usb.h picks the module base
#    addresses per platform (the H616 modules are at 0x05200000, 0x05310000
#    and 0x05311000, i.e. *not* uniformly spaced), tinyusb's ohci.c reaches
#    the controller through AWBM_OHCI_BASE_FOR(n), usb.c has an H616
#    clock/reset/PHY bring-up and the OHCI SPIs come from interrupts.h
#    (61/63/65). Like on the H3 only OHCI is built: the vendored tinyusb
#    has no EHCI host driver for this SoC, so high-speed devices do not
#    enumerate on either platform.
#  - fatfs/mmc_sunxi.c is platform-aware (H616: SMHC0 at 0x04020000, clock
#    gates SMHC_BGR_REG/SMHC0_CLK_REG, PI pinmux),
#  - the fatfs disk_* entry points come from fs.c on both platforms
#    (drives 0/1 -> mmc_disk_*, the USB drives -> usb_disk_*), so the
#    mmc-only glue fatfs/diskio_h616.c is not built any more - see the
#    note in that file,
#  - gdb/tzvecs.S is an ARMv7 hyp-mode vector table (not available on
#    Cortex-A53 in AArch32).
if test "$PLATFORM" == h616 && test "$JAILHOUSE" == 0; then
  SOURCES="boot.S startup.c uart.c ports.c mmu.c system.c display.c interrupts.c \
      audio_hdmi.c audio_i2s.c exceptions.c cache.S display_filter.c \
      dma.c rtc.c smp.c spinlock.c ubsan.c tve.c emac_h616.c fs.c usb.c \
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
      libc_common.c ${LIBC_IO_FILES}"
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
#   artifacts  $OBJDIR/<name>.uimg .sdimg  (H3 ONLY: the .uimg/.sdimg chain
#              is the H3 SD-card boot flow, see the "IMAGE GENERATION" guard
#              above; the H616 configuration emits neither rule nor edge)
#   phony      examples/<name>/<name>  (H3: the packaging chain, opt-in;
#              H616: a phony on the .bin - no image generation exists there)
#   phony      examples/<name>/<name>.upload  (a phony on the .bin; NO edge
#              uses the upload rule, flashing a board is a host command)
#   phony      "all" = libos.a + the .bin of every example  <- default
#   phony      "examples" = the packaging chain of every example (H3) / the
#              .bin of every example (H616), opt-in
#
# This loop only *collects* the names: the default target has to be the first
# edge of build.ninja, so it must be known before the file is written, and the
# edges themselves are appended later. No associative arrays - bash 3.2 (the
# macOS /bin/bash) has none.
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

# H3: libh3.a / libarm.a used to be the first edges of build.ninja, i.e. the
# default target; keeping them in "all" preserves that. The H616 build
# emits no rules for them (it links neither -lh3 nor -larm).
test "$PLATFORM" != h616 && lib_phony_targets=" lib-h3/lib-h3/lib_h3/libh3.a lib-h3/lib-arm/lib_h3/libarm.a"

cat <<EOT >build.ninja
cflags = $COMPILER_CFLAGS

include build.ninja.common

rule link_lib
  command = bash -c "rm -f \$out; $AR rc \$out \$in"

# Directory whose contents the sdimg rule copies into the FAT partition; the
# rule lives in build.ninja.common and ninja aborts a command that
# references an undefined variable, so it is defined at the top level here
# (an edge may override it with its own "initfs_dir = ...").
initfs_dir = $OSDIR/initfs

# ninja's DEFAULT TARGET IS THE FIRST EDGE of the build file, so "all" is
# written here, in front of the libos.a, libh3/libarm and jailhouse edges
# below. It builds the framework library plus the .bin of every example -
# objcopy and the cross toolchain only; the packaging chain (mkimage, parted,
# mkfs.vfat, mcopy) is reached only through the explicitly named target
# examples/<name>/<name>, and NO edge of this file uses the upload rule
# (sudo sunxi-fel, pool = console, a sudo prompt hangs an unattended build),
# see "THE UPLOAD RULE" in the emission loop at the end of this script.
build all: phony libos.a$lib_phony_targets$example_bins

# Pin the default targets explicitly (ninja >= 1.11 keyword) so that the
# default build is "all" and nothing else, independently of the order in which
# the edges below are written. The .sdimg / .uimg packaging chain and the
# examples/<name>/<name>.upload name are NOT default targets, and no edge of
# this file uses the upload rule (sudo sunxi-fel) at all.
default all

EOT

# The comments of the heredoc above are shared by both platforms and mention
# the packaging chain; for H616 that chain does not exist, so add a H616-only
# note to the generated file (the H3 build.ninja stays byte for byte
# unchanged).
if test "$PLATFORM" == h616; then
cat >>build.ninja <<EOT
# H616: the notes above about the packaging chain (.uimg/.sdimg via mkimage,
# parted, mkfs.vfat, mcopy, and the initfs_dir variable they use) do NOT
# apply to this configuration - image generation is H3-only and is not
# generated here (see "IMAGE GENERATION" in configure.sh and the comment at
# the example edges below). The target names examples/<name>/<name> and
# "examples" exist and are phonies on the .bin.
# Booting an H616 application is a host step (aarch64_shim.S header):
#   fatload mmc 0 0x49000000 <name>.bin
#   fatload mmc 0 0x4ff00000 aarch64_shim.bin
#   go 0x4ff00000

EOT
fi

# lib-h3 and lib-arm are H3 libraries built out-of-tree; the H616 build
# neither links them (-lh3 / -larm are empty) so don't add build rules.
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

JH_VIDEO_RECORDER_SOURCES="h264enc/audio_in.c h264enc/h264enc.c h264enc/h264avi.c h264enc/main.c h264enc/ve.c"

if test "$JAILHOUSE" == 1 ; then
	cat <<EOT >>build.ninja
rule jh_cc
  depfile = \$out.d
  command = $JAILHOUSE_CC -MD -MF \$out.d -DJAILHOUSE -DAWBM_PLATFORM_${PLATFORM} -Wall -W -c \$in -o \$out
rule jh_link
  command = $JAILHOUSE_CC -o \$out \$in \$jh_ldflags

build libc_server.o: jh_cc libc_server.c
build libc_server: jh_link libc_server.o
build sdl_server.o: jh_cc sdl_server.c
build sdl_server: jh_link sdl_server.o
  jh_ldflags = -lSDL2
build jailgdb.o: jh_cc jailgdb.c
build jailgdb: jh_link jailgdb.o
build init_comms.o: jh_cc init_comms.c
build init_comms: jh_link init_comms.o
EOT

	for s in $JH_VIDEO_RECORDER_SOURCES ; do
		echo "build ${s/.c/.o}: jh_cc $s" >>build.ninja
	done

	cat <<EOT >>build.ninja
build video_recorder: jh_link ${JH_VIDEO_RECORDER_SOURCES//.c/.o}
  jh_ldflags = -lasound

EOT
fi

{
echo -n "build libos.a: link_lib "
for s in $SOURCES ; do
  echo -n "$OBJDIR/${s%.*}.o "
done
echo

for s in $SOURCES ; do
  echo "build $OBJDIR/${s%.*}.o: cc $s"
done
} >>build.ninja


# ---------------------------------------------------------------------------
# The example edges (layout: see the collection loop above). Per example with
# a sources file:
#
#   build $OBJDIR/examples/<name>/<file>.o: example_cc examples/<name>/<file>.c
#   build $OBJDIR/<name>.elf:  link <objects> | libos.a
#   build $OBJDIR/<name>.bin:  bin   $OBJDIR/<name>.elf   <- the only part of "all"
#   (the three image edges below are H3 ONLY - the H616 configuration emits
#    no .uimg/.sdimg rule and no such edge, see the "IMAGE GENERATION" guard)
#   build $OBJDIR/<name>.uimg: uimg  $OBJDIR/<name>.bin    <- opt-in
#   build $OBJDIR/<name>.sdimg: sdimg $OBJDIR/<name>.uimg  <- opt-in
#   build examples/<name>/<name>: phony $OBJDIR/<name>.sdimg
#     (H616: the same phony name on the .bin - there is no .sdimg there)
#   build examples/<name>/<name>.upload: phony $OBJDIR/<name>.bin
#     (a phony on purpose - see "THE UPLOAD RULE" below)
#
# The object path is derived ONCE (the "obj=" line) and used for the compile
# edge *and* for the link input, so the two can never disagree: an earlier
# version derived it twice (with an "examples/" component for the link and
# without it for the compile) and ninja stopped with
#   ninja: error: '.../build/<name>/<file>.o', needed by
#   '.../build/<name>.elf', missing and no known rule to make it
#
# libos.a is an ORDER-ONLY input of the link: the application links against
# it through "-L$OSDIR ... -los" of rule link, so the archive has to be
# current before the link runs, but it is not an input file of the command
# line and must therefore not be a plain input.
#
# THE UPLOAD RULE: NOT A SINGLE EDGE of the generated build.ninja uses it, so
# no ninja invocation, no target list and no dependency graph can ever execute
# "sudo sunxi-fel" (rule upload, pool = console -> a prompt on stdin, and the
# command retries 5 times; that is what hung the earlier attempts of this
# task, see AGENT_PROGRESS.txt 15/15). The per-example target
# examples/<name>/<name>.upload exists so that the documented target name
# keeps working, but it is a PHONY on the .bin only, i.e. asking for it by
# name can at most rebuild the .bin. Flashing a board stays a deliberate host
# command (the exact line is in the comment of rule upload above), mirroring
# build.mk, where "all" is the .bin and the sunxi-fel loop is the separate
# "install" target.
#
# THE DEFAULT TARGET "all" (the first edge of build.ninja) ends at the .bin of
# every example: objcopy and the cross toolchain only. .uimg/.sdimg (mkimage,
# parted, mkfs.vfat, mcopy, dd) are reachable only through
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
# NO IMAGE GENERATION FOR PLATFORM=h616: the .uimg/.sdimg chain is the H3
# SD-card boot flow (the H3 sunxi-spl.bin at byte 8 KiB, the app .uimg as the
# SPL's second stage at byte 40 KiB, mkimage -A arm = 32-bit ARM) and it
# cannot boot an H616 (arm64 BROM; the framework is entered from AArch64
# U-Boot through aarch64_shim.S). The matching "rule uimg"/"rule sdimg" are
# not emitted for H616 at all, see the guard in build.ninja.common.
# The documented target name examples/<name>/<name> is kept working: it is a
# phony on the .bin, so "ninja examples" / "ninja examples/<name>/<name>"
# cannot fail and can at most rerun objcopy. Booting an H616 board is a host
# step (aarch64_shim.S header):
#   fatload mmc 0 0x49000000 <name>.bin
#   fatload mmc 0 0x4ff00000 aarch64_shim.bin
#   go 0x4ff00000
build examples/$example_name/$example_name: phony $OBJDIR/$example_name.bin
EOT
fi
cat >>build.ninja <<EOT
# NO EDGE IN THIS FILE USES THE "upload" RULE (sudo sunxi-fel, pool =
# console, hangs on a sudo prompt). This target keeps the documented name
# working without ever running it: it is a phony on the .bin, i.e. at most
# objcopy reruns. Flashing is a host command, see rule upload's comment.
build examples/$example_name/$example_name.upload: phony $OBJDIR/$example_name.bin

EOT
  done
  echo "build examples: phony$example_phonies" >>build.ninja
fi


# ---------------------------------------------------------------------------
# H616: state clearly that this configuration produces no boot image, so that
# nobody mistakes "ninja examples" for a packaging step (the .uimg/.sdimg
# chain is the H3 SD-card boot flow - see the "IMAGE GENERATION" guard
# above). Printed for PLATFORM=h616 only, the H3 configuration output and the
# H3 build.ninja / build.ninja.common stay byte for byte unchanged.
# ---------------------------------------------------------------------------
if test "$PLATFORM" == h616; then
  echo "configure.sh: PLATFORM=$PLATFORM - no .uimg/.sdimg targets generated (image generation is H3-only: the H3 sunxi-spl.bin at byte 8 KiB, the application .uimg as the SPL's second stage at byte 40 KiB, mkimage -A arm = 32-bit ARM; the H616 is arm64 and is entered from AArch64 U-Boot). Boot an H616 with (aarch64_shim.S header): fatload mmc 0 $AWBM_LOAD_ADDR <name>.bin; fatload mmc 0 0x4ff00000 aarch64_shim.bin; go 0x4ff00000."
fi


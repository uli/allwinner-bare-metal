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
# IMAGE GENERATION ("rule uimg" + "rule sdimg") IS H3-ONLY AND IS NOT EMITTED
# FOR PLATFORM=h616: that chain is the H3 SD-card BOOT flow, not generic
# packaging. rule sdimg writes $OSDIR/sunxi-spl.bin (the H3 SPL, "eGON.BT0"
# head at 0x2000) at byte 8 KiB and the app .uimg - the SPL's second stage -
# at byte 40 KiB, and mkimage -A arm tags the image as 32-bit ARM. The H616
# is an arm64 part entered from AArch64 U-Boot through aarch64_shim.S, which
# is not part of an .sdimg, so an H616 .sdimg is not bootable; for H616
# neither rule is emitted and no edge references one.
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
#  - the lwIP file lists are the ones the H3 build uses; lwIP runs with
#    NO_SYS=1, so its OS abstraction (sys_arch, tcpip, netconn, sockets) is
#    not compiled at all,
#  - usb.c + tinyusb are platform-aware: usb.h picks the module base
#    addresses (H616: 0x05200000, 0x05310000, 0x05311000 - not uniformly
#    spaced), tinyusb's ohci.c reaches the controller through
#    AWBM_OHCI_BASE_FOR(n), and the OHCI SPIs come from interrupts.h,
#  - fatfs/mmc_sunxi.c is platform-aware (H616: SMHC0 at 0x04020000),
#  - the fatfs disk_* entry points come from fs.c on both platforms
#    (drives 0/1 -> mmc_disk_*, the USB drives -> usb_disk_*),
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
# objcopy and the cross toolchain only. The packaging chain (mkimage, parted,
# mkfs.vfat, mcopy) is reached only through the explicitly named target
# examples/<name>/<name>, and no edge uses the upload rule.
build all: phony libos.a$lib_phony_targets$example_bins

# Pin the default target explicitly (ninja >= 1.11 keyword), so the default
# build is "all" independently of the order of the edges below.
default all

EOT

# The comments of the heredoc above are shared by both platforms and mention
# the packaging chain; for H616 that chain does not exist, so add a H616-only
# note to the generated file.
if test "$PLATFORM" == h616; then
cat >>build.ninja <<EOT
# H616: no .uimg/.sdimg targets in this configuration (image generation is
# H3-only); the target names examples/<name>/<name> and "examples" are
# phonies on the .bin. Booting an H616 application is a host step
# (aarch64_shim.S header):
#   fatload mmc 0 0x49000000 <name>.bin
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
#   (the three image edges below are H3 ONLY)
#   build $OBJDIR/<name>.uimg: uimg  $OBJDIR/<name>.bin    <- opt-in
#   build $OBJDIR/<name>.sdimg: sdimg $OBJDIR/<name>.uimg  <- opt-in
#   build examples/<name>/<name>: phony $OBJDIR/<name>.sdimg
#     (H616: the same phony name on the .bin - there is no .sdimg there)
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
# SD-card boot flow (H3 sunxi-spl.bin + the SPL's second stage) and cannot
# boot an H616. examples/<name>/<name> is a phony on the .bin. Booting an
# H616 board is a host step (aarch64_shim.S header):
#   fatload mmc 0 0x49000000 <name>.bin
#   fatload mmc 0 0x4ff00000 aarch64_shim.bin
#   go 0x4ff00000
build examples/$example_name/$example_name: phony $OBJDIR/$example_name.bin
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
# H616: say clearly that this configuration produces no boot image.
# ---------------------------------------------------------------------------
if test "$PLATFORM" == h616; then
  echo "configure.sh: PLATFORM=$PLATFORM - no .uimg/.sdimg targets generated (image generation is H3-only). Boot an H616 with (aarch64_shim.S header): fatload mmc 0 $AWBM_LOAD_ADDR <name>.bin; fatload mmc 0 0x4ff00000 aarch64_shim.bin; go 0x4ff00000."
fi


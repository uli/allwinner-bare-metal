#!/bin/bash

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

test "$PLATFORM" == h616 && LIBH3_MMC=0
test "$LIBH3_MMC" == 1 && LIBH3_MMC_FLAGS="-DLIBH3_MMC -DSD_WRITE_SUPPORT"
test "$PLATFORM" == h3 && LIBH3_LDFLAGS="-lh3" || LIBH3_LDFLAGS=""

test "$GDB" == 1 && GDB_FLAGS="-DGDBSTUB"

if test "$PLATFORM" == h616; then
  AWBM_CPUFLAGS="-mcpu=cortex-a53 -mfpu=neon-vfpv4"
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

# Optional board header, passed to every compile as AWBM_BOARD_HEADER; board.h
# includes it in place of the platform's built-in board.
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
# -I $OSDIR is PREPENDED: aw_cflags appends it after the lib-h3 include
# directories, whose incompatible uart.h would shadow the framework's header.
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

# The H616 SPL (PLATFORM=h616 only): the BROM (AArch32 at EL3) loads it from
# byte 8 KiB of the SD card into SRAM A1 and enters it when the head says
# "eGON.BT0"; it brings up clocks/DRAM, loads the application image from byte
# 40 KiB and enters it at AArch32 EL3 (boot.S does the EL3 -> Non-secure EL1
# hand-off). It links no library; its objects go to $OBJDIR/spl/ because
# ports.c and fatfs/mmc_sunxi.c are also framework sources.
# -fno-stack-protector / -fno-sanitize=undefined neutralize STACK_PROT=1 /
# UBSAN=1, whose guards and handlers live in libraries the SPL does not link.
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

rule spl_head
  command = python3 $OSDIR/mksunxihead.py \$in \$out

EOT
fi

# The H616 secondary-core trampoline: smp_h616.c releases the core in AArch64
# at the smp_a64_trampoline.S blob, whose ERET enters boot.S's
# _smp_trampoline_a32 at Non-secure AArch32 EL1. The blob travels as data:
# a64_bin rejects relocatable objects (objcopy -O binary does not apply
# relocations, so such a blob would silently run with their fields 0), and
# a64_blob runs in $OBJDIR with plain names so objcopy derives the
# _binary_..._start/_end symbols from the basename.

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

# .sdimg layout: the SPL at byte 8 KiB (where the Allwinner BROM looks), the
# .uimg the SPL loads at byte 40 KiB, a FAT32 partition from 4 MiB.

if test "$PLATFORM" != h616; then
cat <<EOT >>build.ninja.common
rule uimg
  command = mkimage -A arm -O u-boot -T firmware -d \$in \$out -C none -a $AWBM_LOAD_ADDR

# "test ! -e ... || mcopy" instead of "test -e ... && mcopy": the && form
# exits 1 when \$initfs_dir does not exist and fails the whole edge.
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
# DOCUMENTATION ONLY - no edge uses this rule: it runs "sudo sunxi-fel", so
# flashing a board is a deliberate host command.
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
	audio_hdmi.c audio_hdmi_h3.c audio_i2s.c audio_i2s_h3.c exceptions.c cache.S display_filter.c \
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

# libc_common.c and libc_io.c are the framework's newlib backend and must be
# in BOTH source lists: libc_io.c provides the per-core __getreent(), the
# *_r file syscalls and the sbrk glue (current_brk, max_brk, libc_set_heap).
if test "$PLATFORM" == h616; then
  SOURCES="boot.S startup.c uart.c ports.c mmu.c mmu_h616.c system.c display.c display_de.c display_h616.c \
      interrupts.c interrupts_h616.c \
      audio_hdmi.c audio_hdmi_h616.c audio_i2s.c audio_i2s_h616.c exceptions.c cache.S display_filter.c \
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

example_names=""
example_bins=""
example_phonies=""
for example_dir in "$OSDIR"/examples/*/; do
  test -f "${example_dir}sources" || continue
  example_name="$(basename "$example_dir")"
  example_srcs="$(sed -e 's/#.*//' -e 's/\r$//' "${example_dir}sources")"
  test -n "${example_srcs//[[:space:]]/}" || continue
  example_names="$example_names $example_name"
  example_bins="$example_bins $OBJDIR/$example_name.bin"
  example_phonies="$example_phonies examples/$example_name/$example_name"
done

test "$PLATFORM" != h616 && lib_phony_targets=" lib-h3/lib-h3/lib_h3/libh3.a lib-h3/lib-arm/lib_h3/libarm.a"

test "$PLATFORM" == h616 && spl_phony_targets=" $OBJDIR/h616_spl.bin"

cat <<EOT >build.ninja
cflags = $COMPILER_CFLAGS

include build.ninja.common

rule link_lib
  command = bash -c "rm -f \$out; $AR rc \$out \$in"

# Directory whose contents the sdimg rule copies into the FAT partition.
initfs_dir = $OSDIR/initfs

# ninja's default target is the first edge: "all" = libos.a + every example
# .bin (plus the H616 SPL); the packaging chain is opt-in.
build all: phony libos.a$lib_phony_targets$spl_phony_targets$example_bins

# Pin the default target, so it is "all" regardless of the edge order below.
default all

EOT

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


# libos.a is an order-only input of the link edge: rule link references it via
# -los, not its path, but the archive has to be current before the link runs.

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
# The SPL is an order-only input: rule sdimg uses \$in as the .uimg's path
# and hardcodes the SPL's, so it must not become a normal input.
build $OBJDIR/$example_name.uimg: uimg $OBJDIR/$example_name.bin
build $OBJDIR/$example_name.sdimg: sdimg $OBJDIR/$example_name.uimg | $OBJDIR/h616_spl.bin
build examples/$example_name/$example_name: phony $OBJDIR/$example_name.sdimg
EOT
fi
cat >>build.ninja <<EOT
build examples/$example_name/$example_name.upload: phony $OBJDIR/$example_name.bin

EOT
  done
  echo "build examples: phony$example_phonies" >>build.ninja
fi


if test "$PLATFORM" == h616; then
  echo "configure.sh: PLATFORM=$PLATFORM board: $BOARD_SELECTED"
fi


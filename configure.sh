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
rule link
  command = $CC \$aw_cflags \$cflags \$aw_ldflags -o \$out \$in -Wl,--wrap,__stack_chk_fail -Wl,-wrap,__malloc_lock -Wl,-wrap,__malloc_unlock -Wl,-wrap,system -lc \$
            -L$OSDIR -L$LIBH3DIR/lib-h3/lib_h3 -L$LIBH3DIR/lib-arm/lib_h3 \$libs -los $LIBH3_LDFLAGS $LIBARM_LDFLAGS -lc -lm $COMPILER_LDFLAGS

rule bin
  command = $OBJCOPY -O binary --remove-section .uncached \$in \$out
rule uimg
  command = mkimage -A arm -O u-boot -T firmware -d \$in \$out -C none -a $AWBM_LOAD_ADDR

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
            test -e "\$initfs_dir" && mcopy -s -i \${out}@@4M \$initfs_dir/* ::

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

cat <<EOT >build.ninja
cflags = $COMPILER_CFLAGS

include build.ninja.common

rule link_lib
  command = bash -c "rm -f \$out; $AR rc \$out \$in"

EOT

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


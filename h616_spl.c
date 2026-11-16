// The H616 first stage loader (SPL): what the vendor BROM loads from the
// SD-card slot and executes.
//
// Boot chain, off the card, with no U-Boot and no AArch64 anywhere:
//
//   BROM (AArch32 EL3)  reads 32 KiB from SD-card sector
//                       AWBM_BOARD_SPL_SD_SECTOR into SRAM A1 at
//                       AWBM_BOARD_SPL_LOAD_ADDR and jumps to its first
//                       instruction, which is the branch of the "eGON.BT0"
//                       head over into h616_spl_head.S.
//   h616_spl_head.S     stack, console UART, bl spl_main
//   spl_main()          clocks -> DRAM -> SD card -> load the application ->
//                       spl_enter_el1_svc(), i.e. ERET to EL1 (AArch32, SVC
//                       mode, MMU and caches off), which is exactly the state
//                       the application's boot.S _reset expects. The
//                       aarch64_shim.S hand-off of the U-Boot path does the
//                       same from AArch64.
//
// The BROM performs no DRAM bring-up, so DRAM init is this file's job
// (h616_dram.c). Constraints of the whole stage: see h616_spl.h.

#ifdef AWBM_PLATFORM_h616

#include "h616_spl.h"

#include "board.h"
#include "h616_spl_ccu.h"  // ccu.h, in the SPL's plain-address spelling
#include "h616_dram.h"
#include "ports.h" // gpio_init(): the AHB1/PIO clock gates
#include "system.h" // udelay()
#include "util.h"

// Only for the BYTE / DWORD / DSTATUS types of the SD driver's prototypes.
#include "fatfs/ff.h"
#include "fatfs/diskio.h"

#include <stdint.h>

// fatfs/mmc_sunxi.c, linked into the SPL: the SMHC0 controller driver. The
// SPL calls it directly, no fatfs file system (the application image lives in
// the raw sector rule sdimg writes it to).
DSTATUS mmc_disk_initialize(BYTE pdrv);
DSTATUS mmc_disk_read(BYTE pdrv, BYTE* buff, DWORD sector, UINT count);
// The SMHC driver's report of WHY its last command failed: the stage of the
// first controller wait that ran out, with the SMHC_RINTSTS error bits that
// were set at that moment (0 = no wait ran out, i.e. the sequence completed
// and the card simply did not answer, which is what "no card?" means). The
// three SD fatals below print it as their reason: the last printed line and
// that number are the only report a board gives.
uint32_t sdmmc_wait_failure(void);
// One register of the SMHC0 controller, for the report below: the reason word
// names the driver's wait that ran out, these say what the controller and the
// card lines were doing while it ran. The read lives in fatfs/mmc_sunxi.c,
// where the driver's register macros live; the indices are its SD_REG_* list.
uint32_t sdmmc_reg(uint32_t which);
#define SD_REG_CTRL 0
#define SD_REG_CLKDIV 1
#define SD_REG_CTYPE 2
#define SD_REG_STATUS 3
#define SD_REG_RINTSTS 4
#define SD_REG_CMD 5
#define SD_REG_HWRST 6

#define setbits_le32(addr, mask) wr32(addr, rd32(addr) | (uint32_t)(mask))
#define clrbits_le32(addr, mask) wr32(addr, rd32(addr) & ~(uint32_t)(mask))
#define clrsetbits_le32(addr, clear, set)                                      \
  wr32(addr, (rd32(addr) & ~(uint32_t)(clear)) | (uint32_t)(set))

// "What was the SMHC0 controller doing when the SD sequence stopped?" The
// reason word of sdmmc_wait_failure() names the driver's wait that ran out;
// this line is the hardware's side of the same event - the registers of the
// controller, in the order of fatfs/mmc_sunxi.c's SD_REG_* list:
//   ctrl   bits 2..0 = DMA / FIFO / controller reset, all self-clearing: a
//          bit still set = the controller never left reset (and with bit0 set
//          the card clock is gone, SMHC_CLKDIV being part of that reset)
//   clkdiv bit16 CCLK_ENB, bits4:0 divider, bit31 MASK_DATA0: 0x00010000 =
//          card clock on and divided by 1, 0x00010002 = divided by 4, 0 = the
//          card clock is OFF, bit31 set = DAT0 still masked by a clock update
//   ctype  0 = 1-bit bus (what this driver runs), 2 = 4-bit
//   status bit9 CARD_DATA_BUSY = the INVERTED level of the DAT0 pad, bit10
//          FSM_BUSY, bits25:17 FIFO level; its reset value is 0x00000006
//   rint   the controller's own report: bit0 CRC error, bit1 data CRC, bit2
//          CC command done, bit3 DTC data done, bit8 response timeout, bit9
//          data timeout, bit12 command busy, bit13 data stop, bit15 data end
//   cmd    the command word the controller last loaded (bit31 CMD_LOAD set =
//          it never ran, bit21 = it was a "change clock" command)
//   hwrst  0 = the controller and the card are held in hardware reset
static void spl_report_sdmmc(void) {
  spl_puts("[ SPL ] SMHC0 ctrl clkdiv ctype status rint cmd hwrst: ");
  spl_puthex(sdmmc_reg(SD_REG_CTRL));
  spl_puts(" ");
  spl_puthex(sdmmc_reg(SD_REG_CLKDIV));
  spl_puts(" ");
  spl_puthex(sdmmc_reg(SD_REG_CTYPE));
  spl_puts(" ");
  spl_puthex(sdmmc_reg(SD_REG_STATUS));
  spl_puts(" ");
  spl_puthex(sdmmc_reg(SD_REG_RINTSTS));
  spl_puts(" ");
  spl_puthex(sdmmc_reg(SD_REG_CMD));
  spl_puts(" ");
  spl_puthex(sdmmc_reg(SD_REG_HWRST));
  spl_puts("\r\n");
}

// ---------------------------------------------------------------------------
// Legacy U-Boot image header ("uImage", the format rule uimg produces).
// u-boot/include/image.h image_header_t; every field big-endian, 64 bytes,
// the payload starts at offset 64 of the file.
// ---------------------------------------------------------------------------

#define UIMAGE_MAGIC 0x27051956u
#define UIMAGE_COMP_NONE 0 // mkimage -C none, what rule uimg passes
#define UIMAGE_HDR_SIZE 64
#define UIMAGE_SECTOR_SIZE 512

struct uimage_header {
  uint32_t magic;
  uint32_t header_crc;
  uint32_t timestamp;
  uint32_t size; // payload length in bytes
  uint32_t load; // load address
  uint32_t entry; // entry address
  uint32_t data_crc;
  uint8_t os;
  uint8_t arch;
  uint8_t type;
  uint8_t comp;
  uint8_t name[32];
};

// Big-endian 32-bit load: the header is byte order explicit, the core runs
// little-endian.
static uint32_t be32(const uint8_t* p) {
  return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
         ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static uint32_t header_u32(const struct uimage_header* h, uint32_t off) {
  return be32((const uint8_t*)h + off);
}

// ---------------------------------------------------------------------------
// Clock bring-up (the sequence of u-boot's clock_init_safe() for
// CONFIG_MACH_SUN50I_H616, arch/arm/mach-sunxi/clock_sun50i_h6.c). The BROM
// leaves the clock tree in its reset state, i.e. everything runs off the
// 24 MHz oscillator, which is far too slow for the DRAM training loops and
// the SD polling loops.
//
// Frequencies: CPU PLL to AWBM_BOARD_SPL_CPU_FREQ_MHZ (408 MHz, u-boot
// clock_init_safe()), PLL_PERIPH0 (u-boot's "PLL6") to the register value of
// the SoC (600 MHz), then the bus clocks. The SPL raises the CPU clock a
// second time, to AWBM_BOARD_APP_CPU_FREQ_MHZ, right before it enters the
// application - the same split u-boot uses, clock_init_safe() at 408 MHz
// early in the SPL and clock_set_pll1(get_board_sys_clk()) only at the end of
// its board init. Booting at the lower frequency is the safer choice for a
// first stage, and the application may move the clock further at run time
// with sys_set_cpu_multiplier() (system.c, which runs this same sequence of
// manual 3.3.3.1).
// APB2 (the console UART) deliberately stays on the 24 MHz oscillator, so the
// SPL's divisor and the framework's are the same value.
// ---------------------------------------------------------------------------

// PRCM (the "display CCU" block at 0x07010000, manual 3.4; u-boot
// arch/arm/include/asm/arch-sunxi/prcm_sun50i.h).
// Plain *addresses*: the accesses below go through rd32()/wr32()/
// setbits_le32(), which already dereference. Spelling these out with util.h's
// MEM() would dereference the register value and use *that* as an address -
// a data abort on the first setbits_le32(). Same convention as h616_dram.c's
// PRCM_* macros.
#define PRCM_SYS_PWROFF_GATING_REG (H616_PRCM_BASE + 0x250)
#define PRCM_RES_CAL_CTRL_REG      (H616_PRCM_BASE + 0x310)

// PLL_CPUX constraints: factor N is taken from the 24 MHz oscillator
// (manual 3.3.5.1), and below 288 MHz the PLL needs factor P, which u-boot's
// clock_set_pll1() also refuses to program ("Do not support clocks < 288MHz as
// they need factor P", arch/arm/mach-sunxi/clock_sun50i_h6.c). set_cpu_pll()
// implements the N-only path, so the two board.h frequencies are checked at
// compile time - a board file cannot select an unsupported clock silently.
#if AWBM_BOARD_SPL_CPU_FREQ_MHZ < 288 || AWBM_BOARD_SPL_CPU_FREQ_MHZ % 24 != 0
#error \
    "AWBM_BOARD_SPL_CPU_FREQ_MHZ must be a multiple of 24 MHz and >= 288 MHz"
#endif
#if AWBM_BOARD_APP_CPU_FREQ_MHZ != 0 &&                                     \
    (AWBM_BOARD_APP_CPU_FREQ_MHZ < 288 || AWBM_BOARD_APP_CPU_FREQ_MHZ % 24 != 0)
#error \
    "AWBM_BOARD_APP_CPU_FREQ_MHZ must be 0 or a multiple of 24 MHz >= 288 MHz"
#endif
// 1 = the application frequency differs from the SPL's, so PLL_CPUX has to be
// re-programmed before the hand-off to the application.
#if AWBM_BOARD_APP_CPU_FREQ_MHZ != 0 &&                                     \
    AWBM_BOARD_APP_CPU_FREQ_MHZ != AWBM_BOARD_SPL_CPU_FREQ_MHZ
#define AWBM_SPL_RAISES_APP_CPU_FREQ 1
#else
#define AWBM_SPL_RAISES_APP_CPU_FREQ 0
#endif

static void set_cpu_pll(uint32_t megahertz) {
  const uint32_t n = megahertz / 24; // 24 MHz oscillator, factor N (min 12)
  uint32_t val;

  // Manual 3.3.5.1 (PLL_CPUX_CTRL_REG): 31 EN, 28 LOCK, 15:8 N = value+1,
  // 17:16 the output divider P (left at /1), "M is only used for backdoor
  // testing" (so M stays 0).
  // Switch the CPU clock to the oscillator first, so the core never runs on
  // an unlocked PLL (u-boot clock_h6_set_cpu_pll()).
  clrsetbits_le32(CCU_H616_CPU_AXI_CFG_REG, CCU_H616_CPU_AXI_MUX_MASK,
                  CCU_H616_CPU_AXI_MUX_OSC24M);

  val = rd32(CCU_H616_PLL_CPUX_CTRL_REG);
  val &= ~(CCU_H616_PLL_ENABLE | CCU_H616_PLL_LOCK_ENABLE |
           CCU_H616_PLL_OUTPUT_ENABLE | CCU_H616_PLL_FACTOR_N_MASK);
  val |= CCU_H616_PLL_FACTOR_N(n);
  wr32(CCU_H616_PLL_CPUX_CTRL_REG, val);

  // The sequence of u-boot clock_set_pll(): program, enable, start locking,
  // wait for LOCK, then un-gate the output.
  val |= CCU_H616_PLL_ENABLE;
  wr32(CCU_H616_PLL_CPUX_CTRL_REG, val);
  val |= CCU_H616_PLL_LOCK_ENABLE;
  wr32(CCU_H616_PLL_CPUX_CTRL_REG, val);
  for (uint32_t i = 0; i < 40000000u; i++)
    if (rd32(CCU_H616_PLL_CPUX_CTRL_REG) & CCU_H616_PLL_LOCK) {
      wr32(CCU_H616_PLL_CPUX_CTRL_REG, val | CCU_H616_PLL_OUTPUT_ENABLE);
      udelay(20);
      // Now the core may run on the PLL again.
      clrsetbits_le32(CCU_H616_CPU_AXI_CFG_REG, CCU_H616_CPU_AXI_MUX_MASK,
                      CCU_H616_CPU_AXI_MUX_PLL_CPUX);
      return;
    }
  spl_fatal("PLL_CPUX never locked", rd32(CCU_H616_PLL_CPUX_CTRL_REG));
}

static void setup_clocks(void) {
  // The power-switch gating and the resistor-calibration cell: both are
  // documented in u-boot's clock_init_safe() as required on the H616, and
  // the resistor calibration is the same cell h616_dram.c' OHMS240 pad
  // calibration uses.
  setbits_le32(PRCM_SYS_PWROFF_GATING_REG, BIT(4));
  udelay(1);
  setbits_le32(PRCM_RES_CAL_CTRL_REG, BIT(1));
  udelay(1);
  clrbits_le32(PRCM_RES_CAL_CTRL_REG, BIT(0));
  udelay(1);
  setbits_le32(PRCM_RES_CAL_CTRL_REG, BIT(0));

  set_cpu_pll(AWBM_BOARD_SPL_CPU_FREQ_MHZ);

  // PLL_PERIPH0 (u-boot's PLL6, the parent of the bus clocks): the register
  // value of the SoC, then wait for LOCK.
  wr32(CCU_H616_PLL_PERIPH0_CTRL_REG, CCU_H616_PLL_PERIPH0_VALUE);
  for (uint32_t i = 0; i < 40000000u; i++)
    if (rd32(CCU_H616_PLL_PERIPH0_CTRL_REG) & CCU_H616_PLL_LOCK)
      break;
  if (!(rd32(CCU_H616_PLL_PERIPH0_CTRL_REG) & CCU_H616_PLL_LOCK))
    spl_fatal("PLL_PERIPH0 never locked",
              rd32(CCU_H616_PLL_PERIPH0_CTRL_REG));

  // CPU/AXI, AHB1/AHB2, AHB3, APB1 factors and the MBUS clock source. The
  // values are the SoC's defaults from u-boot's clock_sun50i_h6.h
  // (CCM_CPU_AXI_DEFAULT_FACTORS, CCM_PSI_AHB1_AHB2_DEFAULT,
  // CCM_AHB3_DEFAULT, CCM_APB1_DEFAULT, MBUS_CLK_SRC_PLL6X2 | MBUS_CLK_M(3));
  // the MBUS gate and reset are opened by h616_dram.c's mctl_sys_init().
  clrsetbits_le32(CCU_H616_CPU_AXI_CFG_REG, CCU_H616_CPU_AXI_APB_MASK |
                                                CCU_H616_CPU_AXI_AXI_MASK,
                  CCU_H616_CPU_AXI_FACTORS);
  wr32(PSI_AHB1_AHB2_CFG_REG, CCU_H616_PSI_AHB1_AHB2_VALUE);
  wr32(CCU_H616_AHB3_CFG_REG, CCU_H616_AHB3_VALUE);
  wr32(CCU_H616_APB1_CFG_REG, CCU_H616_APB1_VALUE);
  wr32(CCU_H616_MBUS_CFG_REG, CCU_H616_MBUS_CLK_SRC_PLL6X2 |
                                  CCU_H616_MBUS_CLK_M(3));

  // APB2 (the console UART): oscillator, /1, /1 = 24 MHz, so the divisor of
  // AWBM_BOARD_UART_DIVISOR is right for the whole SPL (and for the
  // framework, which keeps the same clock).
  wr32(CCU_H616_APB2_CFG_REG, 0);
}

// ---------------------------------------------------------------------------
// Application load
// ---------------------------------------------------------------------------

// The uImage header is read into SRAM: the SPL's own .bss is in SRAM A1, so
// this buffer exists before DRAM does. 4-byte aligned because the SD driver
// fills the destination with 32-bit FIFO reads.
static uint8_t sHeader[UIMAGE_SECTOR_SIZE] __attribute__((aligned(4)));

static void load_and_start(uint32_t dram_size) {
  struct uimage_header* header = (struct uimage_header*)sHeader;
  const uint32_t dram_top = AWBM_BOARD_DRAM_BASE + dram_size;
  uint32_t magic;
  uint32_t size;
  uint32_t load;
  uint32_t entry;
  uint32_t sectors;

  spl_puts("[ SPL ] SD card: SMHC0, sector ");
  spl_putdec(AWBM_BOARD_APP_SD_SECTOR);
  spl_puts(" (byte 0x");
  spl_puthex(AWBM_BOARD_APP_SD_BYTE);
  spl_puts(")\r\n");

  if (mmc_disk_initialize(0) != 0) {
    spl_report_sdmmc();
    spl_fatal("SD card init failed (no card?)", sdmmc_wait_failure());
  }
  spl_wdt_feed();

  if (mmc_disk_read(0, sHeader, AWBM_BOARD_APP_SD_SECTOR, 1) != 0) {
    spl_report_sdmmc();
    spl_fatal("SD card header read failed", sdmmc_wait_failure());
  }

  magic = header_u32(header, 0);
  if (magic != UIMAGE_MAGIC) {
    spl_puts("[ SPL ] sector ");
    spl_putdec(AWBM_BOARD_APP_SD_SECTOR);
    spl_puts(" has no uImage (magic 0x");
    spl_puthex(magic);
    spl_puts(")\r\n");
    spl_fatal("bad image magic", magic);
  }

  size = header_u32(header, 12);
  load = header_u32(header, 16);
  entry = header_u32(header, 20);

  if (header->comp != UIMAGE_COMP_NONE)
    spl_fatal("image is compressed (rule uimg uses -C none)", header->comp);
  if (size == 0 || (size & 0xf0000000u) != 0)
    spl_fatal("image size makes no sense", size);
  // The whole payload has to land inside the DRAM the probe found, and the
  // load address has to be word aligned for the SD driver's FIFO reads.
  if ((load & 3) != 0 || load < AWBM_BOARD_DRAM_BASE || load >= dram_top ||
      load + size > dram_top) {
    spl_puts("[ SPL ] image loads at 0x");
    spl_puthex(load);
    spl_puts(" + 0x");
    spl_puthex(size);
    spl_puts(", DRAM ends at 0x");
    spl_puthex(dram_top);
    spl_puts("\r\n");
    spl_fatal("image does not fit into DRAM", load);
  }

  // The entry point. rule uimg calls mkimage without -e, and mkimage then
  // writes entry = the -a address (tools/mkimage.c: "if (!params.eflag) {
  // params.ep = params.addr; }", the +header_size only for XIP images), so
  // entry == load for every image of this build. A hand-made image can say
  // otherwise, and jumping outside the payload the SPL copied is a hang with
  // no diagnostic at all - so it is checked here, on the console.
  if (entry == 0)
    entry = load;
  if ((entry & 3) != 0 || entry < load || entry >= load + size) {
    spl_puts("[ SPL ] image entry 0x");
    spl_puthex(entry);
    spl_puts(" is outside the payload 0x");
    spl_puthex(load);
    spl_puts(" .. 0x");
    spl_puthex(load + size);
    spl_puts("\r\n");
    spl_fatal("image entry point makes no sense", entry);
  }

  spl_puts("[ SPL ] loading \"");
  for (uint32_t i = 0; i < sizeof(header->name) && header->name[i] != 0; i++)
    spl_putc((char)header->name[i]);
  spl_puts("\" 0x");
  spl_puthex(size);
  spl_puts(" bytes to 0x");
  spl_puthex(load);
  spl_puts("\r\n");

  // The image starts at byte 64 of the sector the header was read from, so
  // the first 448 payload bytes are already in sHeader; the sectors behind it
  // go straight into DRAM. The last read is rounded up to a sector, and the
  // slop past "size" lands in the application's .bss, which boot.S zeroes
  // before anything reads it.
  {
    uint8_t* dest = (uint8_t*)load;
    const uint32_t head_bytes = UIMAGE_SECTOR_SIZE - UIMAGE_HDR_SIZE;
    uint32_t rest;

    spl_memcpy(dest, (const uint8_t*)sHeader + UIMAGE_HDR_SIZE,
               size < head_bytes ? size : head_bytes);

    if (size > head_bytes) {
      rest = size - head_bytes;
      sectors = (rest + UIMAGE_SECTOR_SIZE - 1) / UIMAGE_SECTOR_SIZE;
      if (load + head_bytes + sectors * UIMAGE_SECTOR_SIZE > dram_top)
        spl_fatal("image (rounded to a sector) exceeds DRAM",
                  load + head_bytes + sectors * UIMAGE_SECTOR_SIZE);
      // One MMC read of the whole payload. fatfs/mmc_sunxi.c runs the card at
      // 3 MHz on a 1-bit bus: SD_CLK_FAST = SMHC0_CLK_REG 0x80000000 is OSC24M
      // with N = M = 1, and that clock's /2 post-divider is FIXED hardware
      // (H616 manual 3.3.5.77 documents no divider field for it; mainline
      // models it as ccu_mp's CCU_FEATURE_FIXED_POSTDIV = 2), so SCLK is
      // 12 MHz, and SMHC_CLKDIV 2 - whose field divides by 2 * value,
      // manual 5.3.6.23 - makes SMHC_CCLK 3 MHz. SMHC_CTYPE = 0, deliberately:
      // the 4-bit and high-speed modes need the sample-delay tuning of
      // SMHC_TMR/SMHC_NTSR, which that driver does not implement. The ceiling
      // is therefore 3 MHz / 8 = 0.375 MB/s, so a ~400 KB payload costs about
      // a second. Feeding the watchdog (if armed) on the way in and on the way
      // out bounds a single read at ~5 MiB against spl_wdt_guard()'s 16s
      // interval; the framework's images are far below that. A larger payload
      // would need a read loop with a feed per chunk.
      spl_wdt_feed();
      if (mmc_disk_read(0, (BYTE*)(dest + head_bytes),
                        AWBM_BOARD_APP_SD_SECTOR + 1, sectors) != 0) {
        spl_report_sdmmc();
        spl_fatal("SD card payload read failed", sdmmc_wait_failure());
      }
      spl_wdt_feed();
    }
  }

  spl_puts("[ SPL ] entry 0x");
  spl_puthex(entry);
  spl_puts(", leaving EL3 for AArch32 EL1 (SVC)\r\n");

#if AWBM_SPL_RAISES_APP_CPU_FREQ
  // The clock the application starts on: raise it here, at the very end, so
  // that the whole boot
  // (DRAM training, the SD reads) stays on the conservative SPL frequency and
  // only the application runs at the frequency that depends on the core rail
  // (AWBM_BOARD_APP_CPU_FREQ_MHZ, the board file's section 7b).
  // set_cpu_pll() moves the core to the 24 MHz oscillator while PLL_CPUX is
  // re-programmed and switches back once LOCK is set. PLL_CPUX feeds
  // CPU_AXI_CFG only: the DRAM, MBUS, AHB and APB clocks and the console UART
  // (APB2 = oscillator) are unaffected, so no driver state depends on it.
  spl_puts("[ SPL ] CPU -> ");
  spl_putdec(AWBM_BOARD_APP_CPU_FREQ_MHZ);
  spl_puts(" MHz\r\n");
  set_cpu_pll(AWBM_BOARD_APP_CPU_FREQ_MHZ);
  spl_wdt_feed();
#endif

  spl_enter_el1_svc(entry);
}

// ---------------------------------------------------------------------------

void spl_main(void) {
  uint32_t dram_size;
  const struct h616_dram_config* config = h616_dram_get_config();

  // Open the AHB1 and PIO clock gates (ports.c: PSI_AHB1_AHB2_GATING_REG
  // bits 0 and 5) before any pin is touched - accessing a gated Allwinner
  // module can stall the bus. The BROM has booted the card, so the gates
  // are open in practice; this makes the SPL independent of that.
  gpio_init();

  spl_uart_init();
  // AWBM_BOARD_NAME already names the SoC, because it is the board's identity
  // ("OrangePi Zero2 (Allwinner H616)", "OrangePi Zero 3 (Allwinner H618)",
  // "X96Q TV box (Allwinner H313)"), so the banner must not append one: on the
  // Zero 2W, the Zero 3 and the X96Q that printed the WRONG chip on the very
  // line a bring-up starts from.
  spl_puts("\r\n[ SPL ] " AWBM_BOARD_NAME ", SD-card boot, AArch32 EL3\r\n");

  // A watchdog that an earlier stage armed resets the whole system (CFG
  // defaults to "to whole system", manual 3.6.6.12) and its enable bit is
  // documented as R/W1S (manual 3.6.6.13), while the DRAM init and the SD
  // load below together can run for seconds - longer than the 0.5s default
  // interval. Disarm it first; if it cannot be disarmed, spl_wdt_feed() keeps
  // it happy at every stage boundary from here on. Announced first: this is
  // the SPL's first access to the Timer block, whose gate/reset the BROM
  // leaves closed, so a stop here has to name itself (3.5).
  spl_puts("[ SPL ] watchdog: opening the Timer block, reading its state\r\n");
  spl_wdt_guard();

  // Announce BEFORE running it: setup_clocks() writes PRCM, two PLLs and the
  // bus clocks, and a stop inside it must name itself instead of leaving the
  // banner as the last line. The achieved values follow after it.
  spl_puts("[ SPL ] clocks: PLL_CPUX, PLL_PERIPH0, AHB/APB, MBUS\r\n");
  setup_clocks();
  spl_puts("[ SPL ] clocks: CPU ");
  spl_putdec(AWBM_BOARD_SPL_CPU_FREQ_MHZ);
  spl_puts(" MHz, DRAM clock ");
  spl_putdec(AWBM_H616_DRAM_CLK);
  spl_puts(" MHz\r\n");
  spl_wdt_feed();

  dram_size = h616_dram_init();
  if (dram_size < AWBM_BOARD_DRAM_SIZE_MIN) {
    spl_puts("[ SPL ] DRAM probe found ");
    spl_putdec(dram_size >> 20);
    spl_puts(" MiB, this build needs ");
    spl_putdec(AWBM_BOARD_DRAM_SIZE_MIN >> 20);
    spl_puts(" MiB\r\n");
    spl_fatal("usable DRAM too small", dram_size);
  }

  spl_puts("[ SPL ] DRAM: ");
  spl_putdec(dram_size >> 20);
  spl_puts(" MiB, ");
  spl_putdec(config->bus_full_width ? 32 : 16);
  spl_puts(" bit, ");
  spl_putdec(config->ranks);
  spl_puts(" rank(s), columns ");
  spl_putdec(config->cols);
  spl_puts(", rows ");
  spl_putdec(config->rows);
  spl_puts("\r\n");

  spl_wdt_feed();
  load_and_start(dram_size);

  spl_fatal("load_and_start returned", 0);
}

#endif // AWBM_PLATFORM_h616


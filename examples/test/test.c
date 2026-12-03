/*
 * test.c -- system test program for the Allwinner bare-metal framework.
 *
 * It uses the portable driver API only (system.h, uart.h, display.h,
 * audio.h, rtc.h), contains no SoC-specific code and behaves the same on
 * every supported platform:
 *
 *  - startup() (the framework's entry point, called by the loader) brings
 *    up the MMU, interrupts, the timer, the framebuffer, the serial
 *    console, the SD card, the audio codec and the RTC, and calls main();
 *  - main() reports the system state on the UART, paints a test pattern on
 *    the screen and starts the audio pipeline;
 *  - hook_audio_get_sample() is called by the audio driver from interrupt
 *    context to produce the next stereo sample. It generates a 1 kHz
 *    square wave that is active for 0.5 s of every 2.5 s cycle, so the
 *    board emits a continuous "beep ... beep ..." on the codec output, and
 *    - if the HDMI transmitter is up - on the HDMI audio stream as well
 *    (audio_hdmi_enabled, see audio.h).
 *
 * configure.sh generates the build rules from examples/test/sources; the
 * object lands in build/examples/test/, the artifacts in build/ and the
 * standard commands are:
 *
 *   ninja                                      # framework + every .bin
 *   ninja examples                             # package every example
 *   ninja examples/test/test                   # build/test/test.sdimg
 *   ninja examples/test/test.sdimg             # SD-card image in build/
 *   sudo sunxi-fel -v -p spl sunxi-spl.bin write 0x40000000 \
 *        build/test.bin exe 0x40000000         # load & run on a board
 *
 * The default target ("all", pinned with ninja's "default" keyword) stops at
 * test.bin (objcopy); the packaging chain (.uimg/.sdimg, which needs
 * mkimage/parted/mkfs.vfat/mcopy) is opt-in through
 * "ninja examples/test/test". NO ninja target runs "sudo sunxi-fel":
 * configure.sh emits no edge that uses the upload rule, because a sudo
 * prompt on stdin hangs an unattended build (and the rule retries 5 times);
 * loading the program on a board is the explicit host command above, exactly
 * like build.mk's separate "install" target.
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "system.h"
#include "uart.h"
#include "display.h"
#include "audio.h"
#include "rtc.h"

#define BEEP_DURATION_MS	500
#define BEEP_PAUSE_MS		2000
#define BEEP_PERIOD_MS		(BEEP_DURATION_MS + BEEP_PAUSE_MS)

#define BEEP_FREQUENCY_HZ	1000
#define AUDIO_AMPLITUDE		0x3000	/* about 19 % of full scale */
#define AUDIO_BUF_LEN		1024	/* frames per audio DMA buffer */

/* The audio output is 48 kHz, 16 bit, stereo on all platforms. */
#define SAMPLE_RATE_HZ		48000
#define SAMPLES_PER_BEEP	(SAMPLE_RATE_HZ * BEEP_DURATION_MS / 1000)
#define SAMPLES_PER_PERIOD	(SAMPLE_RATE_HZ * BEEP_PERIOD_MS / 1000)
#define SAMPLES_PER_HALF_CYCLE	(SAMPLE_RATE_HZ / (2 * BEEP_FREQUENCY_HZ))

/* The status panel on the right occupies a quarter of the screen. */
#define PANEL_DIVISOR		4

#define SCREENSHOT_UNUSED	4	/* one tenth of a cycle, in ms */

/* 8 bit per component, packed as XRGB8888 in the framebuffer. */
#define RGB(r, g, b) \
	(0xff000000u | (((r) & 0xff) << 16) | (((g) & 0xff) << 8) | ((b) & 0xff))

#define COLOR_WHITE		RGB(255, 255, 255)
#define COLOR_YELLOW		RGB(255, 255,   0)
#define COLOR_CYAN		RGB(  0, 255, 255)
#define COLOR_MAGENTA		RGB(255,   0, 255)
#define COLOR_RED		RGB(255,   0,   0)
#define COLOR_GREEN		RGB(  0, 255,   0)
#define COLOR_BLUE		RGB(  0,   0, 255)
#define COLOR_BLACK		RGB(  0,   0,   0)

/* Position in the 2.5 s beep cycle, advanced by the audio interrupt. */
static volatile uint32_t audio_sample_pos;
static volatile uint32_t beep_cycles;	/* number of completed cycles */
static int screen_width, screen_height;	/* active display mode */

/*
 * Audio driver callback, invoked from interrupt context for every sample
 * until the DMA buffers are filled. The sample position drives both the
 * square wave and the progress marker on the screen.
 */
void hook_audio_get_sample(int16_t *l, int16_t *r)
{
	uint32_t pos = audio_sample_pos;
	int16_t value = 0;

	if (pos < SAMPLES_PER_BEEP)
		value = ((pos / SAMPLES_PER_HALF_CYCLE) & 1) ?
			-AUDIO_AMPLITUDE : AUDIO_AMPLITUDE;

	audio_sample_pos = (pos + 1) % SAMPLES_PER_PERIOD;
	if (audio_sample_pos == 0)
		beep_cycles++;

	*l = value;
	*r = value;
}

static bool beep_active(void)
{
	return audio_sample_pos < SAMPLES_PER_BEEP;
}

/* ---------------------------------------------------------------- drawing */

/*
 * display_set_mode(x, y, 0, 0) allocates a linear XRGB8888 framebuffer of
 * x * y pixels (see display.h), so the line stride is the width.
 */
static void fill_rect(int x, int y, int width, int height, uint32_t color)
{
	int i, j;

	for (j = 0; j < height; j++)
		for (i = 0; i < width; i++)
			display_active_buffer[(y + j) * screen_width + x + i] =
				color;
}

static void draw_rect(int x, int y, int width, int height, int thickness,
		      uint32_t color)
{
	fill_rect(x, y, width, thickness, color);
	fill_rect(x, y + height - thickness, width, thickness, color);
	fill_rect(x, y, thickness, height, color);
	fill_rect(x + width - thickness, y, thickness, height, color);
}

/*
 * Test pattern: colour bars, greyscale ramp, checkerboard, frame and
 * crosshair, all derived from the active mode so that it works at any
 * resolution.
 */
static void draw_test_pattern(void)
{
	int bars_area_width = screen_width - screen_width / PANEL_DIVISOR;
	int bar_width = bars_area_width / 8, bars_height = screen_height / 2;
	int block = bars_area_width / 16, fields_top = bars_height * 5 / 4;
	int fields_height = screen_height - fields_top;
	const uint32_t bars[] = { COLOR_YELLOW, COLOR_CYAN, COLOR_MAGENTA,
		COLOR_RED, COLOR_GREEN, COLOR_BLUE, COLOR_WHITE, COLOR_BLACK };
	int x, y, i;

	for (i = 0; i < 8; i++)
		fill_rect(i * bar_width, 0, bar_width, bars_height, bars[i]);
	for (i = 1; i < 8; i++)	/* black separators between the color bars */
		fill_rect(i * bar_width - bar_width / 8, 0, bar_width / 4,
			  bars_height, COLOR_BLACK);

	for (i = 0; i < 16; i++) {	/* greyscale ramp */
		uint8_t gray = 0xf0 * i / 15;

		fill_rect(i * block, bars_height, block,
			  fields_top - bars_height, RGB(gray, gray, gray));
	}

	for (y = 0; y < 4; y++)		/* alternating black and white fields */
		for (x = 0; x < 16; x++)
			fill_rect(x * block, fields_top + y * fields_height / 4,
				  block, fields_height / 4,
				  ((x + y) & 1) ? COLOR_WHITE : COLOR_BLACK);

	draw_rect(0, 0, screen_width, screen_height, 4, COLOR_WHITE);
	fill_rect(screen_width / 2 - 2, 8, 4, screen_height - 16, COLOR_RED);
	fill_rect(8, screen_height / 2 - 2, screen_width - 16, 4, COLOR_RED);
}

/*
 * Status panel: a "beep" indicator box and a timeline of the 2.5 s cycle
 * with a marker tracking the audio stream. Drawn over the right quarter of
 * the test pattern.
 */
static void draw_status_panel(void)
{
	int panel_width = screen_width / PANEL_DIVISOR;
	int panel_x = screen_width - panel_width;
	int box_x = panel_x + panel_width / 8, box_y = screen_height / 8;
	int box_width = panel_width * 3 / 4, box_height = panel_width / 4;
	int bar_y = screen_height * 2 / 3, bar_height = 16;
	int marker = (int)((uint64_t)audio_sample_pos * box_width /
			   SAMPLES_PER_PERIOD);

	fill_rect(panel_x, 0, panel_width, screen_height, COLOR_BLACK);
	draw_rect(box_x, box_y, box_width, box_height, 4, COLOR_WHITE);
	fill_rect(box_x + 6, box_y + 6, box_width - 12, box_height - 12,
		  beep_active() ? COLOR_YELLOW : COLOR_BLACK);
	fill_rect(box_x, bar_y, box_width, bar_height, COLOR_WHITE);
	fill_rect(box_x, bar_y,
		  box_width * BEEP_DURATION_MS / BEEP_PERIOD_MS, bar_height,
		  COLOR_GREEN);
	fill_rect(box_x + marker, bar_y - 4, 4, bar_height + 8, COLOR_RED);
}

/* Prints "BEEP" / "quiet" whenever the audio output changes state. */
static void report_beep_state(void)
{
	static bool last_beep;
	bool beep = beep_active();

	if (beep == last_beep)
		return;
	last_beep = beep;
	printf("[%8llu ms] %s\n",
	       (unsigned long long)sys_get_msec(), beep ? "BEEP" : "quiet");
	fflush(stdout);
}

/* ------------------------------------------------------------------ report */

static void print_system_report(void)
{
	int year = rtc_get_year(), month = rtc_get_month(), day = rtc_get_day();
	int weekday = rtc_get_weekday();
	int hour = rtc_get_hour(), minute = rtc_get_minute();
	int second = rtc_get_second();

	uart_print("----------------------------------------------\n");
	uart_print(" Allwinner bare-metal framework: system test\n");
	uart_print(" UART, display test pattern and square wave beep\n");
	uart_print("----------------------------------------------\n");
	printf("Built on %s %s\n", __DATE__, __TIME__);
	printf("Heap: %lu KiB free\n", (unsigned long)sys_mem_free() / 1024);
	printf("Display: %dx%d, %s output\n", screen_width, screen_height,
	       display_is_digital ? "digital (HDMI)" : "analog (CVBS)");
	printf("Audio: %d Hz square wave, amplitude %d, %d ms on, %d ms off",
	       BEEP_FREQUENCY_HZ, AUDIO_AMPLITUDE, BEEP_DURATION_MS,
	       BEEP_PAUSE_MS);
	printf(", HDMI audio %s\n", audio_hdmi_enabled ? "on" : "off");
	if (year > 0 && month > 0 && day > 0)
		printf("RTC: %04d-%02d-%02d, weekday %d, "
		       "%02d:%02d:%02d\n", year, month, day, weekday, hour,
		       minute, second);
	else
		printf("RTC: not Set\n");
	fflush(stdout);
}

/* -------------------------------------------------------------------- main */

void main(void)
{
	uint32_t last_cycles = 0;
	unsigned int screens = 0;

	screen_width = DISPLAY_PHYS_RES_X;
	screen_height = DISPLAY_PHYS_RES_Y;
	print_system_report();

	/* Show the test pattern at the native display resolution. */
	display_set_mode(screen_width, screen_height, 0, 0);
	draw_test_pattern();
	draw_status_panel();
	display_swap_buffers();
	draw_test_pattern();
	draw_status_panel();
	display_swap_buffers();
	printf("[%8llu ms] Test pattern shown on %dx%d\n",
	       (unsigned long long)sys_get_msec(), screen_width,
	       screen_height);
	fflush(stdout);

	/*
	 * Start the audio pipeline. The driver calls
	 * hook_audio_get_sample() from its interrupt handler to keep the
	 * DMA buffers filled, so the beep runs without any CPU load here.
	 */
	audio_start(AUDIO_BUF_LEN);
	printf("[%8llu ms] Audio started, %d frames per DMA buffer\n",
	       (unsigned long long)sys_get_msec(), AUDIO_BUF_LEN);
	audio_dump_status();
	fflush(stdout);

	/* Beep forever; the status panel is refreshed at about 10 Hz. */
	for (;;) {
		report_beep_state();
		draw_status_panel();
		display_swap_buffers();
		screens++;

		if (beep_cycles != last_cycles) {
			last_cycles = beep_cycles;
			printf("[%8llu ms] Beep cycle %lu, loops %u,"
			       " %lu KiB heap free\n",
			       (unsigned long long)sys_get_msec(),
			       (unsigned long)last_cycles, screens,
			       (unsigned long)sys_mem_free() / 1024);
			/* Register state of the audio output path: lets a
			 * silent speaker be diagnosed from the UART log. */
			audio_dump_status();
			fflush(stdout);
		}

		udelay(BEEP_PERIOD_MS * 100);	/* a tenth of the cycle */
	}
}


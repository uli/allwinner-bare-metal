/*
 * test.c -- system test program for the Allwinner bare-metal framework.
 *
 * It uses the portable driver API only (system.h, uart.h, display.h,
 * audio.h, rtc.h, usb.h, network.h, fs.h) plus lwIP's raw API for the DHCP
 * client, contains no SoC-specific code and behaves the same on every
 * supported platform:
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
 *  - the USB host test pumps the host stack with usb_task(), reports
 *    whether the keyboard on the test board's USB port enumerated, echoes
 *    the typed characters on the console and drives the keyboard's LEDs.
 *    Tinyusb only mentions a device once a class driver has mounted it, so
 *    the framework prints the enumeration events and the controller state
 *    (the hooks and usb_dump_status() in usb.c); the test adds the verdict,
 *    the key trace and the indicators on the screen.
 *  - the Ethernet test brings the link up with network_if_start(), starts
 *    DHCP on the framework's lwIP interface and pumps it with network_task()
 *    until DHCP binds a lease, printing address, netmask, gateway, DNS server
 *    and lease time. Not every board has an Ethernet port (board.h
 *    AWBM_BOARD_HAS_EMAC) and a cable may be missing, so both are reported:
 *    the port is skipped on a board without an EMAC, and a link that stays
 *    down or a network with no DHCP server ends in a bounded timeout. The
 *    pump runs on forever, so a cable plugged later still gets a lease and a
 *    lease is renewed.
 *  - the CPU test releases a second core of the cluster with
 *    smp_start_secondary_core() and runs a task on it: the task reports the
 *    core id it got, exercises its own stack, computes a checksum and beats
 *    until the end. Core 0 states the verdict, shows "core up" and "beating"
 *    on the screen and prints the beat count in every cycle. The task
 *    publishes state instead of printing, because the console is unlocked.
 *  - the MMC test brings up the SD controller with fs_init() and lists the
 *    root directory of the FAT volume "/sd": the disk layer reports an empty
 *    slot as a non-zero status, so a board without a card ends in a "NO CARD"
 *    verdict instead of a wait.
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
#include <string.h>
#include <arm/synchronize.h>	/* dmb(), for the secondary core's report */

#include "board.h"
#include "system.h"
#include "uart.h"
#include "display.h"
#include "audio.h"
#include "rtc.h"
#include "usb.h"
#include "lwip/dhcp.h"
#include "lwip/dns.h"
#include "lwip/ip4_addr.h"
#include "lwip/netif.h"
#include "lwip/prot/dhcp.h"
#include "network.h"
#include "smp.h"
#include "fs.h"
#include "fatfs/ff.h"
#include "fatfs/diskio.h"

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

/* Indicator grid width in boxes; three columns and four rows fit on the
 * panel, above its timeline bar. */
#define IND_GRID_COLUMNS	2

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

/* --------------------------------------------------------------------- USB
 *
 * The test board's USB-A socket feeds host port 1, and a keyboard hangs
 * off it. startup() has already powered the controllers; enumeration only
 * advances while usb_task() runs, so the test pumps it and reports:
 *
 *  - the framework prints the enumeration events and, on a failure, the
 *    controller and root hub port state (the hooks in usb.c);
 *  - the test decodes the keyboard reports, echoes the typed characters,
 *    writes the keyboard's LEDs back and states a verdict.
 */

#define PUMP_SLICE_MS		10	/* usb_task() / network_task() this often */
#define USB_ENUM_WAIT_MS	2000	/* time a keyboard needs to enumerate */
#define USB_KEY_QUEUE_LEN	64	/* characters of keyboard reports */

/*
 * The keyboard report hook runs in the OHCI interrupt handler, so it only
 * records what it saw. Printing happens from the main loop, and the LED
 * write has to happen there: this tinyusb's class control transfer
 * busy-waits for the interrupt that completes it.
 */
static volatile uint32_t usb_kbd_reports;	/* reports received */
static volatile uint32_t usb_kbd_reports_dropped;
static volatile uint32_t usb_kbd_keys;		/* key-down edges */
static volatile uint8_t usb_kbd_keycode;	/* last key pressed */
static volatile bool usb_kbd_key_down;
static volatile uint8_t usb_kbd_leds;		/* LED state the test drives */
static volatile bool usb_leds_dirty;
static volatile int usb_kbd_hcd;		/* 0: no keyboard mounted */
static volatile uint8_t usb_kbd_addr;
static volatile uint32_t usb_devices_failed;
static char usb_key_queue[USB_KEY_QUEUE_LEN];
static volatile uint32_t usb_key_head, usb_key_tail;

/*
 * HID usage id -> ASCII (US layout). The tinyusb table is not built, and a
 * boot-protocol keyboard's printable codes are 0x04 .. 0x38.
 */
static const char usb_key_plain[] = {
	[HID_KEY_A] = 'a', [HID_KEY_B] = 'b', [HID_KEY_C] = 'c',
	[HID_KEY_D] = 'd', [HID_KEY_E] = 'e', [HID_KEY_F] = 'f',
	[HID_KEY_G] = 'g', [HID_KEY_H] = 'h', [HID_KEY_I] = 'i',
	[HID_KEY_J] = 'j', [HID_KEY_K] = 'k', [HID_KEY_L] = 'l',
	[HID_KEY_M] = 'm', [HID_KEY_N] = 'n', [HID_KEY_O] = 'o',
	[HID_KEY_P] = 'p', [HID_KEY_Q] = 'q', [HID_KEY_R] = 'r',
	[HID_KEY_S] = 's', [HID_KEY_T] = 't', [HID_KEY_U] = 'u',
	[HID_KEY_V] = 'v', [HID_KEY_W] = 'w', [HID_KEY_X] = 'x',
	[HID_KEY_Y] = 'y', [HID_KEY_Z] = 'z',
	[HID_KEY_1] = '1', [HID_KEY_2] = '2', [HID_KEY_3] = '3',
	[HID_KEY_4] = '4', [HID_KEY_5] = '5', [HID_KEY_6] = '6',
	[HID_KEY_7] = '7', [HID_KEY_8] = '8', [HID_KEY_9] = '9',
	[HID_KEY_0] = '0', [HID_KEY_RETURN] = '\n', [HID_KEY_TAB] = '\t',
	[HID_KEY_SPACE] = ' ', [HID_KEY_MINUS] = '-', [HID_KEY_EQUAL] = '=',
	[HID_KEY_BRACKET_LEFT] = '[', [HID_KEY_BRACKET_RIGHT] = ']',
	[HID_KEY_BACKSLASH] = '\\', [HID_KEY_SEMICOLON] = ';',
	[HID_KEY_APOSTROPHE] = '\'', [HID_KEY_GRAVE] = '`',
	[HID_KEY_COMMA] = ',', [HID_KEY_PERIOD] = '.', [HID_KEY_SLASH] = '/',
};

static const char usb_key_shifted[] = {
	[HID_KEY_A] = 'A', [HID_KEY_B] = 'B', [HID_KEY_C] = 'C',
	[HID_KEY_D] = 'D', [HID_KEY_E] = 'E', [HID_KEY_F] = 'F',
	[HID_KEY_G] = 'G', [HID_KEY_H] = 'H', [HID_KEY_I] = 'I',
	[HID_KEY_J] = 'J', [HID_KEY_K] = 'K', [HID_KEY_L] = 'L',
	[HID_KEY_M] = 'M', [HID_KEY_N] = 'N', [HID_KEY_O] = 'O',
	[HID_KEY_P] = 'P', [HID_KEY_Q] = 'Q', [HID_KEY_R] = 'R',
	[HID_KEY_S] = 'S', [HID_KEY_T] = 'T', [HID_KEY_U] = 'U',
	[HID_KEY_V] = 'V', [HID_KEY_W] = 'W', [HID_KEY_X] = 'X',
	[HID_KEY_Y] = 'Y', [HID_KEY_Z] = 'Z',
	[HID_KEY_1] = '!', [HID_KEY_2] = '@', [HID_KEY_3] = '#',
	[HID_KEY_4] = '$', [HID_KEY_5] = '%', [HID_KEY_6] = '^',
	[HID_KEY_7] = '&', [HID_KEY_8] = '*', [HID_KEY_9] = '(',
	[HID_KEY_0] = ')', [HID_KEY_RETURN] = '\n', [HID_KEY_TAB] = '\t',
	[HID_KEY_SPACE] = ' ', [HID_KEY_MINUS] = '_', [HID_KEY_EQUAL] = '+',
	[HID_KEY_BRACKET_LEFT] = '{', [HID_KEY_BRACKET_RIGHT] = '}',
	[HID_KEY_BACKSLASH] = '|', [HID_KEY_SEMICOLON] = ':',
	[HID_KEY_APOSTROPHE] = '"', [HID_KEY_GRAVE] = '~',
	[HID_KEY_COMMA] = '<', [HID_KEY_PERIOD] = '>', [HID_KEY_SLASH] = '?',
};

static char usb_key_ascii(uint8_t code, uint8_t modifier)
{
	bool shift = (modifier & (KEYBOARD_MODIFIER_LEFTSHIFT |
				  KEYBOARD_MODIFIER_RIGHTSHIFT)) != 0;
	bool caps = (usb_kbd_leds & KEYBOARD_LED_CAPSLOCK) != 0;
	bool upper;

	if (code >= sizeof(usb_key_plain))
		return 0;
	upper = (code >= HID_KEY_A && code <= HID_KEY_Z) ? (shift != caps)
							 : shift;
	return upper ? usb_key_shifted[code] : usb_key_plain[code];
}

static void usb_key_enqueue(char c)
{
	uint32_t next = (usb_key_head + 1) % USB_KEY_QUEUE_LEN;

	if (c == 0)
		return;
	if (next == usb_key_tail) {	/* the console is too slow: drop */
		usb_kbd_reports_dropped++;
		return;
	}
	usb_key_queue[usb_key_head] = c;
	usb_key_head = next;
}

/* -------------------------------- keyboard and enumeration events, from USB */

void hook_usb_keyboard_mounted(int hcd, uint8_t dev_addr)
{
	usb_kbd_hcd = hcd;
	usb_kbd_addr = dev_addr;
	printf("USB: keyboard enumerated, host port %d, address %u: type on "
	       "it to see the characters, Caps Lock sets its LED\n",
	       hcd, dev_addr);
	fflush(stdout);
}

void hook_usb_keyboard_unmounted(int hcd, uint8_t dev_addr)
{
	printf("USB: keyboard of host port %d, address %u, unmounted\n", hcd,
	       dev_addr);
	usb_kbd_hcd = 0;
	usb_kbd_key_down = false;
	fflush(stdout);
}

/*
 * Invoked from the OHCI interrupt handler, and the test board has a single
 * keyboard, so one "keys held last time" array is enough to find the
 * key-down edges.
 */
void hook_usb_keyboard_report(int hcd, uint8_t dev_addr,
			      hid_keyboard_report_t *r)
{
	static uint8_t held[6];
	bool down = false;

	for (unsigned int i = 0; i < sizeof(r->keycode); i++) {
		uint8_t code = r->keycode[i];
		bool seen = false;

		if (code == 0)
			continue;
		down = true;
		for (unsigned int j = 0; j < sizeof(held); j++)
			if (held[j] == code) {
				seen = true;
				break;
			}
		if (seen)
			continue;
		usb_kbd_keys++;
		usb_kbd_keycode = code;
		if (code == HID_KEY_CAPS_LOCK) {
			usb_kbd_leds ^= KEYBOARD_LED_CAPSLOCK;
			usb_leds_dirty = true;
		} else {
			usb_key_enqueue(usb_key_ascii(code, r->modifier));
		}
	}
	memcpy(held, r->keycode, sizeof(held));
	usb_kbd_key_down = down;
	usb_kbd_reports++;
	(void)hcd;
	(void)dev_addr;
}

void hook_usb_device_failed(int hcd, tusb_error_t error)
{
	usb_devices_failed++;
	printf("USB: the device of host port %d did not enumerate, error %d\n",
	       hcd, (int)error);
	usb_dump_status();	/* says why: gates, clocks, port state */
	fflush(stdout);
}

/* ------------------------------------------------------- keyboard, main loop */

static void usb_report_keys(void)
{
	while (usb_key_tail != usb_key_head) {
		char c = usb_key_queue[usb_key_tail];

		usb_key_tail = (usb_key_tail + 1) % USB_KEY_QUEUE_LEN;
		putchar(c);
	}
	if (usb_kbd_reports_dropped) {
		printf("USB: %lu character(s) dropped\n",
		       (unsigned long)usb_kbd_reports_dropped);
		usb_kbd_reports_dropped = 0;
	}
	fflush(stdout);
}

/*
 * SET_REPORT is a control transfer, so it runs in task context only, with
 * the interrupt handler able to complete it.
 */
static void usb_apply_leds(void)
{
	int hcd = usb_kbd_hcd;
	uint8_t leds = usb_kbd_leds;
	bool ok;

	if (!usb_leds_dirty)
		return;
	usb_leds_dirty = false;
	if (hcd == 0)
		return;
	ok = usb_keyboard_set_leds(hcd, usb_kbd_addr, leds);
	printf("USB: wrote LEDs 0x%02x of host port %d, address %u: %s\n",
	       leds, hcd, usb_kbd_addr, ok ? "ok" : "the device did not accept them");
	fflush(stdout);
}

/* The Ethernet test below pumps the same slices; declared here because its
 * section follows the USB one. */
static void net_poll(void);

/*
 * Pump the cooperative stacks: usb_task() and network_task() have to run this
 * often for a device to enumerate, for frames to reach lwIP and for its timers
 * to run. The LED write and the console echo happen here, in task context.
 */
static void pump_ms(unsigned int msec)
{
	for (unsigned int i = 0; i < msec / PUMP_SLICE_MS; i++) {
		usb_task();
		net_poll();
		udelay(PUMP_SLICE_MS * 1000);
		usb_apply_leds();
		usb_report_keys();
	}
}

/*
 * Verdict of the USB host test. A device that was plugged before the
 * controller came up can be missed, so the root hub port power is cycled
 * once if nothing mounted.
 */
static void usb_host_test(void)
{
	printf("[%8llu ms] USB: %d host port(s), pumping the host stack\n",
	       (unsigned long long)sys_get_msec(), AWBM_BOARD_USB_HOST_PORTS);
	usb_dump_status();
	pump_ms(USB_ENUM_WAIT_MS);

	if (usb_kbd_hcd == 0) {
		printf("[%8llu ms] USB: no keyboard mounted, cycling the root "
		       "hub port power\n",
		       (unsigned long long)sys_get_msec());
		for (int port = 1; port <= AWBM_BOARD_USB_HOST_PORTS; port++)
			usb_port_power_cycle(port);
		pump_ms(USB_ENUM_WAIT_MS);
	}

	printf("[%8llu ms] USB host test: %s (%lu report(s), %lu key press(es), "
	       "%lu enumeration failure(s))\n",
	       (unsigned long long)sys_get_msec(),
	       usb_kbd_hcd ? "PASS, keyboard mounted" : "FAIL, no keyboard mounted",
	       (unsigned long)usb_kbd_reports, (unsigned long)usb_kbd_keys,
	       (unsigned long)usb_devices_failed);
	usb_dump_status();
	fflush(stdout);
}

/* ------------------------------------------------------------- Ethernet
 *
 * startup() has built lwIP's "en" interface for a board that has an EMAC
 * behind a PHY (board.h AWBM_BOARD_HAS_EMAC) and left the link down. The
 * stack is cooperative (NO_SYS=1), so it only advances while network_task()
 * runs, which the pump above calls:
 *
 *  - a board without an Ethernet port has no interface at all and is skipped;
 *  - a link that stays down means no cable: the test reports "NO CABLE"
 *    (not a code failure) and does not wait for DHCP. DHCP is still started
 *    so a cable plugged in later gets a lease;
 *  - no DHCP server ends in a bounded timeout, and lwIP later falls back to a
 *    link-local address, not in a stall.
 *
 * The verdict is printed once, the pump continues from the main loop, so a
 * cable plugged in later gets a lease and a lease is renewed.
 */

#define NET_DHCP_TIMEOUT_MS	30000	/* DISCOVER retries, address check, probes */
#define NET_IP_STR_LEN		16	/* "255.255.255.255" */
#define NET_IND_FIRST_ROW	2	/* indicator rows below the USB grid */

#if AWBM_BOARD_HAS_EMAC
static bool net_link_up;
static bool net_dhcp_running;	/* a lease is being waited for */
static bool net_dhcp_failed;	/* the wait ended without one */
static bool net_has_addr;	/* the interface has an IPv4 address */
static bool net_link_local;	/* 169.254.x.x: lwIP's fallback, no server */
static ip4_addr_t net_last_addr;	/* last address seen, to spot changes */
static uint64_t net_lease_deadline;
static char net_ip[NET_IP_STR_LEN];	/* the address, for the status lines */

#define NET_IP_FMT		"%u.%u.%u.%u"
#define NET_IP_ARG(ip4)		ip4_addr1(ip4), ip4_addr2(ip4), \
				ip4_addr3(ip4), ip4_addr4(ip4)

/* The address, and what a lease came with: netmask, gateway, DNS, lease. */
static void net_report_addr(void)
{
	const struct dhcp *dhcp = netif_dhcp_data(&netif_eth0);
	const ip4_addr_t *ip = netif_ip4_addr(&netif_eth0);
	const ip4_addr_t *netmask = netif_ip4_netmask(&netif_eth0);
	const ip4_addr_t *gw = netif_ip4_gw(&netif_eth0);
	const ip_addr_t *dns = dns_getserver(0);
	const char *kind = net_link_local ? "link-local address" : "DHCP lease";

	printf("[%8llu ms] Network: %s " NET_IP_FMT ", netmask " NET_IP_FMT
	       ", gateway " NET_IP_FMT ", DNS " NET_IP_FMT ", lease %lu s\n",
	       (unsigned long long)sys_get_msec(), kind,
	       NET_IP_ARG(ip), NET_IP_ARG(netmask), NET_IP_ARG(gw),
	       NET_IP_ARG(ip_2_ip4(dns)),
	       (unsigned long)(dhcp ? dhcp->offered_t0_lease : 0));
	fflush(stdout);
}

/*
 * The H616 driver evaluates the PHY inside network_task(), so the interface's
 * link state - and with it a cable plugged in later - is only visible after
 * that call.
 */
static void net_check_link(void)
{
	bool up = netif_is_link_up(&netif_eth0) != 0;

	if (up == net_link_up)
		return;
	net_link_up = up;
	printf("[%8llu ms] Network: link %s\n",
	       (unsigned long long)sys_get_msec(), up ? "up" : "down");
	fflush(stdout);
}

/*
 * Follow the address, not the DHCP state: a renewal runs through RENEWING and
 * REBINDING with the address unchanged, and lwIP's link-local fallback is not
 * a lease.
 */
static void net_check_addr(void)
{
	const ip4_addr_t *ip = netif_ip4_addr(&netif_eth0);

	if (ip4_addr_eq(ip, &net_last_addr))
		return;
	ip4_addr_copy(net_last_addr, *ip);
	ip4addr_ntoa_r(ip, net_ip, sizeof(net_ip));
	net_has_addr = !ip4_addr_isany(ip);
	net_link_local = net_has_addr && ip4_addr_islinklocal(ip);
	if (!net_has_addr) {
		printf("[%8llu ms] Network: address released, link %s\n",
		       (unsigned long long)sys_get_msec(),
		       net_link_up ? "up" : "down");
		fflush(stdout);
		return;
	}
	net_report_addr();
	if (!net_link_local) {
		net_dhcp_running = false;
		net_dhcp_failed = false;
	}
}

static void net_check_timeout(void)
{
	if (!net_dhcp_running || sys_get_msec() < net_lease_deadline)
		return;
	net_dhcp_running = false;
	net_dhcp_failed = true;
	printf("[%8llu ms] Network: no DHCP address in %u ms, link %s\n",
	       (unsigned long long)sys_get_msec(), NET_DHCP_TIMEOUT_MS,
	       net_link_up ? "up (DHCP server present?)" : "down (cable?)");
	fflush(stdout);
}

/* One word for the client in the periodic status line. */
static const char *net_dhcp_state_str(void)
{
	if (net_dhcp_running)
		return "running";
	if (net_link_local)
		return "no server";
	if (net_has_addr)
		return "bound";
	return net_dhcp_failed ? "timed out" : "off";
}

static void net_start(void)
{
	err_t err;

	printf("[%8llu ms] Network: bringing the interface up\n",
	       (unsigned long long)sys_get_msec());
	fflush(stdout);
	network_if_start();	/* waits for auto-negotiation, up to ~5 s */
	net_poll();		/* the link state is only current after this */

	/* Start DHCP even with the link down so a late cable works. */
	err = dhcp_start(&netif_eth0);
	if (err != ERR_OK) {
		net_dhcp_failed = true;
		printf("[%8llu ms] Network: dhcp_start() failed, error %d\n",
		       (unsigned long long)sys_get_msec(), (int)err);
		fflush(stdout);
		return;
	}
	if (!net_link_up) {
		printf("[%8llu ms] Network: link down, not waiting for DHCP\n",
		       (unsigned long long)sys_get_msec());
		fflush(stdout);
		return;
	}
	net_dhcp_running = true;
	net_lease_deadline = sys_get_msec() + NET_DHCP_TIMEOUT_MS;
	printf("[%8llu ms] Network: DHCP started, link up\n",
	       (unsigned long long)sys_get_msec());
	fflush(stdout);
}
#endif  /* AWBM_BOARD_HAS_EMAC */

/* One slice of the cooperative stack. Safe on a board without an EMAC: its
 * netif is zeroed, so network_task() drains the loop interface only. */
static void net_poll(void)
{
	network_task();
#if AWBM_BOARD_HAS_EMAC
	net_check_link();
	net_check_addr();
	net_check_timeout();
#endif
}

static void net_dump_status(void)
{
#if AWBM_BOARD_HAS_EMAC
	printf("[%8llu ms] Network: link %s, DHCP %s, address %s\n",
	       (unsigned long long)sys_get_msec(),
	       net_link_up ? "up" : "down", net_dhcp_state_str(),
	       net_has_addr ? net_ip : "none");
	fflush(stdout);
#endif
}

/* Does the port get a link, and does DHCP configure an address? */
static void network_test(void)
{
#if !AWBM_BOARD_HAS_EMAC
	printf("[%8llu ms] Ethernet test: SKIP, this board has no Ethernet port\n",
	       (unsigned long long)sys_get_msec());
	fflush(stdout);
#else
	const char *verdict;

	net_start();
	while (net_dhcp_running)
		pump_ms(PUMP_SLICE_MS);

	if (net_has_addr && !net_link_local)
		verdict = "PASS, address configured by DHCP";
	else if (!net_link_up)
		verdict = "NO CABLE, link down";
	else if (net_link_local)
		verdict = "FAIL, link-local address, no DHCP server";
	else
		verdict = "FAIL, no DHCP address (server not answering?)";

	printf("[%8llu ms] Ethernet test: %s (link %s, address %s)\n",
	       (unsigned long long)sys_get_msec(), verdict,
	       net_link_up ? "up" : "down", net_has_addr ? net_ip : "none");
	fflush(stdout);
#endif
}

/* ------------------------------------------------------------------ CPU (SMP)
 *
 * smp_start_secondary_core() (smp_h3.c / smp_h616.c) releases a core of the
 * cluster: on the H616 the register block depends on the die revision
 * startup() printed, and the core is released in AArch64 - the only state
 * that takes the programmed reset vector - whose trampoline switches it to
 * AArch32 EL3, from where boot.S hands it over to Non-secure EL1. Three
 * constraints shape the task below:
 *
 *  - smp.c calls the task in a loop, so it must never return;
 *  - that hand-off masks IRQ and FIQ in its SPSR, so the task may not wait
 *    for an interrupt;
 *  - the console has no inter-core lock, so the task publishes state and
 *    core 0 prints it.
 */

#define SMP_SECONDARY_CPUID	1	/* the core this test releases */
#define SMP_TASK_STACK_SIZE	(16 * 1024)
#define SMP_BOOT_TIMEOUT_MS	1000	/* time a released core gets to report */
#define SMP_HEARTBEAT_MS	200	/* rate of the secondary's counter */
#define SMP_STACK_CHECK_WORDS	256	/* words of the task's local array */
#define SMP_WORK_ITERATIONS	100000	/* bounded computation on the core */
#define SMP_CACHE_TEST_WORDS	1024	/* words per cache-test buffer (4 KiB) */
#define SMP_CACHE_TEST_PASSES	512	/* timed passes per buffer */
#define SMP_CACHE_MIN_SPEEDUP	3	/* uncached loop must be >= 3x slower */
#define SMP_IND_FIRST_ROW	2	/* beside the Ethernet indicators, in */
#define SMP_IND_FIRST_COL	2	/* the grid's free third column */

/* Its stack: smp_h3.c / smp_h616.c start the core at stack + size - 0x400
 * and the core is the only user, so ordinary cached memory is right. */
static uint32_t smp_task_stack[SMP_TASK_STACK_SIZE / sizeof(uint32_t)]
	__attribute__((aligned(64)));

/* The cache test's two buffers, same size and alignment: a write-back
 * .bss array vs one in the "UNCACHED" section (mmu_h3.c / mmu_h616.c
 * map 0x41000000 Normal Non-cacheable). */
static volatile uint32_t smp_cache_buf[SMP_CACHE_TEST_WORDS]
	__attribute__((aligned(64)));
static volatile uint32_t smp_cache_buf_nc[SMP_CACHE_TEST_WORDS]
	__attribute__((section("UNCACHED"), aligned(64)));

/* The released core's report, in one cache line: written by core 1, read by
 * core 0. */
static struct {
	volatile uint32_t core_id;	/* MPIDR[1:0], as the task reads it */
	volatile bool alive;		/* the task runs */
	volatile bool stack_ok;		/* its stack reads back */
	volatile bool fpu_ok;		/* floating-point arithmetic works */
	volatile bool cache_enabled;	/* cached reads faster than uncached */
	volatile bool mmio_ok;		/* MMIO read via uart_tx_ready() */
	volatile uint32_t checksum;	/* result of the bounded computation */
	volatile uint32_t beats;	/* one per SMP_HEARTBEAT_MS */
	volatile uint64_t beat_msec;	/* time of the last beat */
	volatile uint64_t cache_wb_ticks;	/* cached read loop, in ticks */
	volatile uint64_t cache_nc_ticks;	/* uncached read loop, in ticks */
} smp_secondary __attribute__((aligned(64)));

static bool smp_core_up;		/* core 0's verdict */
static bool smp_beating;		/* heartbeat moved at the last refresh */
static uint32_t smp_last_beats;

static void smp_secondary_task(void)
{
	uint32_t stack_check[SMP_STACK_CHECK_WORDS];
	bool stack_ok = true;
	bool fpu_ok = false;
	bool cache_enabled = false;
	bool mmio_ok = false;
	uint32_t checksum = 1;
	uint64_t wb_ticks, nc_ticks;
	uint64_t next_beat;

	smp_secondary.core_id = smp_get_core_id();

	for (unsigned int i = 0; i < SMP_STACK_CHECK_WORDS; i++)
		stack_check[i] = 0x5a5a0000u + i;
	for (unsigned int i = 0; i < SMP_STACK_CHECK_WORDS; i++)
		if (stack_check[i] != 0x5a5a0000u + i)
			stack_ok = false;

	/* Bounded, and the array is its input, so the stack writes survive. */
	for (uint32_t i = 0; i < SMP_WORK_ITERATIONS; i++)
		checksum = checksum * 31 + i +
			stack_check[i % SMP_STACK_CHECK_WORDS];

	/* FPU test: volatile operands force a runtime FPU multiply (no folding). */
	{
		volatile float a = 1.5f, b = 2.5f;
		float result = a * b;
		fpu_ok = (result == 3.75f);
	}

	/* Cache test: the same read loop over a write-back buffer and an
	 * UNCACHED-section buffer. Caches on: L1 hits vs a DRAM trip per
	 * read; off: both sides are DRAM reads and come out equal. The
	 * ratio cancels row-buffer speedups, which slow both alike. */
	{
		uint32_t sum_wb = 0, sum_nc = 0;
		uint64_t t0, t1, t2;

		for (int i = 0; i < SMP_CACHE_TEST_WORDS; i++) {
			smp_cache_buf[i] = i * 11 + 37;
			smp_cache_buf_nc[i] = i * 11 + 37;
		}
		for (int i = 0; i < SMP_CACHE_TEST_WORDS; i++)
			sum_wb += smp_cache_buf[i];	/* warm L1, untimed */
		t0 = sys_get_tick();
		for (int p = 0; p < SMP_CACHE_TEST_PASSES; p++)
			for (int i = 0; i < SMP_CACHE_TEST_WORDS; i++)
				sum_wb += smp_cache_buf[i];
		t1 = sys_get_tick();
		for (int p = 0; p < SMP_CACHE_TEST_PASSES; p++)
			for (int i = 0; i < SMP_CACHE_TEST_WORDS; i++)
				sum_nc += smp_cache_buf_nc[i];
		t2 = sys_get_tick();
		checksum ^= sum_wb ^ sum_nc;
		wb_ticks = t1 - t0;
		nc_ticks = t2 - t1;
		cache_enabled = nc_ticks >= wb_ticks * SMP_CACHE_MIN_SPEEDUP;
	}

	/* MMIO test: uart_tx_ready() reads the UART's USR register (MMIO). */
	mmio_ok = (uart_tx_ready(0) != 0);

	smp_secondary.checksum = checksum;
	smp_secondary.stack_ok = stack_ok;
	smp_secondary.fpu_ok = fpu_ok;
	smp_secondary.cache_enabled = cache_enabled;
	smp_secondary.cache_wb_ticks = wb_ticks;
	smp_secondary.cache_nc_ticks = nc_ticks;
	smp_secondary.mmio_ok = mmio_ok;
	smp_secondary.beat_msec = sys_get_msec();
	smp_secondary.beats = 1;
	dmb();				/* those fields precede "alive" */
	smp_secondary.alive = true;

	next_beat = sys_get_usec() + (uint64_t)SMP_HEARTBEAT_MS * 1000;
	for (;;) {
		uint64_t now = sys_get_usec();

		if (now < next_beat)
			continue;
		smp_secondary.beat_msec = now / 1000;
		smp_secondary.beats++;
		next_beat += (uint64_t)SMP_HEARTBEAT_MS * 1000;
	}
}

/* Does a second core come up and run a task? */
static void cpu_test(void)
{
	const uint64_t deadline = sys_get_msec() + SMP_BOOT_TIMEOUT_MS;
	const char *verdict;
	uint32_t core_id;
	bool stack_ok, fpu_ok, cache_enabled, mmio_ok;

	printf("[%8llu ms] CPU: releasing core %d\n",
	       (unsigned long long)sys_get_msec(), SMP_SECONDARY_CPUID);
	fflush(stdout);

	smp_start_secondary_core(SMP_SECONDARY_CPUID, smp_secondary_task,
	                         smp_task_stack, SMP_TASK_STACK_SIZE);

	/* Pump the cooperative stacks while the core comes up: boot.S and
	 * smp.c print the released core's markers in this window. */
	while (!smp_secondary.alive && sys_get_msec() < deadline)
		pump_ms(PUMP_SLICE_MS);

	smp_core_up = smp_secondary.alive;
	dmb();				/* "alive" precedes the fields below */
	core_id = smp_secondary.core_id;
	stack_ok = smp_secondary.stack_ok;
	fpu_ok = smp_secondary.fpu_ok;
	cache_enabled = smp_secondary.cache_enabled;
	mmio_ok = smp_secondary.mmio_ok;

	if (!smp_core_up)
		verdict = "FAIL, the core never reported its task";
	else if (core_id != SMP_SECONDARY_CPUID)
		verdict = "FAIL, the task runs on the wrong core";
	else if (!stack_ok)
		verdict = "FAIL, the task's stack is broken";
	else if (!fpu_ok)
		verdict = "FAIL, FPU arithmetic incorrect";
	else if (!cache_enabled)
		verdict = "FAIL, D-cache not enabled";
	else if (!mmio_ok)
		verdict = "FAIL, MMIO access failed";
	else
		verdict = "PASS";

	printf("[%8llu ms] CPU test: %s (core id %u, stack %s, FPU %s,"
	       " cache %s (%llu wb / %llu nc ticks), MMIO %s, checksum"
	       " 0x%08x, %lu beat(s), last beat at %llu ms)\n",
	       (unsigned long long)sys_get_msec(), verdict, (unsigned)core_id,
	       stack_ok ? "ok" : "broken", fpu_ok ? "ok" : "fail",
	       cache_enabled ? "enabled" : "disabled",
	       (unsigned long long)smp_secondary.cache_wb_ticks,
	       (unsigned long long)smp_secondary.cache_nc_ticks,
	       mmio_ok ? "ok" : "fail",
	       (unsigned)smp_secondary.checksum,
	       (unsigned long)smp_secondary.beats,
	       (unsigned long long)smp_secondary.beat_msec);
	fflush(stdout);
}

/* --------------------------------------------------------------------- MMC
 *
 * fs_init() (fs.c) initializes the SD controller and registers the FAT
 * volume "/sd"; its non-zero return is the disk layer reporting that no
 * card came up, so an empty slot ends here with a verdict instead of a
 * wait. With a card the root directory is listed; a card without a FAT
 * filesystem fails f_opendir() and is reported with the FatFs error.
 */
static void mmc_test(void)
{
	FILINFO fno;
	DIR dir;
	FRESULT res;
	int status;
	unsigned int entries = 0;

	printf("[%8llu ms] MMC: initializing the SD controller\n",
	       (unsigned long long)sys_get_msec());
	fflush(stdout);

	status = fs_init();
	if (status != 0) {
		printf("[%8llu ms] MMC test: NO CARD, disk status 0x%02x\n",
		       (unsigned long long)sys_get_msec(), status);
		fflush(stdout);
		return;
	}

	res = f_opendir(&dir, "/sd");
	if (res != FR_OK) {
		printf("[%8llu ms] MMC test: FAIL, cannot open /sd, FatFs"
		       " error %d%s\n", (unsigned long long)sys_get_msec(),
		       (int)res,
		       res == FR_NO_FILESYSTEM ? " (no FAT filesystem)" : "");
		fflush(stdout);
		return;
	}

	for (;;) {
		res = f_readdir(&dir, &fno);
		if (res != FR_OK || fno.fname[0] == 0)
			break;
		if (fno.fattrib & AM_DIR)
			printf("[%8llu ms] MMC: /sd/%s <DIR>\n",
			       (unsigned long long)sys_get_msec(), fno.fname);
		else
			printf("[%8llu ms] MMC: /sd/%s %lu bytes\n",
			       (unsigned long long)sys_get_msec(), fno.fname,
			       (unsigned long)fno.fsize);
		entries++;
	}
	f_closedir(&dir);

	printf("[%8llu ms] MMC test: PASS, %u entry(ies) in /sd\n",
	       (unsigned long long)sys_get_msec(), entries);
	fflush(stdout);
}

/* ----------------------------------------------------------------- FORMAT
 *
 * f_mkfs() and f_fdisk() are enabled (FF_USE_MKFS, FF_MULTI_PARTITION). Both
 * need the physical drive to answer GET_SECTOR_COUNT and CTRL_SYNC; f_mkfs
 * also asks GET_BLOCK_SIZE (it falls back to 1 if that fails). This issues
 * those read-only ioctls on every drive that has a medium, so a card holding
 * data is never written to.
 */
static void format_prereq_test(void)
{
	unsigned int present = 0, failed = 0;

	for (BYTE pdrv = 0; pdrv < FF_VOLUMES; pdrv++) {
		DWORD sectors = 0, blk = 0;
		DRESULT r;

		if (disk_status(pdrv) & STA_NOINIT)
			continue;		/* no medium behind this drive */
		present++;

		r = disk_ioctl(pdrv, GET_SECTOR_COUNT, &sectors);
		if (r != RES_OK || !sectors)
			failed++;
		if (disk_ioctl(pdrv, GET_BLOCK_SIZE, &blk) != RES_OK)
			blk = 0;		/* f_mkfs tolerates this */
		if (disk_ioctl(pdrv, CTRL_SYNC, 0) != RES_OK)
			failed++;

		printf("[%8llu ms] FORMAT: drive %d: %lu sector(s), erase block"
		       " %lu\n", (unsigned long long)sys_get_msec(),
		       pdrv, (unsigned long)sectors, (unsigned long)blk);
	}

	if (!present)
		printf("[%8llu ms] FORMAT test: SKIP, no storage device"
		       " present\n", (unsigned long long)sys_get_msec());
	else if (failed)
		printf("[%8llu ms] FORMAT test: FAIL, %u drive(s) did not"
		       " answer the ioctls\n", (unsigned long long)sys_get_msec(),
		       failed);
	else
		printf("[%8llu ms] FORMAT test: PASS, %u drive(s) meet the"
		       " f_mkfs/f_fdisk prerequisites\n",
		       (unsigned long long)sys_get_msec(), present);
	fflush(stdout);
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
 * Indicator boxes under the beep box: the framework has no font, so a box's
 * colour is its state. A group is `columns` boxes wide and anchored at
 * (first_col, first_row), filled left to right, top down. The cell size keeps
 * four rows above the timeline bar of the panel.
 */
static void draw_indicator_grid(int first_row, int first_col, int columns,
				const bool *on, const uint32_t *color,
				int count)
{
	int panel_width = screen_width / PANEL_DIVISOR;
	int panel_x = screen_width - panel_width;
	int cell = panel_width / 6, gap = panel_width / 16;
	int grid_x = panel_x + panel_width / 8;
	int grid_y = screen_height / 8 + panel_width / 4 + gap;

	for (int i = 0; i < count; i++) {
		int x = grid_x + (first_col + i % columns) * (cell + gap);
		int y = grid_y + (first_row + i / columns) * (cell + gap);

		draw_rect(x, y, cell, cell, 4, COLOR_WHITE);
		fill_rect(x + 4, y + 4, cell - 8, cell - 8,
			  on[i] ? color[i] : COLOR_BLACK);
	}
}

/*
 * USB indicators, the first two rows:
 *
 *   enumeration   green: the keyboard completed enumeration, red: a device
 *                          on a host port failed to enumerate
 *   keyboard      cyan:  a keyboard is mounted and reports
 *   key           yellow: a key is currently held down
 *   caps lock     magenta: the test drives the keyboard's Caps Lock LED
 */
static void draw_usb_indicators(void)
{
	bool keyboard = usb_kbd_hcd != 0;
	bool caps = (usb_kbd_leds & KEYBOARD_LED_CAPSLOCK) != 0;
	const bool on[4] = { usb_devices_failed || keyboard, keyboard,
		usb_kbd_key_down, caps };
	const uint32_t color[4] = {
		usb_devices_failed ? COLOR_RED :
			(keyboard ? COLOR_GREEN : COLOR_BLACK),
		keyboard ? COLOR_CYAN : COLOR_BLACK,
		usb_kbd_key_down ? COLOR_YELLOW : COLOR_BLACK,
		caps ? COLOR_MAGENTA : COLOR_BLACK,
	};

	draw_indicator_grid(0, 0, IND_GRID_COLUMNS, on, color, 4);
}

/*
 * Ethernet indicators, the rows below the USB ones:
 *
 *   link      green:   the PHY reports a link
 *   DHCP      yellow:  a lease is being negotiated
 *   address   magenta: an address configured by DHCP
 *   failure   red:     no address, or lwIP's link-local fallback
 */
static void draw_network_indicators(void)
{
#if AWBM_BOARD_HAS_EMAC
	const bool on[4] = { net_link_up, net_dhcp_running,
		net_has_addr && !net_link_local,
		net_dhcp_failed || net_link_local };
	const uint32_t color[4] = { COLOR_GREEN, COLOR_YELLOW, COLOR_MAGENTA,
		COLOR_RED };

	draw_indicator_grid(NET_IND_FIRST_ROW, 0, IND_GRID_COLUMNS, on, color,
			    4);
#endif
}

/*
 * CPU indicators, the column beside the Ethernet grid:
 *
 *   core up   green:  core 1 runs its task
 *   beating   yellow: its heartbeat advanced since the last refresh
 */
static void draw_smp_indicators(void)
{
	const uint32_t beats = smp_secondary.beats;
	const bool on[2] = { smp_core_up, smp_beating };
	const uint32_t color[2] = { COLOR_GREEN, COLOR_YELLOW };

	smp_beating = beats != smp_last_beats;
	smp_last_beats = beats;
	draw_indicator_grid(SMP_IND_FIRST_ROW, SMP_IND_FIRST_COL, 1, on, color,
			    2);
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
	draw_usb_indicators();
	draw_network_indicators();
	draw_smp_indicators();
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
	uart_print(" UART, display test pattern, beep, USB, Ethernet, CPU,"
		   " MMC\n");
	uart_print("----------------------------------------------\n");
	printf("Built on %s %s\n", __DATE__, __TIME__);
	printf("Heap: %lu KiB free\n", (unsigned long)sys_mem_free() / 1024);
	printf("Display: %dx%d, %s output\n", screen_width, screen_height,
	       display_is_digital ? "digital (HDMI)" : "analog (CVBS)");
	printf("Audio: %d Hz square wave, amplitude %d, %d ms on, %d ms off",
	       BEEP_FREQUENCY_HZ, AUDIO_AMPLITUDE, BEEP_DURATION_MS,
	       BEEP_PAUSE_MS);
	printf(", HDMI audio %s\n", audio_hdmi_enabled ? "on" : "off");
	printf("USB: %d host port(s), keyboard test on the port with the "
	       "board's USB-A socket\n", AWBM_BOARD_USB_HOST_PORTS);
	printf("USB screen indicators: enumeration, keyboard, key, caps lock; "
	       "type to test them\n");
	/* BOARD-SPECIFIC (board.h AWBM_BOARD_HAS_EMAC): not every board has a
	 * PHY behind its EMAC, and the ones that have one may have no cable. */
#if AWBM_BOARD_HAS_EMAC
	printf("Ethernet: lwIP interface \"en\", DHCP client, link and DHCP "
	       "indicators on the screen\n");
#else
	printf("Ethernet: this board has no Ethernet port, the test is "
	       "skipped\n");
#endif
	printf("CPU: core %d runs a task of its own, screen indicators: core"
	       " up, beating\n", SMP_SECONDARY_CPUID);
	printf("MMC: FAT volume \"/sd\" on the SD socket, the test lists its"
	       " root directory\n");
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

	/* Does the USB host stack bring the keyboard up? */
	usb_host_test();

	/* Does the Ethernet port get a link and a DHCP address? */
	network_test();

	/* Can a second core run a task? The released core prints its own boot
	 * markers (boot.S, smp.c), so it comes up while core 0 only pumps. */
	cpu_test();

	/* Does the SD controller see a card, and can its files be listed? */
	mmc_test();

	/* Do the drives answer the ioctls f_mkfs()/f_fdisk() need? Read-only. */
	format_prereq_test();

	/*
	 * Beep forever; the status panel is refreshed at about 10 Hz, and
	 * the 2.5 s cycle is walked in slices, because the USB host stack and
	 * lwIP only advance while their task functions run. Pumping them also
	 * keeps the DHCP lease alive and picks up a cable plugged later.
	 */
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
			printf("[%8llu ms] USB: %lu report(s),"
			       " %lu key press(es), last key 0x%02x,"
			       " LEDs 0x%02x, keyboard %s\n",
			       (unsigned long long)sys_get_msec(),
			       (unsigned long)usb_kbd_reports,
			       (unsigned long)usb_kbd_keys,
			       (unsigned)usb_kbd_keycode,
			       (unsigned)usb_kbd_leds,
			       usb_kbd_hcd ? "mounted" : "absent");
			net_dump_status();
			printf("[%8llu ms] CPU%d: %lu beat(s), last beat at"
			       " %llu ms, core id %u\n",
			       (unsigned long long)sys_get_msec(),
			       SMP_SECONDARY_CPUID,
			       (unsigned long)smp_secondary.beats,
			       (unsigned long long)smp_secondary.beat_msec,
			       (unsigned)smp_secondary.core_id);
			if (last_cycles == 1)
				usb_dump_status();
			fflush(stdout);
		}

		/* A tenth of a cycle, sliced so the cooperative stacks run. */
		pump_ms(BEEP_PERIOD_MS / 10);
	}
}


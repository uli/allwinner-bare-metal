#include <stddef.h>
#include <stdint.h>
#include "ccu.h"
#include "board.h"  // BOARD-SPECIFIC: console UART pins, clock and baud rate
#include "interrupts.h"
#include "ports.h"
#include "uart.h"
#include "util.h"

// Set up a UART (serial port)
void uart_init(int n)
{
  if (n == 0) {
    // Configure port
#ifdef AWBM_PLATFORM_h3
    // UART0: PA4 = TX, PA5 = RX, mux 2
    set_pin_mode(PORTA, 4, 2);
    set_pin_mode(PORTA, 5, 2);
#elif defined(AWBM_PLATFORM_h616)
    // BOARD-SPECIFIC (board.h): the console pins of the board. On the
    // OrangePi Zero2 uart0 is on PH0 = TX and PH1 = RX, function select 2,
    // which is what the dts's "stdout-path = serial0:115200n8" uses.
    set_pin_mode(AWBM_BOARD_UART_TX_PORT, AWBM_BOARD_UART_TX_PIN,
                 AWBM_BOARD_UART_PIN_MUX);
    set_pin_mode(AWBM_BOARD_UART_RX_PORT, AWBM_BOARD_UART_RX_PIN,
                 AWBM_BOARD_UART_PIN_MUX);
#if AWBM_BOARD_UART_RX_PULL_UP
    set_pin_pull(AWBM_BOARD_UART_RX_PORT, AWBM_BOARD_UART_RX_PIN, PIO_PULL_UP);
#endif
#else
#error unknown platform
#endif
  }

  // Enable clock
  if (n < 4) {
#ifdef AWBM_PLATFORM_h3
    BUS_CLK_GATING3 |= BIT(16 + n);
    BUS_SOFT_RST4 |= BIT(16 + n);
#elif defined(AWBM_PLATFORM_h616)
    UART_BGR_REG |= BIT(16 + n) | BIT(n);
#else
#error unknown platform
#endif
  } else {
    // XXX: S_UART?
  }

  // Configure baud rate
  // BOARD-SPECIFIC (board.h): the divisor follows the board's console UART
  // clock and the wanted baud rate. On the H616 the UART0 peripheral clock
  // is the 24 MHz oscillator (its clock mux is left at the reset default),
  // on the H3 it is APB2, also 24 MHz.
#ifdef AWBM_PLATFORM_h616
  const uint32_t divisor = AWBM_BOARD_UART_DIVISOR;
#else
  const uint32_t divisor = 13;
#endif
  UART_LCR(n) = (1 << 7) | 3;
  UART_DLL(n) = divisor;
  UART_LCR(n) = 3;

  // Enable FIFO
  UART_FCR(n) = 0x00000001;

#if defined(GDBSTUB) && !defined(JAILHOUSE)
  if (n == 0) {
    // signal UART0 interrupt as FIQ for the GDB stub
    irq_enable_fiq(32);
    UART_IER(n) |= BIT(0);
  }
#endif
}

// These functions are used when the stack protector has been triggered
// already.
#pragma GCC push_options
#pragma GCC optimize "-fno-stack-protector"

// UART is ready to receive data to transmit?
unsigned char uart_tx_ready(int n)
{
  return (UART_USR(n) & 2);
}

// UART has received data?
unsigned char uart_rx_ready(int n)
{
  return (UART_LSR(n) & 1);
}

// Push one byte to the UART port (blocking until ready to transmit)
void uart_write_byte(int n, char byte)
{
  // Wait for UART transmit FIFO to be not full.
  while (!uart_tx_ready(n))
    ;
  UART_THR(n) = byte;
}

void uart_putc(char byte)
{
  uart_write_byte(0, byte);
}

char uart_read_byte(int n)
{
  while (!uart_rx_ready(n))
    ;
  return UART_RBR(n);
}

char uart_getc(void)
{
  return uart_read_byte(0);
}

// Write a zero terminated string to the UART
void uart_print(const char *str)
{
  while (*str) {
    uart_putc(*str);
    str++;
  }
}

// Print a char to the UART as ASCII HEX
void uart_print_uint8(unsigned char number)
{
  unsigned char chars[] = "0123456789ABCDEF";
  uart_putc(chars[(number >> 4) & 0xF]);
  uart_putc(chars[(number >> 0) & 0xF]);
}

// Print a uint32 to the UART as ASCII HEX
void uart_print_uint32(uint32_t number)
{
  unsigned char chars[] = "0123456789ABCDEF";
  uart_putc(chars[(number >> 28) & 0xF]);
  uart_putc(chars[(number >> 24) & 0xF]);
  uart_putc(chars[(number >> 20) & 0xF]);
  uart_putc(chars[(number >> 16) & 0xF]);
  uart_putc(chars[(number >> 12) & 0xF]);
  uart_putc(chars[(number >> 8) & 0xF]);
  uart_putc(chars[(number >> 4) & 0xF]);
  uart_putc(chars[(number >> 0) & 0xF]);
}

#pragma GCC pop_options

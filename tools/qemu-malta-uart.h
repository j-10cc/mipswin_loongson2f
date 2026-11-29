#ifndef LOONGSON_QEMU_MALTA_UART_H
#define LOONGSON_QEMU_MALTA_UART_H

#include <stdint.h>

#ifdef QEMU_FULOONG
#define ARC_UART_BASE 0xbfd003f8u
#define ARC_UART_LSR 5
#else
#define ARC_UART_BASE 0xbf000900u
#define ARC_UART_LSR (5 << 3)
#endif

static inline int qemu_malta_uart_input_ready(void)
{
    return (*(volatile uint8_t *)(uintptr_t)(ARC_UART_BASE + ARC_UART_LSR) & 1u) != 0;
}

static inline uint8_t qemu_malta_uart_read_byte(void)
{
    return *(volatile uint8_t *)(uintptr_t)ARC_UART_BASE;
}

static inline uint32_t qemu_malta_uart_write(const void *buffer, uint32_t length)
{
    volatile uint8_t *const uart = (volatile uint8_t *)(uintptr_t)ARC_UART_BASE;
    const uint8_t *bytes = buffer;
    enum { LSR = ARC_UART_LSR, TRANSMIT_READY = 0x20, POLL_LIMIT = 100000 };

    for (uint32_t i = 0; i < length; ++i) {
        unsigned int polls = POLL_LIMIT;

        while (!(uart[LSR] & TRANSMIT_READY)) {
            if (--polls == 0)
                return i;
        }
        uart[0] = bytes[i];
    }
    return length;
}

#endif

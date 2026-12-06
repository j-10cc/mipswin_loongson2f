#include "pmon-keyboard.h"
#include "file.h"

/* The verified PMON profile uses translated Set 1 (i8042 command byte 0x65). */
static const uint8_t unshifted[0x3a] = {
    [0x01] = 27, [0x02] = '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', 8, '\t',
    [0x10] = 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\r',
    [0x1e] = 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`',
    [0x2b] = '\\', 'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/',
    [0x39] = ' ',
};

static const uint8_t shifted[0x3a] = {
    [0x02] = '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+',
    [0x10] = 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}',
    [0x1e] = 'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~',
    [0x2b] = '|', 'Z', 'X', 'C', 'V', 'B', 'N', 'M', '<', '>', '?',
};

static struct pmon_keyboard_report report;
static uint32_t window_start;
static uint8_t pending, skip, modifiers;

static uint8_t inb(uint32_t port)
{
    return *(const volatile uint8_t *)(uintptr_t)(0xbfd00000u + port);
}

static uint32_t clock_count(void)
{
    uint32_t count;
    __asm__ volatile("mfc0 %0,$9\n\tnop\n\tnop" : "=r"(count) :: "memory");
    return count;
}

__attribute__((section(".text.early"))) int pmon_keyboard_start(void)
{
    pending = skip = modifiers = 0;
    report = (struct pmon_keyboard_report){0};
    uint32_t status;
    __asm__ volatile("mfc0 %0,$12\n\tnop\n\tnop" : "=r"(status));
    if (status & 1u || inb(0x64) == 0xffu)
        return 0;
    window_start = clock_count();
    return 1;
}

static uint8_t translate(uint8_t byte)
{
    if (skip) {
        --skip;
        return 0;
    }
    if (byte == 0xe0 || byte == 0xe1) {
        skip = byte == 0xe0 ? 1 : 5;
        return 0;
    }

    const uint8_t scan = byte & 0x7f;
    if (scan == 0x2a || scan == 0x36) {
        const uint8_t bit = scan == 0x2a ? 1 : 2;
        if (byte & 0x80)
            modifiers &= (uint8_t)~bit;
        else
            modifiers |= bit;
        return 0;
    }
    if ((byte & 0x80) || scan >= sizeof(unshifted))
        return 0;
    return modifiers && shifted[scan] ? shifted[scan] : unshifted[scan];
}

int32_t pmon_keyboard_status(uint32_t fd)
{
    if (fd != 0)
        return ARC_EBADF;

    for (unsigned i = 0; i < 8 && !pending; ++i) {
        const uint8_t status = inb(0x64);
        if ((status & 0x21u) != 1u) /* No keyboard byte. Leave AUX output alone. */
            break;
        const uint8_t byte = inb(0x60);
        ++report.raw_count;
        report.scan_tail = (report.scan_tail << 8) | byte;
        if (status & 0xc0u) {
            skip = modifiers = 0;
            continue;
        }
        pending = translate(byte);
    }
    return pending ? ARC_SUCCESS : ARC_EAGAIN;
}

int32_t pmon_keyboard_read(uint32_t fd, void *buffer, uint32_t length, uint32_t *read)
{
    if (!read)
        return ARC_EINVAL;
    *read = 0;
    if (fd != 0)
        return ARC_EBADF;
    if (!length)
        return ARC_SUCCESS;
    if (!buffer)
        return ARC_EINVAL;

    uint32_t previous = window_start;
    for (uint32_t polls = 0; pmon_keyboard_status(0) != ARC_SUCCESS; ++polls) {
        const uint32_t count = clock_count();
        if (count - window_start >= 0xc0000000u)
            return ARC_EIO;
        if ((polls & 0xffffu) == 0xffffu) {
            if (count == previous)
                return ARC_EIO;
            previous = count;
        }
    }

    uint8_t *bytes = buffer;
    do {
        bytes[*read] = pending;
        ++*read;
        ++report.delivered;
        report.ascii_tail = (report.ascii_tail << 8) | pending;
        pending = 0;
    } while (*read < length && pmon_keyboard_status(0) == ARC_SUCCESS);
    return ARC_SUCCESS;
}

struct pmon_keyboard_report pmon_keyboard_result(void)
{
    return report;
}

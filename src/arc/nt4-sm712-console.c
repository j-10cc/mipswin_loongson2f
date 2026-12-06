/* Isolated SM712/ARC text console for Windows NT 4.0 MIPS on Yeeloong 8089B (NT4-8089B.ELF).
 * Keeps arc/pmon-text-console.c and arc/pmon-sm712-console.c (NT 3.51) 100% untouched.
 *
 * Key NT 4.0 protections:
 *   1. ORIGIN_Y = 56 (56 + 64*8 = 568 <= 600), keeping ARC/HAL/BSOD text strictly below the
 *      52-scanline M0_DIAG hardware black-box banner (y = 0..51).
 *   2. On display reclaim during a latched diagnostic/bugcheck (M0_DIAG->freeze_latched != 0),
 *      re-asserts SM712 1024x600x16bpp VPR via unmapped KSEG1 MMIO (0xb440c000) without calling
 *      into KSEG2 (VIDEOPRT.SYS / SM712.SYS) and clears only y = 52..599 so the top banner and
 *      the full NT BSOD coexist cleanly on screen.
 */
#include "pmon-console.h"
#include "pmon-m0-diag.h"
#include "../probe/handoff/sm712_board.h"

#define NT4_CON_TEXT __attribute__((section(".pde.text")))

enum {
    TEXT_COLS = 128,
    TEXT_ROWS = 64,
    CELL_W    = 6,
    CELL_H    = 8,
    ORIGIN_X  = 32,
    ORIGIN_Y  = 56,
    STRIDE    = 2048
};

_Static_assert(ORIGIN_X + TEXT_COLS * CELL_W <= 1024, "text width");
_Static_assert(ORIGIN_Y + TEXT_ROWS * CELL_H <= 600, "text height");

static const uint8_t glyphs[95][7] = {
    ['!' - 32] = {4, 4, 4, 4, 4, 0, 4}, ['"' - 32] = {10, 10, 10},
    ['#' - 32] = {10, 31, 10, 10, 31, 10}, ['$' - 32] = {4, 15, 20, 14, 5, 30, 4},
    ['%' - 32] = {25, 25, 2, 4, 8, 19, 19}, ['&' - 32] = {12, 18, 20, 8, 21, 18, 13},
    ['\'' - 32] = {4, 4, 8}, ['(' - 32] = {2, 4, 8, 8, 8, 4, 2},
    [')' - 32] = {8, 4, 2, 2, 2, 4, 8}, ['*' - 32] = {0, 21, 14, 31, 14, 21},
    ['+' - 32] = {0, 4, 4, 31, 4, 4}, [',' - 32] = {0, 0, 0, 0, 0, 4, 8},
    ['-' - 32] = {0, 0, 0, 31}, ['.' - 32] = {0, 0, 0, 0, 0, 0, 4},
    ['/' - 32] = {1, 2, 2, 4, 8, 8, 16},
    ['0' - 32] = {14, 17, 19, 21, 25, 17, 14}, ['1' - 32] = {4, 12, 4, 4, 4, 4, 14},
    ['2' - 32] = {14, 17, 1, 2, 4, 8, 31}, ['3' - 32] = {30, 1, 1, 14, 1, 1, 30},
    ['4' - 32] = {2, 6, 10, 18, 31, 2, 2}, ['5' - 32] = {31, 16, 16, 30, 1, 1, 30},
    ['6' - 32] = {14, 16, 16, 30, 17, 17, 14}, ['7' - 32] = {31, 1, 2, 4, 8, 8, 8},
    ['8' - 32] = {14, 17, 17, 14, 17, 17, 14}, ['9' - 32] = {14, 17, 17, 15, 1, 1, 14},
    [':' - 32] = {0, 4, 4, 0, 4, 4}, [';' - 32] = {0, 4, 4, 0, 0, 4, 8},
    ['<' - 32] = {2, 4, 8, 16, 8, 4, 2}, ['=' - 32] = {0, 0, 31, 0, 31},
    ['>' - 32] = {8, 4, 2, 1, 2, 4, 8}, ['?' - 32] = {14, 17, 1, 2, 4, 0, 4},
    ['@' - 32] = {14, 17, 23, 21, 23, 16, 14},
    ['A' - 32] = {14, 17, 17, 31, 17, 17, 17}, ['B' - 32] = {30, 17, 17, 30, 17, 17, 30},
    ['C' - 32] = {14, 17, 16, 16, 16, 17, 14}, ['D' - 32] = {30, 17, 17, 17, 17, 17, 30},
    ['E' - 32] = {31, 16, 16, 30, 16, 16, 31}, ['F' - 32] = {31, 16, 16, 30, 16, 16, 16},
    ['G' - 32] = {14, 17, 16, 23, 17, 17, 15}, ['H' - 32] = {17, 17, 17, 31, 17, 17, 17},
    ['I' - 32] = {14, 4, 4, 4, 4, 4, 14}, ['J' - 32] = {7, 2, 2, 2, 2, 18, 12},
    ['K' - 32] = {17, 18, 20, 24, 20, 18, 17}, ['L' - 32] = {16, 16, 16, 16, 16, 16, 31},
    ['M' - 32] = {17, 27, 21, 21, 17, 17, 17}, ['N' - 32] = {17, 25, 21, 19, 17, 17, 17},
    ['O' - 32] = {14, 17, 17, 17, 17, 17, 14}, ['P' - 32] = {30, 17, 17, 30, 16, 16, 16},
    ['Q' - 32] = {14, 17, 17, 17, 21, 18, 13}, ['R' - 32] = {30, 17, 17, 30, 20, 18, 17},
    ['S' - 32] = {15, 16, 16, 14, 1, 1, 30}, ['T' - 32] = {31, 4, 4, 4, 4, 4, 4},
    ['U' - 32] = {17, 17, 17, 17, 17, 17, 14}, ['V' - 32] = {17, 17, 17, 17, 17, 10, 4},
    ['W' - 32] = {17, 17, 17, 21, 21, 27, 17}, ['X' - 32] = {17, 17, 10, 4, 10, 17, 17},
    ['Y' - 32] = {17, 17, 10, 4, 4, 4, 4}, ['Z' - 32] = {31, 1, 2, 4, 8, 16, 31},
    ['[' - 32] = {14, 8, 8, 8, 8, 8, 14}, ['\\' - 32] = {16, 8, 8, 4, 2, 2, 1},
    [']' - 32] = {14, 2, 2, 2, 2, 2, 14}, ['^' - 32] = {4, 10, 17},
    ['_' - 32] = {0, 0, 0, 0, 0, 0, 31}, ['`' - 32] = {8, 4, 2},
    ['{' - 32] = {6, 8, 8, 16, 8, 8, 6}, ['|' - 32] = {4, 4, 4, 4, 4, 4, 4},
    ['}' - 32] = {12, 2, 2, 1, 2, 2, 12}, ['~' - 32] = {0, 0, 0, 9, 22},
};

typedef uint8_t (*sm712_reset_callback)(uint32_t, uint32_t);

static uint32_t viewport_address;
static unsigned column, row;
static bool wrap_pending;
static unsigned escape_state, parameter_count, parameters[8];
static sm712_reset_callback display_reset;
static enum { DISPLAY_FIRMWARE, DISPLAY_MINIPORT, DISPLAY_RECLAIMING } display_owner;

NT4_CON_TEXT static inline volatile uint16_t *pixel(unsigned x, unsigned y)
{
    return (volatile uint16_t *)(uintptr_t)(viewport_address + y * STRIDE + x * 2u);
}

NT4_CON_TEXT static void clear_row(unsigned r)
{
    for (unsigned y = 0; y < CELL_H; ++y)
        for (unsigned x = 0; x < TEXT_COLS * CELL_W; ++x)
            *pixel(x, r * CELL_H + y) = 0x0010u;
}

NT4_CON_TEXT static __attribute__((noipa)) void pmon_console_begin(uint32_t address)
{
    viewport_address = address;
    column = 0u;
    row = 0u;
    wrap_pending = false;
    for (unsigned r = 0; r < TEXT_ROWS; ++r)
        clear_row(r);
    __asm__ volatile("sync" ::: "memory");
}

NT4_CON_TEXT uint32_t pmon_console_open(uint32_t vector, uint32_t *viewport)
{
    uint32_t prid;
    __asm__ volatile("mfc0 %0,$15\n\tnop\n\tnop" : "=r"(prid));
    if (prid != 0x6303u || vector != 0x800a6f28u)
        return 1u;
    struct sm712_mode mode;
    uint32_t status = sm712_read_mode(&mode);
    if (status)
        return status;
    if (!sm712_matches_pmon_mode(&mode))
        return 7u;
    *viewport = mode.base + ORIGIN_Y * STRIDE + ORIGIN_X * 2u;
    pmon_console_begin(*viewport);
    return 0u;
}

NT4_CON_TEXT static void newline(void)
{
    wrap_pending = false;
    if (row + 1u < TEXT_ROWS) {
        ++row;
        return;
    }
    for (unsigned y = 0; y < (TEXT_ROWS - 1u) * CELL_H; ++y)
        for (unsigned x = 0; x < TEXT_COLS * CELL_W; ++x)
            *pixel(x, y) = *pixel(x, y + CELL_H);
    clear_row(TEXT_ROWS - 1u);
}

NT4_CON_TEXT static void character(unsigned c)
{
    if (wrap_pending) {
        column = 0u;
        newline();
    }
    if (c >= 'a' && c <= 'z')
        c -= 'a' - 'A';
    const uint8_t *g = glyphs[c - 32u];
    for (unsigned y = 0; y < CELL_H; ++y)
        for (unsigned x = 0; x < CELL_W; ++x)
            *pixel(column * CELL_W + x, row * CELL_H + y) =
                (y < 7u && x < 5u && (g[y] & (16u >> x))) ? 0xffffu : 0x0010u;
    if (column + 1u == TEXT_COLS)
        wrap_pending = true;
    else
        ++column;
}

NT4_CON_TEXT static void erase_line(unsigned first, unsigned last)
{
    for (unsigned y = 0; y < CELL_H; ++y)
        for (unsigned x = first * CELL_W; x < (last + 1u) * CELL_W; ++x)
            *pixel(x, row * CELL_H + y) = 0x0010u;
}

NT4_CON_TEXT static void csi(unsigned final)
{
    unsigned first = parameters[0], second = parameters[1];
    if (final == 'H' || final == 'f') {
        row = first ? first - 1u : 0u;
        column = second ? second - 1u : 0u;
        if (row >= TEXT_ROWS)
            row = TEXT_ROWS - 1u;
        if (column >= TEXT_COLS)
            column = TEXT_COLS - 1u;
        wrap_pending = false;
    } else if (final == 'K') {
        erase_line(first == 0u ? column : 0u, first == 1u ? column : TEXT_COLS - 1u);
    } else if (final == 'J') {
        if (first == 2u) {
            for (unsigned r = 0; r < TEXT_ROWS; ++r)
                clear_row(r);
        } else if (first == 0u) {
            erase_line(column, TEXT_COLS - 1u);
            for (unsigned r = row + 1u; r < TEXT_ROWS; ++r)
                clear_row(r);
        } else if (first == 1u) {
            for (unsigned r = 0; r < row; ++r)
                clear_row(r);
            erase_line(0u, column);
        }
    }
}

NT4_CON_TEXT static uint32_t sink(const void *buffer, uint32_t length)
{
    const uint8_t *p = buffer;
    for (uint32_t i = 0; i < length; ++i) {
        unsigned c = p[i];
        if (c == 0x9bu || (escape_state == 1u && c == '[')) {
            escape_state = 2u;
            parameter_count = 0u;
            for (unsigned n = 0; n < 8u; ++n)
                parameters[n] = 0u;
            continue;
        }
        if (c == 0x1bu) {
            escape_state = 1u;
            continue;
        }
        if (escape_state == 1u) {
            escape_state = 0u;
            continue;
        }
        if (escape_state == 2u) {
            if (c >= '0' && c <= '9') {
                unsigned *v = &parameters[parameter_count];
                if (*v < 1000u)
                    *v = *v * 10u + c - '0';
            } else if (c == ';') {
                if (parameter_count < 7u)
                    ++parameter_count;
            } else if (c >= 0x40u && c <= 0x7eu) {
                csi(c);
                escape_state = 0u;
            }
            continue;
        }
        if (c == '\r') {
            column = 0u;
            wrap_pending = false;
        } else if (c == '\n') {
            column = 0u;
            newline();
        } else if (c == '\f') {
            pmon_console_begin(viewport_address);
        } else if (c == '\t') {
            unsigned n = 8u - column % 8u;
            while (n--)
                character(' ');
        } else if (c == '\b') {
            wrap_pending = false;
            if (column)
                --column;
        } else if (c >= 32u && c <= 126u) {
            character(c);
        }
    }
    __asm__ volatile("sync" ::: "memory");
    return length;
}

NT4_CON_TEXT void pmon_text_acquire(sm712_reset_callback reset)
{
    display_reset = reset;
    display_owner = DISPLAY_MINIPORT;
    __asm__ volatile("sync" ::: "memory");
}

NT4_CON_TEXT int32_t pmon_console_write(uint32_t fd, const void *buffer, uint32_t length, uint32_t *written)
{
    if (!written)
        return ARC_EINVAL;
    *written = 0u;
    if (fd != 1u)
        return ARC_EBADF;
    if (!length)
        return ARC_SUCCESS;
    if (!buffer)
        return ARC_EINVAL;

    if (display_owner != DISPLAY_FIRMWARE) {
        if (display_owner == DISPLAY_RECLAIMING)
            return ARC_EIO;
        display_owner = DISPLAY_RECLAIMING;
        const bool diag_active = (M0_DIAG->magic == M0_DIAG_MAGIC && M0_DIAG->freeze_latched != 0u);
        if (diag_active) {
            /* Crash-safe unmapped KSEG1 VPR restore: never call into KSEG2 during a bugcheck. */
            volatile uint32_t *vpr = (volatile uint32_t *)(uintptr_t)0xb440c000u;
            vpr[0]  = 0x00020000u;
            vpr[3]  = 0u;
            vpr[4]  = 0x01020100u;
            vpr[16] = 0u;
            __asm__ volatile("sync" ::: "memory");
        } else {
            if (!display_reset || !display_reset(TEXT_COLS, TEXT_ROWS)) {
                const uint32_t diag_btb = 3u;
                __asm__ volatile("mtc0 %0,$22" :: "r"(diag_btb) : "memory");
                display_owner = DISPLAY_MINIPORT;
                return ARC_EIO;
            }
            const uint32_t diag_btb = 3u;
            __asm__ volatile("mtc0 %0,$22" :: "r"(diag_btb) : "memory");
        }
        escape_state = 0u;
        parameter_count = 0u;
        const uint32_t default_vp = 0xb4000000u + ORIGIN_Y * STRIDE + ORIGIN_X * 2u;
        if (!viewport_address)
            viewport_address = default_vp;
        if (viewport_address == default_vp) {
            volatile uint16_t *frame = (volatile uint16_t *)(uintptr_t)0xb4000000u;
            const unsigned start_px = diag_active ? (52u * 1024u) : 0u;
            for (unsigned i = start_px; i < 600u * 1024u; ++i)
                frame[i] = 0x0010u;
        }
        pmon_console_begin(viewport_address);
        display_owner = DISPLAY_FIRMWARE;
    }

    *written = sink(buffer, length);
    return ARC_SUCCESS;
}

NT4_CON_TEXT const struct arc_display_status *pmon_console_status(uint32_t fd)
{
    static struct arc_display_status status;
    if (fd != 1u)
        return 0;
    status = (struct arc_display_status){column + 1u, row + 1u, TEXT_COLS, TEXT_ROWS, 7u, 1u, 0u, 0u, 0u};
    return &status;
}

NT4_CON_TEXT void pmon_text_query(uint32_t *cols, uint32_t *rows, uint32_t *x, uint32_t *y)
{
    *cols = TEXT_COLS;
    *rows = TEXT_ROWS;
    *x = column;
    *y = row;
}

NT4_CON_TEXT void pmon_text_set(uint32_t x, uint32_t y)
{
    column = x < TEXT_COLS ? x : TEXT_COLS - 1u;
    row = y < TEXT_ROWS ? y : TEXT_ROWS - 1u;
    wrap_pending = false;
}

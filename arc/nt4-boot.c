/* Standalone Bootloader & Kernel/HAL Patcher for NT 4.0 MIPS on 8089B (NT4-8089B.ELF).
 *   Mode 1 (OS / Phase 2 GUI Setup / Desktop): UP NTOSKRNL.EXE (ts=0x32559b0a) + HAL8089B.DLL
 *   Mode 2 (Text Setup):                       MP NTKRNLMP.EXE (ts=0x32559b0a) + HAL8089B.DLL
 *
 * IMPORTANT: Unlike NT 3.51, NT 4.0 GDI & FRAMEBUF.DLL run inside WIN32K.SYS in kernel mode.
 * nt4_ensure_sm712_display() ONLY ensures the Services\sm712 registry key points to NT 4.0's
 * native System32\framebuf.dll and NEVER overwrites framebuf.dll with an NT 3.51 binary!
 */
#include "pmon-native.h"
#include "pmon-console.h"
#include "arc.h"
#include "fat.h"
#include "file.h"
#include "qemu-ide.h"
#include "../probe/handoff/pmon_handoff.h"
#include "pmon-m0-diag.h"
#include "nt4-kernel-offsets-generated.h"

#define PMON_SAFE_NOP 0x00200825u
#define NT4_BOOT_TEXT __attribute__((section(".pde.text")))

extern int nt4_arc_main(void);
extern uint32_t m0_boot_mode;
extern uint32_t m3_cache_mode;
extern uint32_t m3_tlb_resume;
extern void m3_tlb_refill_80000024(void);
extern void nt4_mp_tlb_refill_80000034(void);
extern void m3_tlb_refill_800001c8(void);
extern void m3_tlb_wi_common(void);
extern void m3_tlb_wr_common(void);
extern void m3_hal_sweep_dcache(void);
extern void m3_hal_sweep_icache(void);
extern void m3_hal_flush_io_buffers(void);
extern void m3_hal_change_color_page(void);
extern void m3_hal_flush_dcache_page(void);
extern void m0_os_kernel_handoff(void);
extern void m0_setup_kernel_handoff(void);
extern void nt4_2f_dispatch(void);
extern void r14_sync_only(void);
extern void pmon_clean_refill_install(void);
extern void pmon_native_general_vector(void);
extern void pmon_native_general_restore_k1(void);
extern void pmon_native_general_cause(void);
extern void pmon_native_refill_load_pte(void);
extern void pmon_native_refill_clear_general(void);
extern void pmon_native_refill_clear_nested(void);
extern void pmon_native_flush_random_tlb(void);
extern void pmon_native_flush_range_tlb(void);
extern void r14_refill_save_pte(void);
extern void r14_refill_clear_fast(void);
extern void nt4_mp_refill_save_pte(void);
extern void nt4_mp_refill_clear_fast(void);
extern void nt4_clear_large_pages(void);
extern void r14_clean_ip3(void);
extern void pmon_clean_ip3(void);
extern void r17_hal_clean_ip3(void);
extern uint32_t m2_hal_get_bus_data(uint32_t, uint32_t, uint32_t, uint8_t *, uint32_t);
extern uint32_t m2_hal_get_bus_data_by_offset(uint32_t, uint32_t, uint32_t, uint8_t *, uint32_t, uint32_t);
extern uint32_t m2_hal_set_bus_data(uint32_t, uint32_t, uint32_t, uint8_t *, uint32_t);
extern uint32_t m2_hal_set_bus_data_by_offset(uint32_t, uint32_t, uint32_t, uint8_t *, uint32_t, uint32_t);
extern uint32_t m2_hal_translate_bus_address(uint32_t, uint32_t, uint64_t, uint32_t *, uint64_t *);
extern uint32_t m2_hal_get_interrupt_vector(uint32_t, uint32_t, uint32_t, uint32_t, uint8_t *, uint32_t *);
extern uint32_t m2_hal_enable_irq(uint32_t, uint32_t, uint32_t);
extern void m2_hal_disable_irq(uint32_t, uint32_t);
extern void m2_init_cs5536_usb_cache(void);
extern void nt4_up_bugcheck_tramp(void);
extern void nt4_mp_bugcheck_tramp(void);
extern uint32_t m0_bugcheck_resume;
extern void nt4_phase1_sm712_tramp(void);
extern void pmon_text_query(uint32_t *, uint32_t *, uint32_t *, uint32_t *);
extern void pmon_text_acquire(void (*)(void));
extern void pmon_text_set(uint32_t, uint32_t);

static uint32_t arc_boot_status[174];
volatile uint32_t *pmon_native_report(void) { return arc_boot_status; }
uint32_t clean_tlb_slots;
uint32_t r14_large_page_resume;
uint32_t r14_nt_base;
uint32_t r14_rtl_append_unicode;
uint32_t r17_hal_irq_resume;
uint32_t nt4_ex_dispatch_target;

static uint32_t m0_tlb_trampolines[10][8] __attribute__((aligned(32)));

static uint32_t peek_word(uint32_t address) { return *(volatile uint32_t *)(uintptr_t)address; }
static bool boot_ram(uint32_t address) { return !(address & 3u) && address >= 0x80000000u && address < 0x84000000u; }

void pmon_native_sweep_data(void)
{
    /* Sweep L1 D-cache (64 KiB) FIRST, then L2 (512 KiB) — Red Line #2! */
    for (uint32_t index = 0x80000000u; index < 0x80004000u; index += 32u) {
        __asm__ volatile("cache 1,0(%0)\n\tcache 1,1(%0)\n\tcache 1,2(%0)\n\tcache 1,3(%0)"
                         :: "r"(index) : "memory");
    }
    __asm__ volatile("sync" ::: "memory");
    for (uint32_t index = 0x80000000u; index < 0x80020000u; index += 32u) {
        __asm__ volatile("cache 3,0(%0)\n\tcache 3,1(%0)\n\tcache 3,2(%0)\n\tcache 3,3(%0)"
                         :: "r"(index) : "memory");
    }
    __asm__ volatile("sync" ::: "memory");
}

void pmon_native_sweep_instruction(void)
{
    for (uint32_t index = 0x80000000u; index < 0x80004000u; index += 32u) {
        __asm__ volatile("cache 0,0(%0)\n\tcache 0,1(%0)\n\tcache 0,2(%0)\n\tcache 0,3(%0)"
                         :: "r"(index) : "memory");
    }
    __asm__ volatile("sync" ::: "memory");
}

NT4_BOOT_TEXT static void sync_native_code(volatile uint32_t *address, bool two_words)
{
    const bool crosses_line = two_words && ((uintptr_t)address & 31u) == 28u;
    __asm__ volatile("cache 0x15,0(%0)" :: "r"(address) : "memory");
    if (crosses_line)
        __asm__ volatile("cache 0x15,4(%0)" :: "r"(address) : "memory");
    __asm__ volatile("sync\n\tcache 0x00,0(%0)" :: "r"(address) : "memory");
    if (crosses_line)
        __asm__ volatile("cache 0x00,4(%0)" :: "r"(address) : "memory");
    __asm__ volatile("sync" ::: "memory");
}

NT4_BOOT_TEXT static void set_native_vector(uint32_t address, uint32_t first, uint32_t second)
{
    volatile uint32_t *vector = (volatile uint32_t *)(uintptr_t)address;
    vector[0] = first;
    vector[1] = second;
    sync_native_code(vector, true);
}

NT4_BOOT_TEXT static void m0_zero_page(uint32_t new_color, uint32_t old_color, uint32_t page_frame)
{
    (void)new_color;
    (void)old_color;
    const uint32_t physical = page_frame << 12;
    const uint32_t seg = m3_cache_mode ? 0x80000000u : 0xa0000000u;
    volatile uint32_t *const dst = (volatile uint32_t *)(uintptr_t)(seg | physical);
    for (unsigned i = 0; i < 4096u / sizeof(*dst); ++i)
        dst[i] = 0;
    __asm__ volatile("sync" ::: "memory");
}

NT4_BOOT_TEXT static void m0_hal_display_string(const char *text)
{
    if (!text)
        return;
    uint32_t size = 0, written;
    while (size < 4096u && text[size])
        ++size;
    (void)pmon_console_write(1, text, size, &written);
}

NT4_BOOT_TEXT static void m0_hex(const char *prefix, uint32_t v)
{
    static const char hex[] = "0123456789ABCDEF";
    char buf[10];
    m0_hal_display_string(prefix);
    for (int i = 0; i < 8; ++i)
        buf[i] = hex[(v >> (28 - i * 4)) & 15u];
    buf[8] = ' ';
    buf[9] = 0;
    m0_hal_display_string(buf);
}

NT4_BOOT_TEXT static int m0_fail(const char *tag, uint32_t a, uint32_t b)
{
    m0_hal_display_string("\r\nNT4-8089B FAIL ");
    m0_hal_display_string(tag);
    m0_hex(" A=", a);
    m0_hex("B=", b);
    m0_hal_display_string("\r\n");
    return 0;
}

NT4_BOOT_TEXT static void m0_hal_return_to_firmware(uint32_t routine)
{
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    sr &= ~1u;
    __asm__ volatile("mtc0 %0,$12\n\tnop\n\tnop\n\tnop" :: "r"(sr) : "memory");

    if (routine == 0u || routine == 1u) {
        /* yl2f89_shutdown: set Loongson-2F CPU GPIO0 low and configure as output. */
        *(volatile uint32_t *)(uintptr_t)0xbfe0011cu &= ~0x00000001u;
        __asm__ volatile("sync" ::: "memory");
        *(volatile uint32_t *)(uintptr_t)0xbfe00120u &= ~0x00000001u;
        __asm__ volatile("sync" ::: "memory");
    }

    if (routine == 2u || routine == 3u) {
        /* Lemote Yeeloong 8089B ENE KB3310B EC reset (REG_RESET = 0xF4EC). */
        *(volatile uint8_t *)(uintptr_t)0xbfd00381u = 0xf4u;
        *(volatile uint8_t *)(uintptr_t)0xbfd00382u = 0xecu;
        __asm__ volatile("sync" ::: "memory");
        *(volatile uint8_t *)(uintptr_t)0xbfd00383u = 0x01u;
        __asm__ volatile("sync" ::: "memory");
        /* QEMU fuloong2e fallback: i8042 reset pulse. */
        *(volatile uint8_t *)(uintptr_t)0xbfd00064u = 0xfeu;
        __asm__ volatile("sync" ::: "memory");
    }
    for (;;)
        __asm__ volatile("nop");
}

struct nt_unicode_string { uint16_t length; uint16_t max_length; const uint16_t *buffer; };
struct nt_object_attributes {
    uint32_t length; uint32_t root; const struct nt_unicode_string *name;
    uint32_t attributes; void *sd; void *sqos;
};

typedef int32_t (*zw_create_key_fn)(uint32_t *, uint32_t, const struct nt_object_attributes *,
                                    uint32_t, const struct nt_unicode_string *, uint32_t, uint32_t *);
typedef int32_t (*zw_set_value_key_fn)(uint32_t, const struct nt_unicode_string *, uint32_t,
                                       uint32_t, const void *, uint32_t);
typedef int32_t (*zw_close_fn)(uint32_t);
typedef int32_t (*zw_load_driver_fn)(const struct nt_unicode_string *);

NT4_BOOT_TEXT static void init_ustr(struct nt_unicode_string *u, const uint16_t *s, uint16_t chars)
{
    u->length = (uint16_t)(chars * 2u);
    u->max_length = (uint16_t)((chars + 1u) * 2u);
    u->buffer = s;
}

/* Ensures Services\sm712 registry entries exist for Phase 2 GUI Setup & Desktop,
 * pointing InstalledDisplayDrivers to NT 4.0's native WIN32K kernel-mode framebuf.dll. */
NT4_BOOT_TEXT void nt4_ensure_sm712_display(void)
{
    static uint32_t ran;
    if (ran)
        return;
    ran = 1u;

    const uint32_t b = r14_nt_base;
    const zw_create_key_fn ZwCreateKey = (zw_create_key_fn)(uintptr_t)(b + NT4_UP_ZW_CREATE_KEY_RVA);
    const zw_set_value_key_fn ZwSetValueKey = (zw_set_value_key_fn)(uintptr_t)(b + NT4_UP_ZW_SET_VALUE_KEY_RVA);
    const zw_close_fn ZwClose = (zw_close_fn)(uintptr_t)(b + NT4_UP_ZW_CLOSE_RVA);
    const zw_load_driver_fn ZwLoadDriver = (zw_load_driver_fn)(uintptr_t)(b + NT4_UP_ZW_LOAD_DRIVER_RVA);

    static const uint16_t w_svc_path[] = u"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\sm712";
    static const uint16_t w_dev0[] = u"Device0";
    static const uint16_t w_type[] = u"Type";
    static const uint16_t w_start[] = u"Start";
    static const uint16_t w_err[] = u"ErrorControl";
    static const uint16_t w_group[] = u"Group";
    static const uint16_t w_video[] = u"Video";
    static const uint16_t w_vgac[] = u"VgaCompatible";
    static const uint16_t w_idd[] = u"InstalledDisplayDrivers";
    static const uint16_t w_def_x[] = u"DefaultSettings.XResolution";
    static const uint16_t w_def_y[] = u"DefaultSettings.YResolution";
    static const uint16_t w_def_bpp[] = u"DefaultSettings.BitsPerPel";
    static const uint16_t w_def_hz[] = u"DefaultSettings.VRefresh";
    static const uint16_t w_fb_multi[] = { 'f','r','a','m','e','b','u','f',0,0 };

    struct nt_unicode_string u_svc;
    init_ustr(&u_svc, w_svc_path, (uint16_t)(sizeof(w_svc_path) / 2u - 1u));
    struct nt_object_attributes oa_svc = { sizeof(oa_svc), 0, &u_svc, 0x40u, 0, 0 };
    uint32_t kh = 0, disp = 0;
    if (ZwCreateKey(&kh, 0x000f003fu, &oa_svc, 0, 0, 0, &disp) >= 0) {
        uint32_t one = 1u, zero = 0u;
        uint32_t xres = 1024u, yres = 600u, bpp = 16u, hz = 60u;
        struct nt_unicode_string vn;
        init_ustr(&vn, w_type, 4);  (void)ZwSetValueKey(kh, &vn, 0, 4u, &one, 4u);
        init_ustr(&vn, w_start, 5); (void)ZwSetValueKey(kh, &vn, 0, 4u, &one, 4u);
        init_ustr(&vn, w_err, 12);  (void)ZwSetValueKey(kh, &vn, 0, 4u, &zero, 4u);
        init_ustr(&vn, w_group, 5); (void)ZwSetValueKey(kh, &vn, 0, 1u, w_video, sizeof(w_video));

        struct nt_unicode_string u_d0;
        init_ustr(&u_d0, w_dev0, 7);
        struct nt_object_attributes oa_d0 = { sizeof(oa_d0), kh, &u_d0, 0x40u, 0, 0 };
        uint32_t d0h = 0;
        if (ZwCreateKey(&d0h, 0x000f003fu, &oa_d0, 0, 0, 0, &disp) >= 0) {
            init_ustr(&vn, w_vgac, 13);    (void)ZwSetValueKey(d0h, &vn, 0, 4u, &zero, 4u);
            init_ustr(&vn, w_idd, 23);     (void)ZwSetValueKey(d0h, &vn, 0, 7u, w_fb_multi, sizeof(w_fb_multi));
            init_ustr(&vn, w_def_x, 27);   (void)ZwSetValueKey(d0h, &vn, 0, 4u, &xres, 4u);
            init_ustr(&vn, w_def_y, 27);   (void)ZwSetValueKey(d0h, &vn, 0, 4u, &yres, 4u);
            init_ustr(&vn, w_def_bpp, 26); (void)ZwSetValueKey(d0h, &vn, 0, 4u, &bpp, 4u);
            init_ustr(&vn, w_def_hz, 24);  (void)ZwSetValueKey(d0h, &vn, 0, 4u, &hz, 4u);
            (void)ZwClose(d0h);
        }
        (void)ZwClose(kh);
    }

    (void)ZwLoadDriver(&u_svc);
}

NT4_BOOT_TEXT static uint32_t emit_tlb_trampoline(unsigned slot, uint32_t op_word, uint32_t resume_va)
{
    volatile uint32_t *t = m0_tlb_trampolines[slot];
    const uint32_t slot_addr = (uint32_t)(uintptr_t)&m3_tlb_resume;
    const uint32_t slot_hi = (slot_addr + 0x8000u) >> 16;
    const uint32_t slot_lo = slot_addr & 0xffffu;
    const uint32_t target = (op_word == 0x42000006u)
        ? (uint32_t)(uintptr_t)m3_tlb_wr_common
        : (uint32_t)(uintptr_t)m3_tlb_wi_common;
    t[0] = 0x3c1a0000u | (slot_hi & 0xffffu);
    t[1] = 0x3c1b0000u | ((resume_va >> 16) & 0xffffu);
    t[2] = 0x377b0000u | (resume_va & 0xffffu);
    t[3] = 0xaf5b0000u | slot_lo;
    t[4] = 0x08000000u | ((target >> 2) & 0x03ffffffu);
    t[5] = PMON_SAFE_NOP;
    for (uint32_t a = (uintptr_t)t; a < (uintptr_t)(t + 6); a += 32u)
        __asm__ volatile("cache 0x15,0(%0)\n\tsync\n\tcache 0x00,0(%0)" :: "r"(a) : "memory");
    __asm__ volatile("sync" ::: "memory");
    return (uint32_t)(uintptr_t)t;
}

NT4_BOOT_TEXT static __attribute__((noipa)) uint32_t pmon_native_tlb_high_index(void)
{
    uint32_t wired;
    __asm__ volatile("mfc0 %0,$6\n\tnop" : "=r"(wired));
    uint32_t highest = 0;
    for (unsigned attempt = 0; attempt < 128u; ++attempt) {
        uint32_t random;
        __asm__ volatile("mtc0 %1,$6\n\tnop\n\tnop\n\tmfc0 %0,$1"
                         : "=r"(random) : "r"(wired) : "memory");
        random &= 63u;
        if (random > highest)
            highest = random;
        if (highest >= 48u)
            break;
    }
    return highest;
}

NT4_BOOT_TEXT int pmon_native_choose_hal_refill(void)
{
    if (peek_word(0x8000020cu) != 0x401b8800u)
        return m0_fail("H20C", peek_word(0x8000020cu), 0x401b8800u);

    const bool is_up = (m0_boot_mode == 1u);
    const struct {
        uint32_t address;
        void (*target)(void);
        uint32_t first, second;
    } refills[10] = {
        {is_up ? 0x80000024u : 0x80000034u,
         is_up ? m3_tlb_refill_80000024 : nt4_mp_tlb_refill_80000034, 0x42000006u, 0},
        {0x800001c8u, m3_tlb_refill_800001c8, 0x42000006u, 0},
        {is_up ? 0x8000000cu : 0x8000001cu,
         is_up ? r14_refill_save_pte : nt4_mp_refill_save_pte, 0x409ae000u, 0x8f5b0000u},
        {0x800001f0u, pmon_native_refill_load_pte, 0x401ae000u, 0x001bdd82u},
        {is_up ? 0x8000002cu : 0x8000003cu,
         is_up ? r14_refill_clear_fast : nt4_mp_refill_clear_fast, 0, 0x4080e000u},
        {0x800001d0u, pmon_native_refill_clear_nested, 0, 0x4080e000u},
        {0x80000180u, pmon_native_general_vector, 0x401a6800u, 0x409b8800u},
        {0x80000204u, pmon_native_general_restore_k1, 0x101a0002u, 0},
        {0x80000210u, pmon_native_refill_clear_general, 0x401a7000u, 0x4080e000u},
        {0x80000234u, pmon_native_general_cause, 0x400f6800u, 0x40986000u},
    };
    for (unsigned i = 0; i < 10u; ++i) {
        const volatile uint32_t *site = (const volatile uint32_t *)(uintptr_t)refills[i].address;
        if (site[0] != refills[i].first || site[1] != refills[i].second)
            return m0_fail("HREF", refills[i].address, site[0]);
    }
    for (unsigned i = 0; i < 10u; ++i) {
        set_native_vector(refills[i].address,
                          0x08000000u | (((uintptr_t)refills[i].target >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
    }
    return 1;
}

NT4_BOOT_TEXT static void hook_common_hal(uint32_t hal_base)
{
    const uint32_t sync_jump = 0x08000000u | (((uintptr_t)r14_sync_only >> 2) & 0x03ffffffu);
    set_native_vector(hal_base + 0x2d4u,
                      0x0c000000u | (((uintptr_t)pmon_clean_refill_install >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    if (m3_cache_mode) {
        set_native_vector(hal_base + 0x514u,
                          0x08000000u | (((uintptr_t)m3_hal_sweep_dcache >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x538u,
                          0x08000000u | (((uintptr_t)m3_hal_sweep_icache >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x55cu,
                          0x08000000u | (((uintptr_t)m3_hal_sweep_dcache >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x564u,
                          0x08000000u | (((uintptr_t)m3_hal_sweep_icache >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x56cu,
                          0x08000000u | (((uintptr_t)m3_hal_change_color_page >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x590u,
                          0x08000000u | (((uintptr_t)m3_hal_flush_io_buffers >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x1d60u,
                          0x08000000u | (((uintptr_t)m3_hal_flush_dcache_page >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x1d78u,
                          0x08000000u | (((uintptr_t)m3_hal_flush_dcache_page >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x1d80u,
                          0x08000000u | (((uintptr_t)m3_hal_sweep_icache >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
    } else {
        set_native_vector(hal_base + 0x514u, sync_jump, PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x56cu, sync_jump, PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x590u, sync_jump, PMON_SAFE_NOP);
    }
    set_native_vector(hal_base + 0x5a0u,
                      0x08000000u | (((uintptr_t)m0_zero_page >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0xd40u,
                      0x08000000u | (((uintptr_t)pmon_text_acquire >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0xd48u,
                      0x08000000u | (((uintptr_t)pmon_text_query >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0x1d98u,
                      0x08000000u | (((uintptr_t)pmon_text_set >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0xd88u,
                      0x08000000u | (((uintptr_t)m0_hal_display_string >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    r17_hal_irq_resume = hal_base + 0x191cu;
    set_native_vector(hal_base + 0x4a0u,
                      0x08000000u | (((uintptr_t)r17_hal_clean_ip3 >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0xd64u,
                      0x08000000u | (((uintptr_t)m0_hal_return_to_firmware >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0x1510u,
                      0x08000000u | (((uintptr_t)m2_hal_get_bus_data >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0x16c8u,
                      0x08000000u | (((uintptr_t)m2_hal_get_bus_data_by_offset >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0x18e0u,
                      0x08000000u | (((uintptr_t)m2_hal_set_bus_data >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0x18e8u,
                      0x08000000u | (((uintptr_t)m2_hal_set_bus_data_by_offset >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0xb14u,
                      0x08000000u | (((uintptr_t)m2_hal_translate_bus_address >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0xbfcu,
                      0x08000000u | (((uintptr_t)m2_hal_get_interrupt_vector >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0xc70u,
                      0x08000000u | (((uintptr_t)m2_hal_enable_irq >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0xc7cu,
                      0x08000000u | (((uintptr_t)m2_hal_disable_irq >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
}

NT4_BOOT_TEXT static int extract_loader_bases(uint32_t block, uint32_t *out_nt, uint32_t *out_hal)
{
    if (!boot_ram(block))
        return m0_fail("BLK", block, 0);
    const uint32_t nt_node = peek_word(block);
    if (!boot_ram(nt_node))
        return m0_fail("NTN", nt_node, 0);
    const uint32_t hal_node = peek_word(nt_node);
    if (!boot_ram(hal_node))
        return m0_fail("HLN", hal_node, 0);
    const uint32_t nt_base = peek_word(nt_node + 0x18u);
    const uint32_t hal_base = peek_word(hal_node + 0x18u);
    if (!boot_ram(nt_base) || !boot_ram(hal_base))
        return m0_fail("BASE", nt_base, hal_base);
    *out_nt = nt_base;
    *out_hal = hal_base;
    return 1;
}

NT4_BOOT_TEXT static int verify_hal8089b(uint32_t hal_base)
{
    if (peek_word(hal_base + 0x2f8u) != 0x240b0030u ||
        peek_word(hal_base + 0x2d4u) != 0x04110027u ||
        peek_word(hal_base + 0x4a0u) != 0x1000051eu ||
        peek_word(hal_base + 0x4a4u) != 0u ||
        peek_word(hal_base + 0xd64u) != 0x40086000u)
        return m0_fail("HALSIG", hal_base, peek_word(hal_base + 0x4a0u));
    return 1;
}

/* Mode 1: UP NTOSKRNL.EXE (Phase 2 GUI Setup & Installed Desktop). */
NT4_BOOT_TEXT int m0_os_install(uint32_t block)
{
    uint32_t nt_base = 0, hal_base = 0;
    if (!extract_loader_bases(block, &nt_base, &hal_base))
        return 0;

    uint32_t prid;
    __asm__ volatile("mfc0 %0,$15" : "=r"(prid));
    if (prid != 0x6303u)
        return m0_fail("PRID", prid, 0x6303u);

    const uint32_t pe_off = peek_word(nt_base + 0x3cu);
    if (pe_off < 0x40u || pe_off > 0x200u || (pe_off & 3u))
        return m0_fail("PEOFF", pe_off, nt_base);
    const uint32_t *pe = (const uint32_t *)(uintptr_t)(nt_base + pe_off);
    if (pe[0] != 0x00004550u || (pe[1] & 0xffffu) != 0x0166u || pe[2] != NT4_UP_TIMESTAMP ||
        pe[10] != NT4_UP_ENTRY_RVA || pe[22] != NT4_UP_CHECKSUM)
        return m0_fail("PEHDR", pe[2], pe[22]);

    static const struct { uint32_t rva, op; } tlb_sites[] = { NT4_UP_TLB_SITES };
    const unsigned tlb_cnt = sizeof(tlb_sites) / sizeof(tlb_sites[0]);
    for (unsigned i = 0; i < tlb_cnt; ++i) {
        if (peek_word(nt_base + tlb_sites[i].rva) != tlb_sites[i].op ||
            peek_word(nt_base + tlb_sites[i].rva + 4u) != 0u)
            return m0_fail("TLB", nt_base + tlb_sites[i].rva, peek_word(nt_base + tlb_sites[i].rva));
    }

    if (peek_word(nt_base + NT4_UP_FLUSH_RAND_RVA) != 0x40083000u ||
        peek_word(nt_base + NT4_UP_FLUSH_RANGE_RVA) != 0x3c0c8000u ||
        peek_word(nt_base + NT4_UP_JTLB_48_RVA) != 0x24080030u ||
        peek_word(nt_base + NT4_UP_INIT_EPILOG_RVA) != 0x03e00008u ||
        peek_word(nt_base + NT4_UP_INIT_EPILOG_RVA + 4u) != (0x27bd0000u | NT4_UP_INIT_SP_ADJ) ||
        peek_word(nt_base + NT4_UP_LARGE_PAGE_RVA) != 0x8faf00a4u ||
        peek_word(nt_base + NT4_UP_LARGE_PAGE_RVA + 4u) != 0x8fa50084u)
        return m0_fail("NTSIG", nt_base, peek_word(nt_base + NT4_UP_INIT_EPILOG_RVA));

    if (!verify_hal8089b(hal_base))
        return 0;

    volatile uint32_t *ex_call = (volatile uint32_t *)(uintptr_t)(nt_base + NT4_UP_EX_CALL_RVA);
    const uint32_t ex_orig = 0x0c000000u | (((nt_base + NT4_UP_EX_TARGET_RVA) >> 2) & 0x03ffffffu);
    const uint32_t ex_repl = 0x0c000000u | (((uintptr_t)nt4_2f_dispatch >> 2) & 0x03ffffffu);
    if (ex_call[-1] != 0x03c03025u || ex_call[1] != 0xafa80010u ||
        (*ex_call != ex_orig && *ex_call != ex_repl))
        return m0_fail("EXCALL", *ex_call, ex_orig);
    nt4_ex_dispatch_target = nt_base + NT4_UP_EX_TARGET_RVA;
    *ex_call = ex_repl;
    sync_native_code(ex_call, false);

    const uint32_t slots = pmon_native_tlb_high_index() >= 48u ? 64u : 48u;
    clean_tlb_slots = slots;
    if (slots == 64u) {
        volatile uint32_t *p1 = (volatile uint32_t *)(uintptr_t)(nt_base + NT4_UP_JTLB_48_RVA);
        volatile uint32_t *p2 = (volatile uint32_t *)(uintptr_t)(hal_base + 0x2f8u);
        *p1 = 0x24080040u; sync_native_code(p1, false);
        *p2 = 0x240b0040u; sync_native_code(p2, false);
    }

    for (unsigned i = 0; i < tlb_cnt; ++i) {
        const uint32_t site = nt_base + tlb_sites[i].rva;
        const uint32_t tramp = emit_tlb_trampoline(i, tlb_sites[i].op, site + 8u);
        set_native_vector(site, 0x08000000u | ((tramp >> 2) & 0x03ffffffu), PMON_SAFE_NOP);
    }
    set_native_vector(nt_base + NT4_UP_FLUSH_RAND_RVA,
                      0x08000000u | (((uintptr_t)pmon_native_flush_random_tlb >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(nt_base + NT4_UP_FLUSH_RANGE_RVA,
                      0x08000000u | (((uintptr_t)pmon_native_flush_range_tlb >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);

    r14_nt_base = nt_base;
    r14_large_page_resume = nt_base + NT4_UP_LARGE_PAGE_RVA + 8u;
    set_native_vector(nt_base + NT4_UP_LARGE_PAGE_RVA,
                      0x08000000u | (((uintptr_t)nt4_clear_large_pages >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(nt_base + NT4_UP_INIT_EPILOG_RVA,
                      0x08000000u | (((uintptr_t)r14_clean_ip3 >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);

    for (unsigned i = 0; i < sizeof(nt4_up_safe_nop_rvas) / sizeof(nt4_up_safe_nop_rvas[0]); ++i) {
        volatile uint32_t *site = (volatile uint32_t *)(uintptr_t)(nt_base + nt4_up_safe_nop_rvas[i]);
        if (*site == 0u) {
            *site = PMON_SAFE_NOP;
            sync_native_code(site, false);
        }
    }

    const uint32_t append_target = nt_base + NT4_UP_RTL_APPEND_USTR_RVA;
    const uint32_t expected_jal = 0x0c000000u | ((append_target >> 2) & 0x03ffffffu);
    if (peek_word(nt_base + NT4_UP_PHASE1_SM712_RVA) == expected_jal &&
        peek_word(nt_base + NT4_UP_PHASE1_SM712_RVA + 4u) == 0x24840030u) {
        r14_rtl_append_unicode = append_target;
        volatile uint32_t *p1_call = (volatile uint32_t *)(uintptr_t)(nt_base + NT4_UP_PHASE1_SM712_RVA);
        *p1_call = 0x0c000000u | (((uintptr_t)nt4_phase1_sm712_tramp >> 2) & 0x03ffffffu);
        sync_native_code(p1_call, false);
    }

    hook_common_hal(hal_base);
    m0_diag_set_bases(nt_base, hal_base);
    if (peek_word(nt_base + NT4_UP_BUGCHECK_RVA) == NT4_UP_BUGCHECK_W0 &&
        peek_word(nt_base + NT4_UP_BUGCHECK_RVA + 4u) == NT4_UP_BUGCHECK_W1) {
        m0_bugcheck_resume = nt_base + NT4_UP_BUGCHECK_RVA + 8u;
        set_native_vector(nt_base + NT4_UP_BUGCHECK_RVA,
                          0x08000000u | (((uintptr_t)nt4_up_bugcheck_tramp >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
    }
    return 1;
}

/* Mode 2: MP NTKRNLMP.EXE (Text Setup via SETUPLDR). */
NT4_BOOT_TEXT int m0_setup_install(uint32_t block)
{
    uint32_t nt_base = 0, hal_base = 0;
    if (!extract_loader_bases(block, &nt_base, &hal_base))
        return 0;

    uint32_t prid;
    __asm__ volatile("mfc0 %0,$15" : "=r"(prid));
    if (prid != 0x6303u)
        return m0_fail("SPRID", prid, 0x6303u);

    const uint32_t pe_off = peek_word(nt_base + 0x3cu);
    if (pe_off < 0x40u || pe_off > 0x200u || (pe_off & 3u))
        return m0_fail("SPEOFF", pe_off, nt_base);
    const uint32_t *pe = (const uint32_t *)(uintptr_t)(nt_base + pe_off);
    if (pe[0] != 0x00004550u || (pe[1] & 0xffffu) != 0x0166u || pe[2] != NT4_MP_TIMESTAMP ||
        pe[10] != NT4_MP_ENTRY_RVA || pe[22] != NT4_MP_CHECKSUM)
        return m0_fail("SPEHDR", pe[2], pe[22]);

    static const struct { uint32_t rva, op; } mp_tlb[] = { NT4_MP_TLB_SITES };
    const unsigned tlb_cnt = sizeof(mp_tlb) / sizeof(mp_tlb[0]);
    for (unsigned i = 0; i < tlb_cnt; ++i) {
        if (peek_word(nt_base + mp_tlb[i].rva) != mp_tlb[i].op ||
            peek_word(nt_base + mp_tlb[i].rva + 4u) != 0u)
            return m0_fail("STLB", nt_base + mp_tlb[i].rva, peek_word(nt_base + mp_tlb[i].rva));
    }

    if (peek_word(nt_base + NT4_MP_FLUSH_RAND_RVA) != 0x40083000u ||
        peek_word(nt_base + NT4_MP_FLUSH_RANGE_RVA) != 0x3c0c8000u ||
        peek_word(nt_base + NT4_MP_JTLB_48_RVA) != 0x24080030u ||
        peek_word(nt_base + NT4_MP_INIT_EPILOG_RVA) != 0x03e00008u ||
        peek_word(nt_base + NT4_MP_INIT_EPILOG_RVA + 4u) != (0x27bd0000u | NT4_MP_INIT_SP_ADJ) ||
        peek_word(nt_base + NT4_MP_LARGE_PAGE_RVA) != 0x8faf00a4u ||
        peek_word(nt_base + NT4_MP_LARGE_PAGE_RVA + 4u) != 0x8fa50084u)
        return m0_fail("SNTS", nt_base, peek_word(nt_base + NT4_MP_INIT_EPILOG_RVA));

    if (!verify_hal8089b(hal_base))
        return 0;

    volatile uint32_t *ex_call = (volatile uint32_t *)(uintptr_t)(nt_base + NT4_MP_EX_CALL_RVA);
    const uint32_t ex_orig = 0x0c000000u | (((nt_base + NT4_MP_EX_TARGET_RVA) >> 2) & 0x03ffffffu);
    const uint32_t ex_repl = 0x0c000000u | (((uintptr_t)nt4_2f_dispatch >> 2) & 0x03ffffffu);
    if (ex_call[-1] != 0x03c03025u || ex_call[1] != 0xafa80010u ||
        (*ex_call != ex_orig && *ex_call != ex_repl))
        return m0_fail("SEXC", *ex_call, ex_orig);
    nt4_ex_dispatch_target = nt_base + NT4_MP_EX_TARGET_RVA;
    *ex_call = ex_repl;
    sync_native_code(ex_call, false);

    const uint32_t slots = pmon_native_tlb_high_index() >= 48u ? 64u : 48u;
    clean_tlb_slots = slots;
    if (slots == 64u) {
        volatile uint32_t *p1 = (volatile uint32_t *)(uintptr_t)(nt_base + NT4_MP_JTLB_48_RVA);
        volatile uint32_t *p2 = (volatile uint32_t *)(uintptr_t)(hal_base + 0x2f8u);
        *p1 = 0x24080040u; sync_native_code(p1, false);
        *p2 = 0x240b0040u; sync_native_code(p2, false);
    }

    for (unsigned i = 0; i < tlb_cnt; ++i) {
        const uint32_t site = nt_base + mp_tlb[i].rva;
        const uint32_t tramp = emit_tlb_trampoline(i, mp_tlb[i].op, site + 8u);
        set_native_vector(site, 0x08000000u | ((tramp >> 2) & 0x03ffffffu), PMON_SAFE_NOP);
    }
    set_native_vector(nt_base + NT4_MP_FLUSH_RAND_RVA,
                      0x08000000u | (((uintptr_t)pmon_native_flush_random_tlb >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(nt_base + NT4_MP_FLUSH_RANGE_RVA,
                      0x08000000u | (((uintptr_t)pmon_native_flush_range_tlb >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(nt_base + NT4_MP_INIT_EPILOG_RVA,
                      0x08000000u | (((uintptr_t)pmon_clean_ip3 >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);

    r14_nt_base = nt_base;
    r14_large_page_resume = nt_base + NT4_MP_LARGE_PAGE_RVA + 8u;
    set_native_vector(nt_base + NT4_MP_LARGE_PAGE_RVA,
                      0x08000000u | (((uintptr_t)nt4_clear_large_pages >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);

    for (unsigned i = 0; i < sizeof(nt4_mp_safe_nop_rvas) / sizeof(nt4_mp_safe_nop_rvas[0]); ++i) {
        volatile uint32_t *site = (volatile uint32_t *)(uintptr_t)(nt_base + nt4_mp_safe_nop_rvas[i]);
        if (*site == 0u) {
            *site = PMON_SAFE_NOP;
            sync_native_code(site, false);
        }
    }

    hook_common_hal(hal_base);
    m0_diag_set_bases(nt_base, hal_base);
    if (peek_word(nt_base + NT4_MP_BUGCHECK_RVA) == NT4_MP_BUGCHECK_W0 &&
        peek_word(nt_base + NT4_MP_BUGCHECK_RVA + 4u) == NT4_MP_BUGCHECK_W1) {
        m0_bugcheck_resume = nt_base + NT4_MP_BUGCHECK_RVA + 8u;
        set_native_vector(nt_base + NT4_MP_BUGCHECK_RVA,
                          0x08000000u | (((uintptr_t)nt4_mp_bugcheck_tramp >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
    }
    return 1;
}

int pmon_native_check_source(struct arc_fat_file_system *files)
{
    (void)files;
    return 0;
}

int32_t pmon_native_sector_read(void *context, uint32_t lba, uint8_t *sector)
{
    return arc_qemu_ide_read(context, lba, sector);
}

int pmon_native_status_at_load(uint32_t start, uint32_t end, uint32_t entry, uint32_t pages)
{
    (void)pages;
    if (m0_boot_mode == 1u) {
        volatile uint32_t *call = (volatile uint32_t *)(uintptr_t)NT4_OSLOADER_HANDOFF_VA;
        if (entry != NT4_OSLOADER_ENTRY || call[0] != NT4_OSLOADER_HANDOFF_INSN || call[1] != 0u)
            return 0x16;
        call[0] = 0x0c000000u | (((uintptr_t)m0_os_kernel_handoff >> 2) & 0x03ffffffu);
        call[1] = PMON_SAFE_NOP;
    } else {
        volatile uint32_t *call = (volatile uint32_t *)(uintptr_t)NT4_SETUPLDR_HANDOFF_VA;
        if (entry != NT4_SETUPLDR_ENTRY || call[0] != NT4_SETUPLDR_HANDOFF_INSN || call[1] != 0u)
            return 0x16;
        call[0] = 0x0c000000u | (((uintptr_t)m0_setup_kernel_handoff >> 2) & 0x03ffffffu);
        call[1] = PMON_SAFE_NOP;
    }
    for (uint32_t at = start; at < end; at += 32u)
        __asm__ volatile("cache 0x15,0(%0)\n\tcache 0x17,0(%0)" :: "r"(at) : "memory");
    __asm__ volatile("sync" ::: "memory");
    pmon_native_sweep_instruction();
    return 0;
}

static bool read_pmon_ram(void *context, uint32_t address, uint8_t *bytes, size_t length)
{
    (void)context;
    const volatile uint8_t *source = (const volatile uint8_t *)(uintptr_t)address;
    for (size_t i = 0; i < length; ++i)
        bytes[i] = source[i];
    return true;
}

void pmon_native_main(uint32_t envp, uint32_t firmware)
{
    static struct pmon_strings environment;
    static const struct pmon_memory memory = {0x0ff00000u, 0x10000000u, read_pmon_ram, 0};
    if (pmon_read_envp(&memory, envp, &environment) != PMON_OK ||
        pmon_environment_number(&environment, "memsize") != 256)
        return;
    uint32_t viewport;
    if (pmon_console_open(firmware, &viewport))
        return;
    m2_init_cs5536_usb_cache();
    (void)nt4_arc_main();
}

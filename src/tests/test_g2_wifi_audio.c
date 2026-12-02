/* G2 Direct C Verification Suite for Wi-Fi (RTL8187B.SYS) & Audio MME (CS5536AC.DLL):
 * Directly compiles nt-toolchain/rtl8187b_crypto.h, extracted GTK functions from rtl8187b.c,
 * and nt-toolchain/cs5536ac_dll.c to verify RR10, RR11, RR13 (including Section 8.1 Trace #4),
 * plus Round-1 R02, R03, R10-R12, R17-R19.
 */
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "rtl8187b_crypto.h"

/* Include exact GTK / RSC installation functions extracted from nt-toolchain/rtl8187b.c */
#define WIFI_CIPHER_TKIP 1u
#define WIFI_CIPHER_CCMP 2u
typedef struct { u8 valid; u16 hi; u32 lo; } WIFI_RX_PN;
static struct {
    u8         target_grp_cipher;
    u8         gtk[4][32];
    u8         gtk_len[4];
    u8         has_gtk_slot[4];
    u8         gtk_idx;
    u8         has_gtk;
    WIFI_RX_PN rx_mcast_pn[4];
} g_w;
#include "rtl8187b_gtk_host.inc"

/* Include live CS5536AC.DLL user-mode WaveOut driver */
#include "cs5536ac_dll.c"

/* ============================================================================
 * Win32 + CS5536AC0 Kernel Mock with Stall / Short-Write / Error Injection (RR13)
 * ============================================================================ */
#define MAGIC_EVENT  0x45564E54u
#define MAGIC_THREAD 0x54485244u

typedef struct {
    uint32_t        magic;
    pthread_mutex_t mu;
    pthread_cond_t  cv;
    int             manual_reset;
    int             signaled;
} MOCK_EVENT;

typedef struct {
    uint32_t  magic;
    pthread_t tid;
    DWORD   (*fn)(PVOID);
    PVOID     param;
} MOCK_THREAD;

static struct {
    pthread_mutex_t mu;
    int      hw_present;
    int      running;
    int      started;
    int      paused;
    int      freeze_hwpos;       /* RR13 Trace #4: keep consumed frozen regardless of wall-clock */
    int      fail_hwpos_ioctl;   /* RR13: fail IOCTL_CS5536_GET_HWPOS */
    int      fail_write;         /* RR13: fail WriteFile */
    uint32_t max_write_chunk;    /* RR13: if >0, cap each WriteFile to short-write chunk */
    uint32_t write_calls;
    uint32_t submitted;
    uint32_t consumed;
    uint64_t last_ns;
    uint8_t  ring[65536];
    uint32_t write_pos;
} g_mock_ac = { PTHREAD_MUTEX_INITIALIZER, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, {0}, 0 };

static HANDLE g_fake_dev_handle = (HANDLE)(uintptr_t)0xAC970001u;

static struct {
    pthread_mutex_t mu;
    uint32_t open_cnt;
    uint32_t close_cnt;
    uint32_t done_cnt;
    WAVEHDR *done_order[64];
} g_cb_log = { PTHREAD_MUTEX_INITIALIZER, 0, 0, 0, {0} };

static uint64_t mono_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static void mock_ac_advance_locked(void)
{
    uint64_t now = mono_ns();
    uint64_t dt_ns = now - g_mock_ac.last_ns;
    g_mock_ac.last_ns = now;
    if (!g_mock_ac.started || g_mock_ac.paused || !g_mock_ac.running || g_mock_ac.freeze_hwpos)
        return;
    uint64_t adv = ((dt_ns * 384ull) / 1000000ull) & ~3ull;
    if (g_mock_ac.consumed + adv >= g_mock_ac.submitted)
        g_mock_ac.consumed = g_mock_ac.submitted;
    else
        g_mock_ac.consumed += (uint32_t)adv;
}

DWORD GetTickCount(void) { return (DWORD)(mono_ns() / 1000000ull); }
void Sleep(DWORD ms) { usleep((useconds_t)ms * 1000u); }

void InitializeCriticalSection(CRITICAL_SECTION_BUF *cs)
{
    pthread_mutexattr_t attr;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init((pthread_mutex_t *)cs, &attr);
    pthread_mutexattr_destroy(&attr);
}
void EnterCriticalSection(CRITICAL_SECTION_BUF *cs) { pthread_mutex_lock((pthread_mutex_t *)cs); }
void LeaveCriticalSection(CRITICAL_SECTION_BUF *cs) { pthread_mutex_unlock((pthread_mutex_t *)cs); }
void DeleteCriticalSection(CRITICAL_SECTION_BUF *cs) { pthread_mutex_destroy((pthread_mutex_t *)cs); }

DWORD GetCurrentThreadId(void)
{
    uint64_t tid64 = 0;
    pthread_threadid_np(NULL, &tid64);
    return (DWORD)(tid64 & 0x7fffffffu);
}

static void *thread_entry_shim(void *arg)
{
    MOCK_THREAD *mt = (MOCK_THREAD *)arg;
    (void)mt->fn(mt->param);
    return NULL;
}

HANDLE CreateThread(PVOID sa, DWORD stack_sz, PVOID start_fn, PVOID param, DWORD flags, DWORD *tid)
{
    (void)sa; (void)stack_sz; (void)flags;
    MOCK_THREAD *mt = (MOCK_THREAD *)calloc(1, sizeof(*mt));
    mt->magic = MAGIC_THREAD;
    mt->fn = (DWORD (*)(PVOID))start_fn;
    mt->param = param;
    if (pthread_create(&mt->tid, NULL, thread_entry_shim, mt) != 0) {
        free(mt);
        return NULL;
    }
    uint64_t tid64 = 0;
    pthread_threadid_np(mt->tid, &tid64);
    if (tid) *tid = (DWORD)(tid64 & 0x7fffffffu);
    return (HANDLE)mt;
}

HANDLE CreateEventA(PVOID sa, BOOL manual_reset, BOOL init_state, const char *name)
{
    (void)sa; (void)name;
    MOCK_EVENT *ev = (MOCK_EVENT *)calloc(1, sizeof(*ev));
    ev->magic = MAGIC_EVENT;
    pthread_mutex_init(&ev->mu, NULL);
    pthread_cond_init(&ev->cv, NULL);
    ev->manual_reset = (int)manual_reset;
    ev->signaled = (int)init_state;
    return (HANDLE)ev;
}

BOOL SetEvent(HANDLE hEvent)
{
    MOCK_EVENT *ev = (MOCK_EVENT *)hEvent;
    assert(ev && ev->magic == MAGIC_EVENT);
    pthread_mutex_lock(&ev->mu);
    ev->signaled = 1;
    if (ev->manual_reset) pthread_cond_broadcast(&ev->cv);
    else                  pthread_cond_signal(&ev->cv);
    pthread_mutex_unlock(&ev->mu);
    return TRUE;
}

BOOL ResetEvent(HANDLE hEvent)
{
    MOCK_EVENT *ev = (MOCK_EVENT *)hEvent;
    assert(ev && ev->magic == MAGIC_EVENT);
    pthread_mutex_lock(&ev->mu);
    ev->signaled = 0;
    pthread_mutex_unlock(&ev->mu);
    return TRUE;
}

DWORD WaitForSingleObject(HANDLE hHandle, DWORD ms)
{
    uint32_t magic = *(uint32_t *)hHandle;
    if (magic == MAGIC_THREAD) {
        MOCK_THREAD *mt = (MOCK_THREAD *)hHandle;
        pthread_join(mt->tid, NULL);
        return 0u;
    }
    assert(magic == MAGIC_EVENT);
    MOCK_EVENT *ev = (MOCK_EVENT *)hHandle;
    pthread_mutex_lock(&ev->mu);
    if (!ev->signaled && ms > 0u) {
        if (ms == INFINITE_WAIT) {
            while (!ev->signaled)
                pthread_cond_wait(&ev->cv, &ev->mu);
        } else {
            struct timespec ts;
            clock_gettime(CLOCK_REALTIME, &ts);
            uint64_t add_ns = (uint64_t)ms * 1000000ull;
            ts.tv_sec += (time_t)((ts.tv_nsec + add_ns) / 1000000000ull);
            ts.tv_nsec = (long)((ts.tv_nsec + add_ns) % 1000000000ull);
            while (!ev->signaled) {
                if (pthread_cond_timedwait(&ev->cv, &ev->mu, &ts) == ETIMEDOUT)
                    break;
            }
        }
    }
    DWORD rc = ev->signaled ? 0u : 0x102u;
    if (ev->signaled && !ev->manual_reset)
        ev->signaled = 0;
    pthread_mutex_unlock(&ev->mu);
    return rc;
}

HANDLE CreateFileA(const char *name, DWORD access, DWORD share, PVOID sa,
                   DWORD disp, DWORD flags, HANDLE tmpl)
{
    (void)name; (void)access; (void)share; (void)sa; (void)disp; (void)flags; (void)tmpl;
    pthread_mutex_lock(&g_mock_ac.mu);
    g_mock_ac.last_ns = mono_ns();
    pthread_mutex_unlock(&g_mock_ac.mu);
    return g_fake_dev_handle;
}

BOOL CloseHandle(HANDLE h)
{
    if (h == g_fake_dev_handle || !h || h == INVALID_HANDLE_VALUE)
        return TRUE;
    uint32_t magic = *(uint32_t *)h;
    if (magic == MAGIC_EVENT) {
        MOCK_EVENT *ev = (MOCK_EVENT *)h;
        pthread_cond_destroy(&ev->cv);
        pthread_mutex_destroy(&ev->mu);
        free(ev);
    } else if (magic == MAGIC_THREAD) {
        free(h);
    }
    return TRUE;
}

BOOL WriteFile(HANDLE h, const void *buf, DWORD len, DWORD *written, PVOID ovl)
{
    (void)h; (void)ovl;
    pthread_mutex_lock(&g_mock_ac.mu);
    if (g_mock_ac.fail_write) {
        pthread_mutex_unlock(&g_mock_ac.mu);
        if (written) *written = 0u;
        return FALSE;
    }
    mock_ac_advance_locked();
    DWORD actual = len;
    if (g_mock_ac.max_write_chunk > 0u && actual > g_mock_ac.max_write_chunk)
        actual = g_mock_ac.max_write_chunk;
    const uint8_t *src = (const uint8_t *)buf;
    for (DWORD i = 0; i < actual; ++i) {
        g_mock_ac.ring[g_mock_ac.write_pos] = src[i];
        g_mock_ac.write_pos = (g_mock_ac.write_pos + 1u) & 65535u;
    }
    g_mock_ac.submitted += actual;
    g_mock_ac.write_calls++;
    if (g_mock_ac.hw_present && !g_mock_ac.paused && !g_mock_ac.running) {
        g_mock_ac.running = 1;
        g_mock_ac.started = 1;
        g_mock_ac.last_ns = mono_ns();
    }
    pthread_mutex_unlock(&g_mock_ac.mu);
    if (written) *written = actual;
    return TRUE;
}

BOOL DeviceIoControl(HANDLE h, DWORD code, PVOID inb, DWORD inl,
                     PVOID outb, DWORD outl, DWORD *ret, PVOID ovl)
{
    (void)h; (void)inb; (void)inl; (void)ovl;
    pthread_mutex_lock(&g_mock_ac.mu);
    if (code == IOCTL_CS5536_GET_HWPOS && g_mock_ac.fail_hwpos_ioctl) {
        pthread_mutex_unlock(&g_mock_ac.mu);
        return FALSE;
    }
    mock_ac_advance_locked();
    switch (code) {
    case IOCTL_CS5536_STOP:
        g_mock_ac.running = 0;
        g_mock_ac.started = 0;
        g_mock_ac.paused = 0;
        g_mock_ac.write_pos = 0;
        g_mock_ac.submitted = 0;
        g_mock_ac.consumed = 0;
        memset(g_mock_ac.ring, 0, sizeof(g_mock_ac.ring));
        break;
    case IOCTL_CS5536_PAUSE:
        g_mock_ac.paused = 1;
        g_mock_ac.running = 0;
        break;
    case IOCTL_CS5536_RESUME:
        if (g_mock_ac.paused) {
            g_mock_ac.paused = 0;
            g_mock_ac.last_ns = mono_ns();
            if (g_mock_ac.hw_present && g_mock_ac.submitted > g_mock_ac.consumed) {
                g_mock_ac.started = 1;
                g_mock_ac.running = 1;
            }
        }
        break;
    case IOCTL_CS5536_DRAIN_IDLE:
        if (!g_mock_ac.paused && g_mock_ac.consumed >= g_mock_ac.submitted) {
            g_mock_ac.running = 0;
            g_mock_ac.started = 0;
            g_mock_ac.write_pos = 0;
        }
        break;
    case IOCTL_CS5536_GET_HWPOS:
        if (outb && outl >= 16u) {
            DWORD *o = (DWORD *)outb;
            o[0] = (DWORD)g_mock_ac.hw_present;
            o[1] = (DWORD)g_mock_ac.running;
            o[2] = g_mock_ac.submitted;
            o[3] = g_mock_ac.consumed;
            if (ret) *ret = 16u;
        }
        break;
    default:
        break;
    }
    pthread_mutex_unlock(&g_mock_ac.mu);
    return TRUE;
}

BOOL DriverCallback(DWORD_PTR dwCallback, DWORD dwFlags, HDRVR hDevice,
                    DWORD dwMsg, DWORD_PTR dwUser, DWORD_PTR dwParam1, DWORD_PTR dwParam2)
{
    (void)dwCallback; (void)dwFlags; (void)hDevice; (void)dwUser; (void)dwParam2;
    pthread_mutex_lock(&g_cb_log.mu);
    if (dwMsg == WOM_OPEN) g_cb_log.open_cnt++;
    else if (dwMsg == WOM_CLOSE) g_cb_log.close_cnt++;
    else if (dwMsg == WOM_DONE) {
        assert(g_cb_log.done_cnt < 64u);
        g_cb_log.done_order[g_cb_log.done_cnt++] = (WAVEHDR *)dwParam1;
    }
    pthread_mutex_unlock(&g_cb_log.mu);
    return TRUE;
}

/* ============================================================================
 * 1. RR10: Idempotent GTK Re-Installation & Monotonic Multicast PN Watermark
 * ============================================================================ */
static void build_gtk_kde(u8 *out, u8 key_id, const u8 *gtk, u32 gtk_len)
{
    out[0] = 0xDDu;
    out[1] = (u8)(6u + gtk_len);
    out[2] = 0x00u; out[3] = 0x0Fu; out[4] = 0xACu; out[5] = 0x01u;
    out[6] = key_id & 3u;
    out[7] = 0u;
    memcpy(out + 8u, gtk, gtk_len);
}

static void test_rr10_gtk_idempotency(void)
{
    memset(&g_w, 0, sizeof(g_w));
    g_w.target_grp_cipher = WIFI_CIPHER_CCMP;

    u8 gtk_a[16], gtk_b[16], kde[32];
    for (u32 i = 0; i < 16u; ++i) { gtk_a[i] = (u8)(0xA0u + i); gtk_b[i] = (u8)(0xB0u + i); }
    u8 rsc_zero[6] = { 0, 0, 0, 0, 0, 0 };
    u8 rsc_10[6]   = { 10, 0, 0, 0, 0, 0 };
    u8 rsc_50[6]   = { 50, 0, 0, 0, 0, 0 };
    u8 rsc_500[6]  = { 0xF4, 0x01, 0, 0, 0, 0 };

    /* 1. Initial install of GTK_A in KeyID 1 with RSC=10 -> valid=1, lo=10 */
    build_gtk_kde(kde, 1u, gtk_a, 16u);
    assert(wifi_extract_gtk_kde(kde, 24u, rsc_10) == 1u);
    assert(g_w.rx_mcast_pn[1].valid == 1u && g_w.rx_mcast_pn[1].lo == 10u);

    /* Simulate receiving broadcast data up to PN = 250 */
    g_w.rx_mcast_pn[1].lo = 250u;

    /* 2. Re-install IDENTICAL GTK_A (e.g. Msg 3/4 retransmit or PTK rekey) with RSC == 0!
     * MUST keep valid == 1 and lo == 250 (never clear valid or reset PN downward)! */
    assert(wifi_extract_gtk_kde(kde, 24u, rsc_zero) == 1u);
    assert(g_w.rx_mcast_pn[1].valid == 1u && g_w.rx_mcast_pn[1].lo == 250u);

    /* 3. Re-install IDENTICAL GTK_A with RSC = 50 (< 250) -> MUST keep lo == 250! */
    assert(wifi_extract_gtk_kde(kde, 24u, rsc_50) == 1u);
    assert(g_w.rx_mcast_pn[1].valid == 1u && g_w.rx_mcast_pn[1].lo == 250u);

    /* 4. Re-install IDENTICAL GTK_A with higher RSC = 500 (> 250) -> advances monotonically to 500! */
    assert(wifi_extract_gtk_kde(kde, 24u, rsc_500) == 1u);
    assert(g_w.rx_mcast_pn[1].valid == 1u && g_w.rx_mcast_pn[1].lo == 500u);

    /* 5. Same GTK_A key material placed into KeyID 2 with RSC=0 -> inherits watermark 500! */
    build_gtk_kde(kde, 2u, gtk_a, 16u);
    assert(wifi_extract_gtk_kde(kde, 24u, rsc_zero) == 1u);
    assert(g_w.rx_mcast_pn[2].valid == 1u && g_w.rx_mcast_pn[2].lo == 500u);

    /* 6. Genuine Group Key Rotation to new GTK_B in KeyID 2 with RSC=10 ->
     * KeyID 2 resets to 10 while KeyID 1 (GTK_A) remains untouched at 500! */
    build_gtk_kde(kde, 2u, gtk_b, 16u);
    assert(wifi_extract_gtk_kde(kde, 24u, rsc_10) == 1u);
    assert(g_w.rx_mcast_pn[2].valid == 1u && g_w.rx_mcast_pn[2].lo == 10u);
    assert(g_w.rx_mcast_pn[1].valid == 1u && g_w.rx_mcast_pn[1].lo == 500u);

    printf("[PASS] RR10: GTK re-installation idempotency (RSC==0, RSC<cur, PTK-rekey, cross-KeyID & true rotation) verified.\n");
}

/* ============================================================================
 * 2. RR11 + R02 + R12: Independent First-Principles GF(2^8) TKIP S-Box Derivation
 *    & Decrypt Vector Hitting Index 0xBC
 * ============================================================================ */
static uint8_t gf256_mul(uint8_t a, uint8_t b)
{
    uint8_t p = 0u;
    for (int i = 0; i < 8; ++i) {
        if (b & 1u) p ^= a;
        uint8_t hi = a & 0x80u;
        a <<= 1;
        if (hi) a ^= 0x1Bu; /* x^8 + x^4 + x^3 + x + 1 (0x11B) */
        b >>= 1;
    }
    return p;
}

static uint8_t derive_rijndael_sbox_entry(uint8_t x)
{
    /* Multiplicative inverse in GF(2^8): x^254 */
    uint8_t inv = 0u;
    if (x != 0u) {
        inv = 1u;
        for (int i = 0; i < 254; ++i)
            inv = gf256_mul(inv, x);
    }
    /* Rijndael affine transform over GF(2) */
    uint8_t s = inv;
    uint8_t out = 0x63u ^ s;
    for (int r = 1; r <= 4; ++r)
        out ^= (uint8_t)((s << r) | (s >> (8 - r)));
    return out;
}

static uint16_t derive_tkip_sbox_entry(uint8_t i)
{
    uint8_t s  = derive_rijndael_sbox_entry(i);
    uint8_t s2 = gf256_mul(2u, s);
    uint8_t s3 = gf256_mul(3u, s);
    return (uint16_t)(((uint16_t)s2 << 8) | (uint16_t)s3);
}

static void ref_tkip_mix_rc4key(const u8 tk[16], const u8 ta[6], u16 tsc_hi, u32 tsc_lo,
                                u8 rc4key[16], int *hit_0xbc)
{
    uint16_t tbl[256];
    for (int i = 0; i < 256; ++i)
        tbl[i] = derive_tkip_sbox_entry((uint8_t)i);

    #define REF_S(v) ( \
        (((v) & 0xffu) == 0xbcu || (((v) >> 8) & 0xffu) == 0xbcu ? (*hit_0xbc = 1) : 0), \
        (uint16_t)(tbl[(v) & 0xffu] ^ ((tbl[(v) >> 8] >> 8) | (tbl[(v) >> 8] << 8))) )

    u16 p1k[5];
    p1k[0] = (u16)(tsc_lo >> 16);
    p1k[1] = tsc_hi;
    p1k[2] = rd_le16(ta + 0);
    p1k[3] = rd_le16(ta + 2);
    p1k[4] = rd_le16(ta + 4);
    for (u32 i = 0; i < 8u; ++i) {
        u32 j = 2u * (i & 1u);
        p1k[0] = (u16)(p1k[0] + REF_S(p1k[4] ^ rd_le16(tk + 0u + j)));
        p1k[1] = (u16)(p1k[1] + REF_S(p1k[0] ^ rd_le16(tk + 4u + j)));
        p1k[2] = (u16)(p1k[2] + REF_S(p1k[1] ^ rd_le16(tk + 8u + j)));
        p1k[3] = (u16)(p1k[3] + REF_S(p1k[2] ^ rd_le16(tk + 12u + j)));
        p1k[4] = (u16)(p1k[4] + REF_S(p1k[3] ^ rd_le16(tk + 0u + j)) + i);
    }
    u16 ppk[6];
    for (int i = 0; i < 5; ++i) ppk[i] = p1k[i];
    ppk[5] = (u16)(p1k[4] + (u16)(tsc_lo & 0xffffu));
    ppk[0] = (u16)(ppk[0] + REF_S(ppk[5] ^ rd_le16(tk + 0)));
    ppk[1] = (u16)(ppk[1] + REF_S(ppk[0] ^ rd_le16(tk + 2)));
    ppk[2] = (u16)(ppk[2] + REF_S(ppk[1] ^ rd_le16(tk + 4)));
    ppk[3] = (u16)(ppk[3] + REF_S(ppk[2] ^ rd_le16(tk + 6)));
    ppk[4] = (u16)(ppk[4] + REF_S(ppk[3] ^ rd_le16(tk + 8)));
    ppk[5] = (u16)(ppk[5] + REF_S(ppk[4] ^ rd_le16(tk + 10)));
    ppk[0] = (u16)(ppk[0] + ror16_1(ppk[5] ^ rd_le16(tk + 12)));
    ppk[1] = (u16)(ppk[1] + ror16_1(ppk[0] ^ rd_le16(tk + 14)));
    ppk[2] = (u16)(ppk[2] + ror16_1(ppk[1]));
    ppk[3] = (u16)(ppk[3] + ror16_1(ppk[2]));
    ppk[4] = (u16)(ppk[4] + ror16_1(ppk[3]));
    ppk[5] = (u16)(ppk[5] + ror16_1(ppk[4]));

    u16 tsc16 = (u16)(tsc_lo & 0xffffu);
    u8  tsc0  = (u8)(tsc16 & 0xffu);
    u8  tsc1  = (u8)((tsc16 >> 8) & 0xffu);
    rc4key[0] = tsc1;
    rc4key[1] = (u8)((tsc1 | 0x20u) & 0x7fu);
    rc4key[2] = tsc0;
    rc4key[3] = (u8)(((ppk[5] ^ rd_le16(tk + 0)) >> 1) & 0xffu);
    for (u32 i = 0; i < 6u; ++i) {
        rc4key[4u + 2u * i] = (u8)(ppk[i] & 0xffu);
        rc4key[5u + 2u * i] = (u8)(ppk[i] >> 8);
    }
    #undef REF_S
}

static void test_rr11_tkip_sbox_256_and_0xbc_vector(void)
{
    /* 1. Verify ALL 256 entries of g_tkip_sbox against independent GF(2^8) derivation! */
    for (int i = 0; i < 256; ++i) {
        uint16_t exp = derive_tkip_sbox_entry((uint8_t)i);
        assert(g_tkip_sbox[i] == exp);
    }
    assert(g_tkip_sbox[0xBC] == 0xCAAFu);

    /* 2. Construct a valid Group-TKIP frame that explicitly indexes g_tkip_sbox[0xBC]!
     * Choose TA[4..5] ^ TK[0..1] == 0x00BC on round 0 step 0! */
    u8 gtk[32];
    for (u32 i = 0; i < 32u; ++i) gtk[i] = (u8)(0x10u + i * 3u);
    u8 ta[6] = { 0x00, 0x16, 0x44, 0x88, (u8)(gtk[0] ^ 0xBCu), gtk[1] };
    u8 da[6] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
    u32 tsc_lo = 0x00010007u;
    u16 tsc_hi = 0x0000u;

    u8 ref_rc4[16];
    int hit_0xbc = 0;
    ref_tkip_mix_rc4key(gtk, ta, tsc_hi, tsc_lo, ref_rc4, &hit_0xbc);
    assert(hit_0xbc == 1); /* Proves 0xBC entry IS exercised! */

    static const u8 payload[18] = "RR11_0xBC_VERIFIED";
    u8 pkt[8 + 18 + 8 + 4];
    u8 tsc0 = (u8)(tsc_lo & 0xffu), tsc1 = (u8)((tsc_lo >> 8) & 0xffu);
    pkt[0] = tsc1;
    pkt[1] = (u8)((tsc1 | 0x20u) & 0x7fu);
    pkt[2] = tsc0;
    pkt[3] = 0x20u; /* ExtIV */
    pkt[4] = (u8)(tsc_lo >> 16);
    pkt[5] = (u8)(tsc_lo >> 24);
    pkt[6] = (u8)(tsc_hi & 0xffu);
    pkt[7] = (u8)(tsc_hi >> 8);
    memcpy(pkt + 8, payload, 18);
    r8187_michael_mic(gtk + 16, da, ta, 0, payload, 18, pkt + 8 + 18);
    u32 icv = r8187_crc32(pkt + 8, 18 + 8);
    pkt[34] = (u8)icv; pkt[35] = (u8)(icv >> 8); pkt[36] = (u8)(icv >> 16); pkt[37] = (u8)(icv >> 24);
    r8187_rc4_crypt(ref_rc4, 16, pkt + 8, 18 + 8 + 4);

    u8 dec[64];
    u32 dlen = r8187_tkip_decrypt_group(gtk, ta, da, ta, 0, pkt, sizeof(pkt), dec, sizeof(dec));
    assert(dlen == 18u && memcmp(dec, payload, 18) == 0);

    /* R02 canary bounds check */
    u8 canary[16];
    memset(canary, 0x5Au, sizeof(canary));
    assert(r8187_tkip_decrypt_group(gtk, ta, da, ta, 0, pkt, sizeof(pkt), canary, 8u) == 0u);
    for (int i = 0; i < 16; ++i) assert(canary[i] == 0x5Au);

    printf("[PASS] RR11/R02/R12: All 256 g_tkip_sbox entries match GF(2^8) derivation (0xBC==0xCAAF) & 0xBC Group-TKIP decrypt verified.\n");
}

/* ============================================================================
 * 3. RR13 + R17/R18/R19: CS5536AC.DLL Stall, Short-Write, I/O Error & Recovery Matrix
 * ============================================================================ */
static void reset_cb_and_mock_ac(void)
{
    pthread_mutex_lock(&g_mock_ac.mu);
    g_mock_ac.hw_present = 1;
    g_mock_ac.running = 0;
    g_mock_ac.started = 0;
    g_mock_ac.paused = 0;
    g_mock_ac.freeze_hwpos = 0;
    g_mock_ac.fail_hwpos_ioctl = 0;
    g_mock_ac.fail_write = 0;
    g_mock_ac.max_write_chunk = 0u;
    g_mock_ac.write_calls = 0u;
    g_mock_ac.submitted = 0u;
    g_mock_ac.consumed = 0u;
    g_mock_ac.write_pos = 0u;
    pthread_mutex_unlock(&g_mock_ac.mu);

    pthread_mutex_lock(&g_cb_log.mu);
    g_cb_log.open_cnt = 0u;
    g_cb_log.close_cnt = 0u;
    g_cb_log.done_cnt = 0u;
    memset(g_cb_log.done_order, 0, sizeof(g_cb_log.done_order));
    pthread_mutex_unlock(&g_cb_log.mu);
}

static void test_rr13_audio_stall_shortwrite_and_errors(void)
{
    /* R19: > 2^20 frame overflow-free resampler check */
    const DWORD big_in_frames = 1100000u;
    BYTE *big_pcm = (BYTE *)calloc(big_in_frames, 4u);
    assert(big_pcm != NULL);
    DWORD in_idx = 0u, frac_q12 = 0u, total_out = 0u;
    int16_t out_chunk[CHUNK_OUT_FRAMES * 2u];
    while (in_idx < big_in_frames) {
        DWORD n = wod_resample_chunk(big_pcm, big_in_frames, 44100u, 2u, 16u,
                                     &in_idx, &frac_q12, out_chunk, CHUNK_OUT_FRAMES);
        assert(n > 0u);
        total_out += n;
    }
    free(big_pcm);
    assert(in_idx == big_in_frames && total_out > 1197000u);

    reset_cb_and_mock_ac();
    DllMain(NULL, 1u, NULL);
    WAVEFORMATEX fmt = { WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16 };
    WAVEOPENDESC desc = { (HANDLE)(uintptr_t)0x1234u, &fmt, (DWORD_PTR)1u, (DWORD_PTR)0x99u, 0u };
    DWORD_PTR dwUser = 0;
    assert(wodMessage(0, WODM_OPEN, (DWORD_PTR)&dwUser, (DWORD_PTR)&desc, 0x00030000u) == MMSYSERR_NOERROR);

    /* --- Case A (Section 8.1 Trace #4): hw_present=1, GET_HWPOS consumed fixed at 0 for 450ms (>300ms)! --- */
    pthread_mutex_lock(&g_mock_ac.mu);
    g_mock_ac.freeze_hwpos = 1;
    pthread_mutex_unlock(&g_mock_ac.mu);

    BYTE pcm4k[4096];
    memset(pcm4k, 0x22, sizeof(pcm4k));
    WAVEHDR h1;
    memset(&h1, 0, sizeof(h1));
    h1.lpData = pcm4k;
    h1.dwBufferLength = 4096u;
    h1.dwFlags = WHDR_PREPARED;
    assert(wodMessage(0, WODM_WRITE, dwUser, (DWORD_PTR)&h1, sizeof(h1)) == MMSYSERR_NOERROR);

    /* Sleep 450 ms (> 300 ms!) while hardware position is frozen at 0! */
    usleep(450000);
    MMTIME mmt = { TIME_BYTES, 999u };
    assert(wodMessage(0, WODM_GETPOS, dwUser, (DWORD_PTR)&mmt, sizeof(mmt)) == MMSYSERR_NOERROR);
    assert(mmt.u == 0u);                                    /* NEVER faked progress! */
    assert(g_inst.consumed_out_bytes == 0u);
    assert(g_cb_log.done_cnt == 0u);                        /* NEVER fired fake WOM_DONE! */
    assert((h1.dwFlags & WHDR_INQUEUE) != 0u && (h1.dwFlags & WHDR_DONE) == 0u);

    /* --- Case B: Stall Recovery — hardware advances consumed to 4096 -> completes cleanly once! --- */
    pthread_mutex_lock(&g_mock_ac.mu);
    g_mock_ac.consumed = 4096u;
    g_mock_ac.freeze_hwpos = 0;
    pthread_mutex_unlock(&g_mock_ac.mu);
    for (int w = 0; w < 50 && g_cb_log.done_cnt < 1u; ++w)
        usleep(10000);
    assert(g_cb_log.done_cnt == 1u && g_cb_log.done_order[0] == &h1);
    assert((h1.dwFlags & WHDR_DONE) != 0u && (h1.dwFlags & WHDR_INQUEUE) == 0u);
    assert(wodMessage(0, WODM_GETPOS, dwUser, (DWORD_PTR)&mmt, sizeof(mmt)) == MMSYSERR_NOERROR);
    assert(mmt.u == 4096u);

    /* --- Case C: Short WriteFile (max 1024B per call on 8192B buffer) --- */
    assert(wodMessage(0, WODM_RESET, dwUser, 0, 0) == MMSYSERR_NOERROR);
    pthread_mutex_lock(&g_mock_ac.mu);
    g_mock_ac.max_write_chunk = 1024u;
    g_mock_ac.write_calls = 0u;
    pthread_mutex_unlock(&g_mock_ac.mu);

    BYTE pcm8k[8192];
    for (size_t i = 0; i < sizeof(pcm8k); ++i) pcm8k[i] = (BYTE)(i & 0xffu);
    WAVEHDR h2;
    memset(&h2, 0, sizeof(h2));
    h2.lpData = pcm8k;
    h2.dwBufferLength = 8192u;
    h2.dwFlags = WHDR_PREPARED;
    assert(wodMessage(0, WODM_WRITE, dwUser, (DWORD_PTR)&h2, sizeof(h2)) == MMSYSERR_NOERROR);
    for (int w = 0; w < 80 && g_cb_log.done_cnt < 2u; ++w)
        usleep(10000);
    assert(g_cb_log.done_cnt == 2u && g_cb_log.done_order[1] == &h2);
    assert(g_mock_ac.write_calls == 8u && g_inst.submitted_out_bytes == 8192u);
    assert(memcmp(g_mock_ac.ring, pcm8k, 8192u) == 0); /* Zero bytes lost across 8 short writes! */
    pthread_mutex_lock(&g_mock_ac.mu);
    g_mock_ac.max_write_chunk = 0u;
    pthread_mutex_unlock(&g_mock_ac.mu);

    /* --- Case D: WriteFile failure -> aborts queue once (no hang!), preserves consumed=0, RESET recovers! --- */
    assert(wodMessage(0, WODM_RESET, dwUser, 0, 0) == MMSYSERR_NOERROR);
    pthread_mutex_lock(&g_mock_ac.mu);
    g_mock_ac.fail_write = 1;
    pthread_mutex_unlock(&g_mock_ac.mu);

    WAVEHDR h3, h4;
    memset(&h3, 0, sizeof(h3)); memset(&h4, 0, sizeof(h4));
    h3.lpData = pcm4k; h3.dwBufferLength = 4096u; h3.dwFlags = WHDR_PREPARED;
    h4.lpData = pcm4k; h4.dwBufferLength = 4096u; h4.dwFlags = WHDR_PREPARED;
    assert(wodMessage(0, WODM_WRITE, dwUser, (DWORD_PTR)&h3, sizeof(h3)) == MMSYSERR_NOERROR);
    for (int w = 0; w < 50 && g_cb_log.done_cnt < 3u; ++w)
        usleep(10000);
    assert(g_cb_log.done_cnt == 3u && g_cb_log.done_order[2] == &h3); /* Aborted without hanging! */
    assert(g_inst.submitted_out_bytes == 0u && g_inst.consumed_out_bytes == 0u);
    assert(wodMessage(0, WODM_WRITE, dwUser, (DWORD_PTR)&h4, sizeof(h4)) == MMSYSERR_ERROR);
    assert(wodMessage(0, WODM_GETPOS, dwUser, (DWORD_PTR)&mmt, sizeof(mmt)) == MMSYSERR_ERROR);

    /* WODM_RESET clears io_error WITHOUT firing duplicate WOM_DONE for h3! */
    pthread_mutex_lock(&g_mock_ac.mu);
    g_mock_ac.fail_write = 0;
    pthread_mutex_unlock(&g_mock_ac.mu);
    assert(wodMessage(0, WODM_RESET, dwUser, 0, 0) == MMSYSERR_NOERROR);
    assert(g_cb_log.done_cnt == 3u); /* Still 3 — zero duplicate callback! */

    /* --- Case E: GET_HWPOS query failure -> aborts queue once, GETPOS returns MMSYSERR_ERROR, RESET recovers! --- */
    pthread_mutex_lock(&g_mock_ac.mu);
    g_mock_ac.freeze_hwpos = 1;
    pthread_mutex_unlock(&g_mock_ac.mu);
    h4.dwFlags = WHDR_PREPARED;
    assert(wodMessage(0, WODM_WRITE, dwUser, (DWORD_PTR)&h4, sizeof(h4)) == MMSYSERR_NOERROR);
    usleep(25000);
    pthread_mutex_lock(&g_mock_ac.mu);
    g_mock_ac.fail_hwpos_ioctl = 1;
    pthread_mutex_unlock(&g_mock_ac.mu);
    for (int w = 0; w < 50 && g_cb_log.done_cnt < 4u; ++w)
        usleep(10000);
    assert(g_cb_log.done_cnt == 4u && g_cb_log.done_order[3] == &h4);
    assert(g_inst.consumed_out_bytes == 0u);
    assert(wodMessage(0, WODM_GETPOS, dwUser, (DWORD_PTR)&mmt, sizeof(mmt)) == MMSYSERR_ERROR);

    pthread_mutex_lock(&g_mock_ac.mu);
    g_mock_ac.fail_hwpos_ioctl = 0;
    g_mock_ac.freeze_hwpos = 0;
    pthread_mutex_unlock(&g_mock_ac.mu);
    assert(wodMessage(0, WODM_RESET, dwUser, 0, 0) == MMSYSERR_NOERROR);
    assert(g_cb_log.done_cnt == 4u);

    /* Verify normal PAUSE -> RESTART -> completion & WODM_CLOSE after recovery! */
    h4.dwFlags = WHDR_PREPARED;
    assert(wodMessage(0, WODM_WRITE, dwUser, (DWORD_PTR)&h4, sizeof(h4)) == MMSYSERR_NOERROR);
    assert(wodMessage(0, WODM_CLOSE, dwUser, 0, 0) == WAVERR_STILLPLAYING);
    assert(wodMessage(0, WODM_PAUSE, dwUser, 0, 0) == MMSYSERR_NOERROR);
    usleep(30000);
    assert(wodMessage(0, WODM_RESTART, dwUser, 0, 0) == MMSYSERR_NOERROR);
    for (int w = 0; w < 50 && g_cb_log.done_cnt < 5u; ++w)
        usleep(10000);
    assert(g_cb_log.done_cnt == 5u);
    assert(wodMessage(0, WODM_CLOSE, dwUser, 0, 0) == MMSYSERR_NOERROR);
    assert(g_cb_log.close_cnt == 1u);
    DllMain(NULL, 0u, NULL);

    printf("[PASS] RR13/R17-R19: 450ms stall stays 0 consumed/0 WOM_DONE, stall recovery, 8x short-write, write/query error abort & RESET recovery verified.\n");
}

static void test_full_duplex_mme_interfaces(void)
{
    assert(mxdMessage(0, MXDM_GETNUMDEVS, 0, 0, 0) == 1u);
    assert(auxMessage(0, AUXDM_GETNUMDEVS, 0, 0, 0) == 1u);
    assert(widMessage(0, WIDM_GETNUMDEVS, 0, 0, 0) == 1u);
    assert(modMessage(0, MODM_GETNUMDEVS, 0, 0, 0) == 1u);

    MIXERCAPSW mxc;
    memset(&mxc, 0, sizeof(mxc));
    assert(mxdMessage(0, MXDM_GETDEVCAPS, 0, (DWORD_PTR)&mxc, sizeof(mxc)) == MMSYSERR_NOERROR);
    assert(mxc.cDestinations == 2u);

    MIXERLINEW ml;
    memset(&ml, 0, sizeof(ml));
    ml.cbStruct = sizeof(ml);
    ml.dwDestination = 0u;
    assert(mxdMessage(0, MXDM_GETLINEINFO, 0, (DWORD_PTR)&ml, MIXER_GETLINEINFOF_DESTINATION) == MMSYSERR_NOERROR);
    assert(ml.cConnections == 3u && ml.cControls == 2u);

    MIDIOUTCAPSW moc;
    memset(&moc, 0, sizeof(moc));
    assert(modMessage(0, MODM_GETDEVCAPS, 0, (DWORD_PTR)&moc, sizeof(moc)) == MMSYSERR_NOERROR);
    assert(moc.wVoices >= 16u);

    WAVEINCAPSW wic;
    memset(&wic, 0, sizeof(wic));
    assert(widMessage(0, WIDM_GETDEVCAPS, 0, (DWORD_PTR)&wic, sizeof(wic)) == MMSYSERR_NOERROR);
    assert(wic.wChannels == 2u);

    DWORD_PTR midi_user = 0;
    DWORD_PTR midi_desc[4] = { (DWORD_PTR)0x3001u, 0, 0, 0 };
    assert(modMessage(0, MODM_OPEN, (DWORD_PTR)&midi_user, (DWORD_PTR)midi_desc, 0) == MMSYSERR_NOERROR);
    assert(modMessage(0, MODM_DATA, midi_user, 0x00403C90u, 0) == MMSYSERR_NOERROR); /* Note On C4 */
    assert(modMessage(0, MODM_DATA, midi_user, 0x00003C80u, 0) == MMSYSERR_NOERROR); /* Note Off C4 */
    assert(modMessage(0, MODM_CLOSE, midi_user, 0, 0) == MMSYSERR_NOERROR);

    printf("[PASS] Full-Duplex MME: mxdMessage (2 dests), auxMessage, widMessage (WaveIn) & modMessage (16-ch GM MIDI synth) verified.\n");
}

int main(void)
{
    test_rr10_gtk_idempotency();
    test_rr11_tkip_sbox_256_and_0xbc_vector();
    test_rr13_audio_stall_shortwrite_and_errors();
    test_full_duplex_mme_interfaces();
    return 0;
}

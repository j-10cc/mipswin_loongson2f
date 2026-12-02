/* G2 Direct C Verification Suite for CS5536AC.SYS (RR12 & R06):
 * Compiles live nt-toolchain/cs5536ac.c and records exact hardware I/O port writes
 * to ACC_BM0_CMD (0x20) and ACC_BM0_PRD (0x24), proving BM_CTL_PAUSE == 0x03 (AMD CS5536 §6.3.2.7).
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint32_t off;
    uint32_t width;
    uint32_t val;
} PORT_WRITE_REC;

static PORT_WRITE_REC g_port_log[128];
static uint32_t       g_port_log_cnt = 0u;
static uint8_t        g_acc_regs[128];
static uint32_t       g_mock_bm0_pntr = 0u;

unsigned char host_acc_in8(void *d, uint32_t off)
{
    (void)d;
    return (off < sizeof(g_acc_regs)) ? g_acc_regs[off] : 0u;
}
void host_acc_out8(void *d, uint32_t off, unsigned char v)
{
    (void)d;
    if (off < sizeof(g_acc_regs)) g_acc_regs[off] = v;
    assert(g_port_log_cnt < 128u);
    g_port_log[g_port_log_cnt++] = (PORT_WRITE_REC){ off, 1u, v };
}
unsigned short host_acc_in16(void *d, uint32_t off)
{
    (void)d;
    return (off + 1u < sizeof(g_acc_regs))
        ? (uint16_t)(g_acc_regs[off] | ((uint16_t)g_acc_regs[off + 1u] << 8)) : 0u;
}
void host_acc_out16(void *d, uint32_t off, unsigned short v)
{
    (void)d;
    if (off + 1u < sizeof(g_acc_regs)) {
        g_acc_regs[off]      = (uint8_t)v;
        g_acc_regs[off + 1u] = (uint8_t)(v >> 8);
    }
    assert(g_port_log_cnt < 128u);
    g_port_log[g_port_log_cnt++] = (PORT_WRITE_REC){ off, 2u, v };
}
uint32_t host_acc_in32(void *d, uint32_t off)
{
    (void)d;
    if (off == 0x60u /* ACC_BM0_PNTR */)
        return g_mock_bm0_pntr;
    return 0u;
}
void host_acc_out32(void *d, uint32_t off, uint32_t v)
{
    (void)d;
    assert(g_port_log_cnt < 128u);
    g_port_log[g_port_log_cnt++] = (PORT_WRITE_REC){ off, 4u, v };
}

#include "cs5536ac_host.inc"

/* NT kernel stubs */
NTSTATUS IoCreateDevice(PVOID d, ULONG ex, UNICODE_STRING *n, ULONG t, ULONG c, BOOLEAN e, PVOID *o)
{ (void)d; (void)ex; (void)n; (void)t; (void)c; (void)e; *o = calloc(1, 128); return STATUS_SUCCESS; }
void IoDeleteDevice(PVOID o) { free(o); }
NTSTATUS IoCreateSymbolicLink(UNICODE_STRING *s, UNICODE_STRING *d) { (void)s; (void)d; return STATUS_SUCCESS; }
NTSTATUS IoDeleteSymbolicLink(UNICODE_STRING *s) { (void)s; return STATUS_SUCCESS; }
void IofCompleteRequest(PVOID irp, UCHAR boost) { (void)irp; (void)boost; }
NTSTATUS IoConnectInterrupt(PVOID *io, PVOID sr, PVOID sc, PVOID sl, ULONG v, UCHAR i, UCHAR si,
                            ULONG im, BOOLEAN sh, ULONG af, BOOLEAN fs)
{ (void)sr; (void)sc; (void)sl; (void)v; (void)i; (void)si; (void)im; (void)sh; (void)af; (void)fs;
  *io = (PVOID)(uintptr_t)1u; return STATUS_SUCCESS; }
void IoDisconnectInterrupt(PVOID io) { (void)io; }
void KeInitializeSpinLock(KSPIN_LOCK *l) { *l = 0u; }
void KeAcquireSpinLock(KSPIN_LOCK *l, UCHAR *i) { *l = 1u; *i = 2u; }
void KeReleaseSpinLock(KSPIN_LOCK *l, UCHAR i) { (void)i; *l = 0u; }
PVOID MmAllocateContiguousMemory(ULONG b, PHYSICAL_ADDRESS hi) { (void)hi; return calloc(1, b); }
void MmFreeContiguousMemory(PVOID va) { free(va); }
PHYSICAL_ADDRESS MmGetPhysicalAddress(PVOID va) { PHYSICAL_ADDRESS p = { (ULONG)((uintptr_t)va & 0x0ffff000u), 0 }; return p; }
PVOID MmMapIoSpace(PHYSICAL_ADDRESS pa, ULONG b, ULONG c) { (void)pa; (void)c; return calloc(1, b); }
void MmUnmapIoSpace(PVOID va, ULONG b) { (void)b; free(va); }
ULONG HalGetBusDataByOffset(ULONG t, ULONG b, ULONG s, PVOID buf, ULONG off, ULONG l)
{ (void)t; (void)b; (void)s; (void)off; memset(buf, 0, l); return l; }
ULONG HalSetBusDataByOffset(ULONG t, ULONG b, ULONG s, PVOID buf, ULONG off, ULONG l)
{ (void)t; (void)b; (void)s; (void)buf; (void)off; return l; }
BOOLEAN HalTranslateBusAddress(ULONG i, ULONG b, PHYSICAL_ADDRESS ba, ULONG *sp, PHYSICAL_ADDRESS *tr)
{ (void)i; (void)b; *sp = 1u; *tr = ba; return TRUE; }
ULONG HalGetInterruptVector(ULONG i, ULONG b, ULONG l, ULONG v, UCHAR *irql, ULONG *af)
{ (void)i; (void)b; (void)v; *irql = 5u; *af = 1u; return 0x30u + l; }
void KeStallExecutionProcessor(ULONG us) { (void)us; }

static NTSTATUS send_ac_write(const void *pcm, ULONG len)
{
    UCHAR irp[128], stack[64];
    memset(irp, 0, sizeof(irp));
    memset(stack, 0, sizeof(stack));
    *(const void **)(irp + 0x0cu) = pcm;
    *(PVOID *)(irp + 0x60u)       = stack;
    *(ULONG *)(stack + 0x04u)     = len;
    return AcDispatchWrite(NULL, irp);
}

static NTSTATUS send_ac_ioctl(ULONG code, PVOID buf, ULONG in_len, ULONG out_len)
{
    UCHAR irp[128], stack[64];
    memset(irp, 0, sizeof(irp));
    memset(stack, 0, sizeof(stack));
    *(PVOID *)(irp + 0x0cu)   = buf;
    *(PVOID *)(irp + 0x60u)   = stack;
    *(ULONG *)(stack + 0x04u) = out_len;
    *(ULONG *)(stack + 0x08u) = in_len;
    *(ULONG *)(stack + 0x0cu) = code;
    return AcDispatchIoctl(NULL, irp);
}

int main(void)
{
    memset(&g_ac, 0, sizeof(g_ac));
    memset(g_acc_regs, 0, sizeof(g_acc_regs));
    g_ac.hw_present  = 1u;
    g_ac.sample_rate = 48000u;
    g_ac.io          = g_acc_regs;
    g_ac.dma_va      = calloc(1, DMA_ALLOC_BYTES);
    g_ac.dma_kseg1   = (UCHAR *)g_ac.dma_va;
    g_ac.dma_bus     = 0x04000000u;
    g_mock_bm0_pntr  = g_ac.dma_bus + PLAY_RING_OFF;
    ac97_setup_prd_rings(&g_ac);

    /* 1. PAUSE while stopped -> sets paused=1, writes NOTHING to ACC_BM0_CMD (0x20)! */
    g_port_log_cnt = 0u;
    assert(send_ac_ioctl(IOCTL_CS5536_PAUSE, NULL, 0u, 0u) == STATUS_SUCCESS);
    assert(g_ac.paused == 1u && g_ac.running == 0u && g_ac.started == 0u);
    assert(g_port_log_cnt == 0u);

    /* Clear paused via STOP, then start playback with 4096B PCM write */
    assert(send_ac_ioctl(IOCTL_CS5536_STOP, NULL, 0u, 0u) == STATUS_SUCCESS);
    g_port_log_cnt = 0u;
    UCHAR pcm[4096];
    memset(pcm, 0x11, sizeof(pcm));
    assert(send_ac_write(pcm, sizeof(pcm)) == STATUS_SUCCESS);
    assert(g_ac.started == 1u && g_ac.running == 1u && g_ac.paused == 0u);
    /* Verify start sequence: ACC_BM0_CMD=0x00, ACC_BM0_PRD=dma_bus, ACC_BM0_CMD=0x01 */
    assert(g_port_log_cnt == 3u);
    assert(g_port_log[0].off == ACC_BM0_CMD && g_port_log[0].val == 0x00u);
    assert(g_port_log[1].off == ACC_BM0_PRD && g_port_log[1].val == g_ac.dma_bus);
    assert(g_port_log[2].off == ACC_BM0_CMD && g_port_log[2].val == 0x01u);

    /* 2. Advance hardware BM0 pointer 1024B mid-period, then PAUSE!
     * MUST write exact byte 0x03 (BM_CTL_PAUSE = 11b), NEVER reserved 0x02! */
    g_mock_bm0_pntr = g_ac.dma_bus + 4096u + 1024u;
    g_port_log_cnt = 0u;
    assert(send_ac_ioctl(IOCTL_CS5536_PAUSE, NULL, 0u, 0u) == STATUS_SUCCESS);
    assert(g_ac.paused == 1u && g_ac.running == 0u && g_ac.started == 1u);
    assert(g_ac.hw_consumed_bytes == 1024u);
    assert(g_port_log_cnt == 1u);
    assert(g_port_log[0].off == ACC_BM0_CMD && g_port_log[0].width == 1u && g_port_log[0].val == 0x03u);

    /* 3. Repeated PAUSE while already paused -> idempotent, zero register writes! */
    g_port_log_cnt = 0u;
    assert(send_ac_ioctl(IOCTL_CS5536_PAUSE, NULL, 0u, 0u) == STATUS_SUCCESS);
    assert(g_port_log_cnt == 0u);

    /* 4. RESUME from pause -> writes ONLY ACC_BM0_CMD = 0x01 (does NOT reprogram ACC_BM0_PRD or zero ring!) */
    assert(send_ac_ioctl(IOCTL_CS5536_RESUME, NULL, 0u, 0u) == STATUS_SUCCESS);
    assert(g_ac.paused == 0u && g_ac.running == 1u && g_ac.started == 1u);
    assert(g_port_log_cnt == 1u);
    assert(g_port_log[0].off == ACC_BM0_CMD && g_port_log[0].width == 1u && g_port_log[0].val == 0x01u);

    /* 5. Repeated RESUME while already playing -> idempotent, zero register writes! */
    g_port_log_cnt = 0u;
    assert(send_ac_ioctl(IOCTL_CS5536_RESUME, NULL, 0u, 0u) == STATUS_SUCCESS);
    assert(g_port_log_cnt == 0u);

    /* 6. Advance hardware BM0 pointer to 4096B -> consumed == 4096B cleanly; STOP writes 0x00 */
    g_mock_bm0_pntr = g_ac.dma_bus + 4096u + 0u; /* Wrapped around 64KB? No, +4096 */
    g_mock_bm0_pntr = g_ac.dma_bus + 4096u + 4096u;
    ULONG hwpos[4] = {0};
    assert(send_ac_ioctl(IOCTL_CS5536_GET_HWPOS, hwpos, 0u, sizeof(hwpos)) == STATUS_SUCCESS);
    assert(hwpos[3] == 4096u);

    g_port_log_cnt = 0u;
    assert(send_ac_ioctl(IOCTL_CS5536_STOP, NULL, 0u, 0u) == STATUS_SUCCESS);
    assert(g_port_log_cnt == 1u && g_port_log[0].off == ACC_BM0_CMD && g_port_log[0].val == 0x00u);

    /* 7. Verify Mixer GET/SET round-trip + BM1 Capture Start/Stop + Dual-stream MIDI Open/Write/Close */
    CS5536_MIXER_STATE mx;
    memset(&mx, 0, sizeof(mx));
    mx.master_vol = 0xC000C000u;
    mx.wave_vol = 0xE000E000u;
    mx.midi_vol = 0xD000D000u;
    mx.rec_vol = 0xA000A000u;
    mx.flags = MIX_FLAG_MIC_BOOST_20DB;
    assert(send_ac_ioctl(IOCTL_CS5536_SET_MIXER, &mx, sizeof(mx), 0u) == STATUS_SUCCESS);
    CS5536_MIXER_STATE mx2;
    memset(&mx2, 0, sizeof(mx2));
    assert(send_ac_ioctl(IOCTL_CS5536_GET_MIXER, &mx2, 0u, sizeof(mx2)) == STATUS_SUCCESS);
    assert(mx2.master_vol == 0xC000C000u && mx2.midi_vol == 0xD000D000u && mx2.flags == MIX_FLAG_MIC_BOOST_20DB);

    g_port_log_cnt = 0u;
    assert(send_ac_ioctl(IOCTL_CS5536_REC_START, NULL, 0u, 0u) == STATUS_SUCCESS);
    assert(g_ac.rec_running == 1u);
    assert(send_ac_ioctl(IOCTL_CS5536_REC_STOP, NULL, 0u, 0u) == STATUS_SUCCESS);
    assert(g_ac.rec_running == 0u);

    ULONG sid_midi = 1u;
    assert(send_ac_ioctl(IOCTL_CS5536_PLAY_OPEN, &sid_midi, 4u, 0u) == STATUS_SUCCESS);
    assert((g_ac.play_mask & 2u) != 0u);
    assert(send_ac_ioctl(IOCTL_CS5536_PLAY_CLOSE, &sid_midi, 4u, 0u) == STATUS_SUCCESS);
    assert((g_ac.play_mask & 2u) == 0u);

    free(g_ac.dma_va);
    printf("[PASS] RR12 + Full-Duplex Audio: CS5536 BM0 pause/resume (0x03/0x01), Mixer, BM1 capture & MIDI stream verified.\n");
    return 0;
}

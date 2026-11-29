/* G2 Direct C Verification Suite for USB8089.SYS:
 * Compiles and executes the actual production functions from usb8089_hcd.h, usb8089_msc.h,
 * and usb8089.c to verify RR03, RR04, RR05, RR07, and RR08 (including Section 8.1 Traces #2 & #3).
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "usb8089_defs.h"

USB_M0_DIAG_SHARED g_host_m0_diag;
ULONG              g_host_bonito_pcimap_cfg = 0u;

/* Kernel API mock state */
static ULONG  g_mm_free_calls = 0u;
static ULONG  g_ke_sync_calls = 0u;
static void (*g_on_xfer_lock_hook)(void) = NULL;
static void (*g_on_async_lock_hook)(void) = NULL;
static void (*g_on_stall_hook)(ULONG us) = NULL;
static UCHAR  g_ehci_mmio[256];
static UCHAR  g_ohci_mmio[256];

void host_hc_write32(volatile UCHAR *base, ULONG off, ULONG val)
{
    /* Emulate true EHCI 1.0 Write-1-to-Clear (W1C) on EHCI_USBSTS (op_base + 0x04)
     * and OHCI 1.0 Write-1-to-Clear on OHCI_INTRSTATUS (mmio + 0x0C)! */
    if (base == g_ehci_mmio + 0x20u && off == 0x04u /* EHCI_USBSTS */) {
        ULONG cur = *(volatile ULONG *)(base + off);
        *(volatile ULONG *)(base + off) = cur & ~(val & 0x3fu);
        return;
    }
    if (base == g_ohci_mmio && off == 0x0Cu /* OHCI_INTRSTATUS */) {
        ULONG cur = *(volatile ULONG *)(base + off);
        *(volatile ULONG *)(base + off) = cur & ~(val & 0x7fu);
        return;
    }
    *(volatile ULONG *)(base + off) = val;
}

NTSTATUS IoCreateDevice(PVOID d, ULONG ex, UNICODE_STRING *n, ULONG t, ULONG c, BOOLEAN e, PVOID *o)
{ (void)d; (void)ex; (void)n; (void)t; (void)c; (void)e; *o = calloc(1, 256); return STATUS_SUCCESS; }
void IoDeleteDevice(PVOID o) { free(o); }
NTSTATUS IoCreateSymbolicLink(UNICODE_STRING *s, UNICODE_STRING *d) { (void)s; (void)d; return STATUS_SUCCESS; }
NTSTATUS IoDeleteSymbolicLink(UNICODE_STRING *s) { (void)s; return STATUS_SUCCESS; }
void IofCompleteRequest(PVOID irp, CHAR boost) { (void)irp; (void)boost; }
NTSTATUS IoConnectInterrupt(PVOID *io, PVOID sr, PVOID sc, PVOID sl, ULONG v, UCHAR irql, UCHAR sirql,
                            ULONG im, BOOLEAN sh, ULONG af, BOOLEAN fs)
{ (void)sr; (void)sc; (void)sl; (void)v; (void)irql; (void)sirql; (void)im; (void)sh; (void)af; (void)fs;
  *io = (PVOID)(uintptr_t)0x12345678u; return STATUS_SUCCESS; }
void IoDisconnectInterrupt(PVOID io) { (void)io; }
void IoSetHardErrorOrVerifyDevice(PVOID irp, PVOID dev) { (void)irp; (void)dev; }
NTSTATUS IoRegisterShutdownNotification(PVOID d) { (void)d; return STATUS_SUCCESS; }
void IoUnregisterShutdownNotification(PVOID d) { (void)d; }

void KeInitializeSpinLock(KSPIN_LOCK *l) { *l = 0u; }
void KeAcquireSpinLock(KSPIN_LOCK *l, UCHAR *irql)
{
    *l = 1u;
    *irql = 2u;
    if (g_on_async_lock_hook) {
        void (*fn)(void) = g_on_async_lock_hook;
        g_on_async_lock_hook = NULL;
        fn();
    }
}
void KeReleaseSpinLock(KSPIN_LOCK *l, UCHAR irql) { (void)irql; *l = 0u; }
static ULONG g_irq_mask_depth = 0u;
ULONG host_usb_irq_save_disable(void)
{
    g_ke_sync_calls++;
    g_irq_mask_depth++;
    return 0x2000ff01u;
}
void host_usb_irq_restore(ULONG sr)
{
    assert(sr == 0x2000ff01u && g_irq_mask_depth > 0u);
    g_irq_mask_depth--;
}
void KeInitializeDpc(PVOID d, PVOID fn, PVOID ctx) { (void)d; (void)fn; (void)ctx; }
BOOLEAN KeInsertQueueDpc(PVOID d, PVOID a1, PVOID a2) { (void)d; (void)a1; (void)a2; return TRUE; }
void KeInitializeTimer(PVOID t) { (void)t; }
BOOLEAN KeSetTimer(PVOID t, LARGE_INTEGER due, PVOID dpc) { (void)t; (void)due; (void)dpc; return TRUE; }
BOOLEAN KeCancelTimer(PVOID t) { (void)t; return TRUE; }
void KeInitializeEvent(PVOID ev, ULONG type, BOOLEAN st) { (void)type; ((ULONG *)ev)[0] = st; }
LONG KeSetEvent(PVOID ev, LONG inc, BOOLEAN w) { (void)inc; (void)w; ((ULONG *)ev)[0] = 1u; return 0; }
void KeClearEvent(PVOID ev) { ((ULONG *)ev)[0] = 0u; }
NTSTATUS KeWaitForSingleObject(PVOID obj, ULONG r, CHAR m, BOOLEAN a, LARGE_INTEGER *to)
{
    (void)obj; (void)r; (void)m; (void)a; (void)to;
    if (g_on_xfer_lock_hook) {
        void (*fn)(void) = g_on_xfer_lock_hook;
        g_on_xfer_lock_hook = NULL;
        fn();
    }
    return STATUS_SUCCESS;
}
NTSTATUS KeDelayExecutionThread(CHAR m, BOOLEAN a, LARGE_INTEGER *iv) { (void)m; (void)a; (void)iv; return STATUS_SUCCESS; }
NTSTATUS PsCreateSystemThread(HANDLE *th, ULONG acc, PVOID oa, HANDLE ph, PVOID cid, PVOID fn, PVOID ctx)
{ (void)acc; (void)oa; (void)ph; (void)cid; (void)fn; (void)ctx; *th = (HANDLE)(uintptr_t)1u; return STATUS_SUCCESS; }
NTSTATUS PsTerminateSystemThread(NTSTATUS st) { return st; }
NTSTATUS ObReferenceObjectByHandle(HANDLE h, ULONG a, PVOID t, CHAR m, PVOID *o, PVOID hi)
{ (void)h; (void)a; (void)t; (void)m; (void)hi; *o = (PVOID)(uintptr_t)2u; return STATUS_SUCCESS; }
void ObDereferenceObject(PVOID o) { (void)o; }
NTSTATUS ZwClose(HANDLE h) { (void)h; return STATUS_SUCCESS; }
PVOID MmAllocateContiguousMemory(ULONG bytes, PHYSICAL_ADDRESS hi) { (void)hi; return calloc(1, bytes); }
void MmFreeContiguousMemory(PVOID va) { g_mm_free_calls++; free(va); }
PHYSICAL_ADDRESS MmGetPhysicalAddress(PVOID va) { PHYSICAL_ADDRESS pa = { (ULONG)((uintptr_t)va & 0x0ffff000u), 0 }; return pa; }
PVOID MmMapIoSpace(PHYSICAL_ADDRESS pa, ULONG b, ULONG c) { (void)pa; (void)c; return calloc(1, b); }
void MmUnmapIoSpace(PVOID va, ULONG b) { (void)b; free(va); }
PVOID MmMapLockedPages(PVOID mdl, CHAR m) { (void)mdl; (void)m; return NULL; }
NTSTATUS RtlWriteRegistryValue(ULONG r, const WCHAR *p, const WCHAR *v, ULONG t, PVOID d, ULONG l)
{ (void)r; (void)p; (void)v; (void)t; (void)d; (void)l; return STATUS_SUCCESS; }
PVOID ExAllocatePool(ULONG t, ULONG b) { (void)t; return calloc(1, b); }
void ExFreePool(PVOID p) { free(p); }
ULONG HalGetBusDataByOffset(ULONG t, ULONG b, ULONG s, PVOID buf, ULONG off, ULONG len)
{ (void)t; (void)b; (void)s; (void)off; memset(buf, 0xff, len); return len; }
ULONG HalSetBusDataByOffset(ULONG t, ULONG b, ULONG s, PVOID buf, ULONG off, ULONG len)
{ (void)t; (void)b; (void)s; (void)buf; (void)off; return len; }
BOOLEAN HalTranslateBusAddress(ULONG i, ULONG b, PHYSICAL_ADDRESS ba, ULONG *sp, PHYSICAL_ADDRESS *tr)
{ (void)i; (void)b; *sp = 0u; *tr = ba; return TRUE; }
ULONG HalGetInterruptVector(ULONG i, ULONG b, ULONG l, ULONG v, UCHAR *irql, ULONG *af)
{ (void)i; (void)b; (void)v; *irql = 6u; *af = 1u; return 0x30u + l; }
void KeStallExecutionProcessor(ULONG us) { if (g_on_stall_hook) g_on_stall_hook(us); }

/* Include live USB8089.SYS source wrapped for host clang */
#include "usb8089_host.inc"

static void reset_test_usb_env(void)
{
    memset(&g_usb, 0, sizeof(g_usb));
    memset(g_hid, 0, sizeof(g_hid));
    memset(g_hid_pumps, 0, sizeof(g_hid_pumps));
    memset(g_msc, 0, sizeof(g_msc));
    memset(g_ehci_mmio, 0, sizeof(g_ehci_mmio));
    memset(g_ohci_mmio, 0, sizeof(g_ohci_mmio));
    g_mm_free_calls = 0u;
    g_ke_sync_calls = 0u;
    g_on_xfer_lock_hook = NULL;
    g_on_async_lock_hook = NULL;
    g_on_stall_hook = NULL;

    g_usb.hc_count = 2u;

    /* HC 0: EHCI */
    USB_HC *ehci = &g_usb.hcs[0];
    ehci->present     = 1u;
    ehci->type        = HC_TYPE_EHCI;
    ehci->index       = 0u;
    ehci->irq_level   = 39u;
    ehci->irq_obj     = (PVOID)(uintptr_t)0xE4C10001u;
    ehci->operational = 1u;
    ehci->mmio        = g_ehci_mmio;
    ehci->mmio_size   = sizeof(g_ehci_mmio);
    g_ehci_mmio[0]    = 0x20u; /* CAPLENGTH = 0x20 */
    ehci->op_base     = g_ehci_mmio + 0x20u;
    ehci->dma_va      = calloc(1, HC_DMA_BYTES);
    ehci->dma_kseg1   = (UCHAR *)ehci->dma_va;
    ehci->dma_bus     = 0x01000000u;
    EHCI_QH *ahead = (EHCI_QH *)(ehci->dma_kseg1 + 0x0000u);
    ahead->horiz_link = ehci->dma_bus | EHCI_LP_TYPE_QH;
    ahead->ep_char    = (1u << 15);
    ahead->token      = EHCI_QTD_HALTED;
    EHCI_QH *phead = (EHCI_QH *)(ehci->dma_kseg1 + 0x0100u);
    phead->horiz_link = EHCI_LP_TERMINATE;
    phead->token      = EHCI_QTD_HALTED;
    for (ULONG s = 0u; s < HC_MAX_ASYNC_PIPES; ++s) {
        EHCI_QH *sqh = (EHCI_QH *)(ehci->dma_kseg1 + 0x2000u + s * 128u);
        sqh->horiz_link = ehci->dma_bus | EHCI_LP_TYPE_QH;
        sqh->token      = EHCI_QTD_HALTED;
    }

    /* HC 1: OHCI */
    USB_HC *ohci = &g_usb.hcs[1];
    ohci->present     = 1u;
    ohci->type        = HC_TYPE_OHCI;
    ohci->index       = 1u;
    ohci->irq_level   = 11u;
    ohci->irq_obj     = (PVOID)(uintptr_t)0x04C10001u;
    ohci->operational = 1u;
    ohci->mmio        = g_ohci_mmio;
    ohci->mmio_size   = sizeof(g_ohci_mmio);
    *(ULONG *)(g_ohci_mmio + OHCI_REVISION) = 0x10u;
    *(ULONG *)(g_ohci_mmio + OHCI_CONTROL)  = OHCI_CTRL_HCFS_OPER | OHCI_CTRL_PLE;
    ohci->dma_va      = calloc(1, HC_DMA_BYTES);
    ohci->dma_kseg1   = (UCHAR *)ohci->dma_va;
    ohci->dma_bus     = 0x02000000u;
}

static void free_test_usb_env(void)
{
    for (ULONG i = 0u; i < 2u; ++i) {
        free(g_usb.hcs[i].dma_va);
        g_usb.hcs[i].dma_va = NULL;
    }
}

/* ============================================================================
 * 1. RR03: Hardware Ownership & Stop/Reset Quarantine (incl. Section 8.1 Traces #2 & #3)
 * ============================================================================ */
static void stall_clear_ass_on_ase_off(ULONG us)
{
    (void)us;
    USB_HC *ehci = &g_usb.hcs[0];
    ULONG cmd = hc_read32(ehci->op_base, EHCI_USBCMD);
    if (!(cmd & EHCI_CMD_ASE)) {
        *(volatile ULONG *)(ehci->op_base + EHCI_USBSTS) &= ~EHCI_STS_ASS;
    }
}

static void test_rr03_dma_ownership_and_quarantine(void)
{
    /* --- Trace #2 (Section 8.1): EHCI ASS=1, IAA=0, HALT=0 fixed -> NEVER FREE at 50 or 1000 ticks! --- */
    reset_test_usb_env();
    USB_HC *ehci = &g_usb.hcs[0];
    hc_write32(ehci->op_base, EHCI_USBCMD, EHCI_CMD_RS | EHCI_CMD_ASE | EHCI_CMD_PSE);
    *(volatile ULONG *)(ehci->op_base + EHCI_USBSTS) = EHCI_STS_ASS; /* ASS stuck 1, IAA=0, HALT=0 */

    g_usb.devs[0].active = 1u; g_usb.devs[0].generation = 1u; g_usb.devs[0].hc_idx = 0u;
    g_usb.devs[0].usb_addr = 2u; g_usb.devs[0].speed = USB_SPEED_HIGH;
    UCHAR dummy_buf[64] = {0};
    assert(usb_async_pipe_start(&g_usb.devs[0], 1u, 1u, 0x81u, 512u, 0u, dummy_buf, 64u, 0, 0) == STATUS_SUCCESS);
    assert(ehci->async_pipes[0].in_use == PIPE_STATE_ACTIVE);

    usb_unlink_pipe_locked(ehci, &ehci->async_pipes[0]);
    assert(ehci->async_pipes[0].in_use == PIPE_STATE_UNLINKING);

    for (ULONG tick = 1u; tick <= 250u; ++tick) {
        usb_reclaim_unlinking_locked(ehci, 1u);
        assert(ehci->async_pipes[0].in_use != PIPE_STATE_FREE);
    }
    assert(ehci->async_pipes[0].in_use == PIPE_STATE_QUARANTINED);
    assert(ehci->dma_quarantined == 1u && ehci->operational == 0u);

    /* Teardown on quarantined HC MUST NOT call MmFreeContiguousMemory! */
    PVOID saved_ehci_dma = ehci->dma_va;
    PVOID saved_ohci_dma = g_usb.hcs[1].dma_va;
    ehci->mmio = NULL; g_usb.hcs[1].mmio = NULL; /* avoid freeing static g_ehci_mmio */
    Usb8089Teardown();
    assert(g_mm_free_calls == 1u); /* Only healthy OHCI freed, quarantined EHCI NOT freed! */
    free(saved_ehci_dma);
    (void)saved_ohci_dma;

    /* --- Trace #3 (Section 8.1): OHCI FMNUMBER=0x1234 fixed, HCFS=OPER, HCR stuck -> NEVER FREE! --- */
    reset_test_usb_env();
    USB_HC *ohci = &g_usb.hcs[1];
    hc_write32(ohci->mmio, OHCI_FMNUMBER, 0x1234u);
    hc_write32(ohci->mmio, OHCI_CONTROL, OHCI_CTRL_HCFS_OPER | OHCI_CTRL_PLE);

    g_usb.devs[0].active = 1u; g_usb.devs[0].generation = 1u; g_usb.devs[0].hc_idx = 1u;
    g_usb.devs[0].usb_addr = 3u; g_usb.devs[0].speed = USB_SPEED_FULL;
    assert(usb_async_pipe_start(&g_usb.devs[0], 1u, 1u, 0x81u, 64u, 1u, dummy_buf, 8u, 0, 0) == STATUS_SUCCESS);
    usb_unlink_pipe_locked(ohci, &ohci->async_pipes[0]);
    assert(ohci->async_pipes[0].in_use == PIPE_STATE_UNLINKING);

    for (ULONG tick = 1u; tick <= 100u; ++tick) {
        usb_reclaim_unlinking_locked(ohci, 1u);
        assert(ohci->async_pipes[0].in_use != PIPE_STATE_FREE);
    }
    assert(ohci->async_pipes[0].in_use == PIPE_STATE_QUARANTINED);
    assert(ohci->dma_quarantined == 1u && ohci->operational == 0u);
    free_test_usb_env();

    /* --- Delayed IAA confirmation (tick 25) & Stop-Success (ASS clears to 0 at tick 50) --- */
    reset_test_usb_env();
    ehci = &g_usb.hcs[0];
    hc_write32(ehci->op_base, EHCI_USBCMD, EHCI_CMD_RS | EHCI_CMD_ASE);
    *(volatile ULONG *)(ehci->op_base + EHCI_USBSTS) = EHCI_STS_ASS;
    g_usb.devs[0].active = 1u; g_usb.devs[0].generation = 1u; g_usb.devs[0].hc_idx = 0u;
    g_usb.devs[0].usb_addr = 2u; g_usb.devs[0].speed = USB_SPEED_HIGH;
    assert(usb_async_pipe_start(&g_usb.devs[0], 1u, 1u, 0x81u, 512u, 0u, dummy_buf, 64u, 0, 0) == STATUS_SUCCESS);
    usb_unlink_pipe_locked(ehci, &ehci->async_pipes[0]);
    for (ULONG tick = 1u; tick <= 24u; ++tick) {
        usb_reclaim_unlinking_locked(ehci, 1u);
        assert(ehci->async_pipes[0].in_use == PIPE_STATE_UNLINKING);
    }
    /* Delayed IAA arrives at tick 25 -> cleanly becomes FREE! */
    *(volatile ULONG *)(ehci->op_base + EHCI_USBSTS) = EHCI_STS_ASS | EHCI_STS_IAA;
    usb_reclaim_unlinking_locked(ehci, 1u);
    assert(ehci->async_pipes[0].in_use == PIPE_STATE_FREE && ehci->dma_quarantined == 0u);

    /* Now test no-IAA timeout where controlled schedule stop SUCCEEDS (ASS clears when ASE clears) */
    assert(usb_async_pipe_start(&g_usb.devs[0], 1u, 1u, 0x81u, 512u, 0u, dummy_buf, 64u, 0, 0) == STATUS_SUCCESS);
    usb_unlink_pipe_locked(ehci, &ehci->async_pipes[0]);
    g_on_stall_hook = stall_clear_ass_on_ase_off;
    for (ULONG tick = 1u; tick <= 50u; ++tick)
        usb_reclaim_unlinking_locked(ehci, 1u);
    assert(ehci->async_pipes[0].in_use == PIPE_STATE_FREE && ehci->dma_quarantined == 0u);

    /* Sync transfer (usb_ehci_sync_xfer) where ASS refuses to clear -> quarantines HC & returns IO_DEVICE_ERROR */
    g_on_stall_hook = NULL;
    hc_write32(ehci->op_base, EHCI_USBCMD, EHCI_CMD_RS | EHCI_CMD_ASE);
    *(volatile ULONG *)(ehci->op_base + EHCI_USBSTS) = EHCI_STS_ASS;
    USB_SETUP_PKT sp = { 0x80u, 0x06u, 0x0100u, 0u, 8u };
    NTSTATUS sync_st = usb_ehci_sync_xfer(ehci, &g_usb.devs[0], 0u, 1u, 1u, &sp, dummy_buf, 8u, 0, 4u);
    assert(sync_st == STATUS_IO_DEVICE_ERROR);
    assert(ehci->dma_quarantined == 1u && ehci->operational == 0u);
    assert(ehci->iaa_completed_gen < ehci->iaa_queued_gen); /* Never faked IAA completion! */

    /* Init reset failure (HCRESET stuck) -> quarantines HC! */
    ehci->dma_quarantined = 0u;
    *(volatile ULONG *)(ehci->op_base + EHCI_USBSTS) = EHCI_STS_HALT;
    /* Since KeStallExecutionProcessor won't clear EHCI_CMD_HCRESET in passive array, init must fail & quarantine! */
    assert(usb_ehci_init_hw(ehci) == FALSE);
    assert(ehci->dma_quarantined == 1u);
    free_test_usb_env();

    printf("[PASS] RR03: EHCI stuck-ASS & OHCI fixed-FMNUMBER never free DMA; delayed IAA, stop-success, stop-fail quarantine & zero unsafe MmFreeContiguousMemory verified.\n");
}

/* ============================================================================
 * 2. RR04: DIRQL-Deduplicated IAA Doorbell Batching & Stale-IAA Protection
 * ============================================================================ */
static void test_rr04_dirql_iaa_dedup_and_batches(void)
{
    reset_test_usb_env();
    USB_HC *ehci = &g_usb.hcs[0];
    hc_write32(ehci->op_base, EHCI_USBCMD, EHCI_CMD_RS | EHCI_CMD_ASE);
    hc_write32(ehci->op_base, EHCI_USBINTR, EHCI_STS_IAA | EHCI_STS_INT);
    *(volatile ULONG *)(ehci->op_base + EHCI_USBSTS) = EHCI_STS_ASS | EHCI_STS_IAA; /* Stale pending IAA=1 */

    g_usb.devs[0].active = 1u; g_usb.devs[0].generation = 1u; g_usb.devs[0].hc_idx = 0u;
    g_usb.devs[0].usb_addr = 2u; g_usb.devs[0].speed = USB_SPEED_HIGH;
    UCHAR b0[32] = {0}, b1[32] = {0}, b2[32] = {0};

    assert(usb_async_pipe_start(&g_usb.devs[0], 1u, 1u, 0x81u, 512u, 0u, b0, 32u, 0, 0) == STATUS_SUCCESS);
    assert(usb_async_pipe_start(&g_usb.devs[0], 1u, 1u, 0x82u, 512u, 0u, b1, 32u, 0, 0) == STATUS_SUCCESS);
    assert(usb_async_pipe_start(&g_usb.devs[0], 1u, 1u, 0x83u, 512u, 0u, b2, 32u, 0, 0) == STATUS_SUCCESS);

    /* Unlink pipe 0 while stale IAA=1 was pending -> stale IAA MUST NOT satisfy batch 1! */
    usb_unlink_pipe_locked(ehci, &ehci->async_pipes[0]);
    assert(ehci->async_pipes[0].unlink_tag == 1u);
    assert(ehci->iaa_completed_gen == 0u && ehci->iaa_doorbell_gen == 1u);
    usb_reclaim_unlinking_locked(ehci, 0u);
    assert(ehci->async_pipes[0].in_use == PIPE_STATE_UNLINKING); /* Stale IAA did NOT free batch 1! */

    /* While batch 1 is in flight, unlink pipes 1 and 2 -> both get assigned to batch 2! */
    usb_unlink_pipe_locked(ehci, &ehci->async_pipes[1]);
    usb_unlink_pipe_locked(ehci, &ehci->async_pipes[2]);
    assert(ehci->async_pipes[1].unlink_tag == 2u && ehci->async_pipes[2].unlink_tag == 2u);

    /* Hardware asserts ONE IAA for batch 1; interleave BOTH Usb8089Isr AND usb_ehci_iaa_op(POLL) + reclaim! */
    *(volatile ULONG *)(ehci->op_base + EHCI_USBSTS) = EHCI_STS_ASS | EHCI_STS_IAA;
    assert(Usb8089Isr(ehci->irq_obj, (PVOID)(uintptr_t)ehci->irq_level) == TRUE);
    (void)usb_ehci_iaa_op(ehci, USB_IAA_OP_POLL);
    (void)Usb8089Isr(ehci->irq_obj, (PVOID)(uintptr_t)ehci->irq_level);
    usb_reclaim_unlinking_locked(ehci, 0u);

    /* Batch 1 MUST be completed ONCE (iaa_completed_gen == 1), freeing ONLY pipe 0 while keeping pipes 1 & 2 UNLINKING! */
    assert(ehci->iaa_completed_gen == 1u);
    assert(ehci->iaa_doorbell_gen == 2u); /* Next doorbell batch 2 auto-chained! */
    assert((hc_read32(ehci->op_base, EHCI_USBCMD) & EHCI_CMD_IAAD) != 0u);
    assert(ehci->async_pipes[0].in_use == PIPE_STATE_FREE);
    assert(ehci->async_pipes[1].in_use == PIPE_STATE_UNLINKING);
    assert(ehci->async_pipes[2].in_use == PIPE_STATE_UNLINKING);
    assert(g_ke_sync_calls > 0u);

    /* Now second hardware IAA arrives (polled first, then ISR runs!) -> completes batch 2 once! */
    *(volatile ULONG *)(ehci->op_base + EHCI_USBSTS) = EHCI_STS_ASS | EHCI_STS_IAA;
    usb_reclaim_unlinking_locked(ehci, 0u);
    (void)Usb8089Isr(ehci->irq_obj, (PVOID)(uintptr_t)ehci->irq_level);
    assert(ehci->iaa_completed_gen == 2u);
    assert(ehci->async_pipes[1].in_use == PIPE_STATE_FREE);
    assert(ehci->async_pipes[2].in_use == PIPE_STATE_FREE);
    assert(g_irq_mask_depth == 0u);

    /* Idle fast-exit check: when zero pipes are UNLINKING, 100 Hz reaper must perform 0 IRQ-mask/MMIO ops! */
    ULONG prev_sync = g_ke_sync_calls;
    for (ULONG idle = 0u; idle < 200u; ++idle)
        usb_reclaim_unlinking_locked(ehci, 1u);
    assert(g_ke_sync_calls == prev_sync && g_irq_mask_depth == 0u);

    free_test_usb_env();
    printf("[PASS] RR04: CP0 Status.IE DIRQL IAA deduplication, stale-IAA rejection, multi-batch chaining & idle fast-exit verified.\n");
}

/* ============================================================================
 * 3. RR05: Immutable Handle Generation Across Mid-Call Same-Slot Hotplug & Mode Switch
 * ============================================================================ */
static void hotplug_replace_slot0_cb(void)
{
    /* Simulate detach of gen 1 + attach of gen 2 in the EXACT SAME devs[0] slot between handle decode and lock! */
    g_usb.devs[0].active     = 1u;
    g_usb.devs[0].generation = 2u;
    g_usb.devs[0].hc_idx     = 0u;
    g_usb.devs[0].usb_addr   = 9u;
    g_usb.devs[0].speed      = USB_SPEED_HIGH;
    g_usb.devs[0].vid        = 0x0bdau;
    g_usb.devs[0].pid        = 0x8189u;
    g_usb.gen_counter        = 2u;
}

static void test_rr05_immutable_handle_generation(void)
{
    reset_test_usb_env();
    USB_HC *ehci = &g_usb.hcs[0];
    hc_write32(ehci->op_base, EHCI_USBCMD, EHCI_CMD_RS | EHCI_CMD_ASE);

    g_usb.gen_counter        = 1u;
    g_usb.devs[0].active     = 1u;
    g_usb.devs[0].generation = 1u;
    g_usb.devs[0].hc_idx     = 0u;
    g_usb.devs[0].usb_addr   = 4u;
    g_usb.devs[0].speed      = USB_SPEED_HIGH;
    g_usb.devs[0].vid        = 0x0bdau;
    g_usb.devs[0].pid        = 0x8189u;

    ULONG h_gen1 = Usb8089FindDevice(0x0bdau, 0x8189u, 0u);
    assert(h_gen1 != 0u);

    /* 1. Replace slot 0 with gen 2 INSIDE KeWaitForSingleObject(&hc->xfer_lock) AFTER Usb8089ControlTransfer starts! */
    UCHAR buf[16] = {0};
    ULONG act = 0u;
    g_on_xfer_lock_hook = hotplug_replace_slot0_cb;
    NTSTATUS st = Usb8089ControlTransfer(h_gen1, 0x80u, 0x06u, 0x0100u, 0u, buf, 8u, &act);
    assert(st == STATUS_DEVICE_NOT_CONNECTED);

    /* 2. Reset back to gen 1, then replace slot 0 with gen 2 INSIDE Usb8089BulkTransfer! */
    g_usb.devs[0].generation = 1u; g_usb.devs[0].usb_addr = 4u;
    g_on_xfer_lock_hook = hotplug_replace_slot0_cb;
    st = Usb8089BulkTransfer(h_gen1, 0x81u, buf, 8u, &act, 50u);
    assert(st == STATUS_DEVICE_NOT_CONNECTED);

    /* 3. Reset back to gen 1, then replace slot 0 with gen 2 INSIDE KeAcquireSpinLock(&async_lock) on SubmitAsyncBulk! */
    g_usb.devs[0].generation = 1u; g_usb.devs[0].usb_addr = 4u;
    g_on_async_lock_hook = hotplug_replace_slot0_cb;
    st = Usb8089SubmitAsyncBulk(h_gen1, 0x81u, buf, 8u, 0, 0);
    assert(st == STATUS_DEVICE_NOT_CONNECTED);
    assert(ehci->async_pipes[0].in_use == PIPE_STATE_FREE); /* Zero leaked descriptors! */

    /* 4. New handle h_gen2 submits an active async pipe on slot 0; Usb8089CancelEndpoint(h_gen1) MUST NOT cancel gen 2! */
    ULONG h_gen2 = Usb8089FindDevice(0x0bdau, 0x8189u, 0u);
    assert(h_gen2 != 0u && h_gen2 != h_gen1);
    assert(Usb8089SubmitAsyncBulk(h_gen2, 0x81u, buf, 8u, 0, 0) == STATUS_SUCCESS);
    assert(ehci->async_pipes[0].in_use == PIPE_STATE_ACTIVE);

    Usb8089CancelEndpoint(h_gen1, 0x81u); /* Stale handle! */
    assert(ehci->async_pipes[0].in_use == PIPE_STATE_ACTIVE); /* Gen 2 pipe untouched! */

    Usb8089CancelEndpoint(h_gen2, 0x81u); /* Matching generation handle! */
    assert(ehci->async_pipes[0].in_use != PIPE_STATE_ACTIVE);

    free_test_usb_env();
    printf("[PASS] RR05: Mid-call same-slot hotplug race rejected across Control, Bulk, AsyncBulk & CancelEndpoint.\n");
}

/* ============================================================================
 * 4. RR07 + RR08: BOT Data-Stage/Residue Validation & Kernel Media Lease Invalidation
 * ============================================================================ */
typedef struct {
    UCHAR    expect_op;
    NTSTATUS force_data_st;
    ULONG    force_data_act;
    ULONG    force_residue;
    UCHAR    force_csw_status;
    UCHAR    sense_key;
    UCHAR    sense_asc;
    UCHAR    short_inquiry_len;
    UCHAR   *media_img;
    ULONG    media_sectors;
    ULONG    write_count;
} BOT_SIM;

static BOT_SIM g_bot;

/* Intercept synchronous OHCI xfer on HC 1 to emulate exact BOT CBW / Data / CSW wire behavior! */
static NTSTATUS bot_sim_ohci_xfer(USB_HC *hc, USB_DEV *dev, UCHAR ep_num, UCHAR is_ctrl,
                                  UCHAR is_in, const USB_SETUP_PKT *setup,
                                  PVOID data_buf, ULONG data_len, ULONG *actual_out,
                                  ULONG timeout_ms)
{
    (void)hc; (void)dev; (void)ep_num; (void)setup; (void)timeout_ms;
    static USB_MSC_CBW last_cbw;
    static int phase = 0; /* 0 = CBW, 1 = Data/CSW, 2 = CSW */

    if (is_ctrl) {
        if (actual_out) *actual_out = data_len;
        return STATUS_SUCCESS;
    }
    if (!is_in && data_len == 31u) {
        memcpy(&last_cbw, data_buf, 31u);
        phase = (last_cbw.dCBWDataTransferLength > 0u) ? 1 : 2;
        if (actual_out) *actual_out = 31u;
        return STATUS_SUCCESS;
    }
    if (phase == 1) {
        phase = 2;
        UCHAR op = last_cbw.CBWCB[0];
        if (g_bot.expect_op && op == g_bot.expect_op) {
            if (actual_out) *actual_out = g_bot.force_data_act;
            return g_bot.force_data_st;
        }
        if (op == 0x12u) { /* INQUIRY */
            ULONG n = g_bot.short_inquiry_len ? g_bot.short_inquiry_len : data_len;
            memset(data_buf, 0, data_len);
            ((UCHAR *)data_buf)[0] = 0x00u;
            ((UCHAR *)data_buf)[1] = 0x80u; /* Removable */
            if (n >= 16u) memcpy((UCHAR *)data_buf + 8, "YEELOONGSDCARD  ", 16);
            if (actual_out) *actual_out = n;
            return STATUS_SUCCESS;
        }
        if (op == 0x03u) { /* REQUEST SENSE */
            memset(data_buf, 0, data_len);
            ((UCHAR *)data_buf)[2]  = g_bot.sense_key;
            ((UCHAR *)data_buf)[12] = g_bot.sense_asc;
            if (actual_out) *actual_out = data_len;
            return STATUS_SUCCESS;
        }
        if (op == 0x25u) { /* READ CAPACITY(10) */
            UCHAR *p = (UCHAR *)data_buf;
            ULONG last = g_bot.media_sectors - 1u;
            p[0] = (UCHAR)(last >> 24); p[1] = (UCHAR)(last >> 16);
            p[2] = (UCHAR)(last >> 8);  p[3] = (UCHAR)last;
            p[4] = 0; p[5] = 0; p[6] = 2; p[7] = 0; /* 512B */
            if (actual_out) *actual_out = 8u;
            return STATUS_SUCCESS;
        }
        if (op == 0x1Au) { /* MODE SENSE(6) */
            memset(data_buf, 0, data_len);
            if (actual_out) *actual_out = 4u;
            return STATUS_SUCCESS;
        }
        if ((op == 0x28u || op == 0x2Au) && g_bot.media_img) {
            if (g_bot.sense_key == 0x06u) {
                if (actual_out) *actual_out = 0u;
                return STATUS_SUCCESS;
            }
            ULONG lba = ((ULONG)last_cbw.CBWCB[2] << 24) | ((ULONG)last_cbw.CBWCB[3] << 16) |
                        ((ULONG)last_cbw.CBWCB[4] << 8)  | (ULONG)last_cbw.CBWCB[5];
            if (op == 0x28u) {
                memcpy(data_buf, g_bot.media_img + (size_t)lba * 512u, data_len);
            } else {
                memcpy(g_bot.media_img + (size_t)lba * 512u, data_buf, data_len);
                g_bot.write_count++;
            }
            if (actual_out) *actual_out = data_len;
            return STATUS_SUCCESS;
        }
        if (actual_out) *actual_out = data_len;
        return STATUS_SUCCESS;
    }
    /* CSW stage */
    phase = 0;
    USB_MSC_CSW csw;
    csw.dCSWSignature = MSC_CSW_SIG;
    csw.dCSWTag       = last_cbw.dCBWTag;
    UCHAR op = last_cbw.CBWCB[0];
    if (g_bot.expect_op && op == g_bot.expect_op) {
        csw.dCSWDataResidue = g_bot.force_residue;
        csw.bCSWStatus      = g_bot.force_csw_status;
    } else if (op == 0x12u && g_bot.short_inquiry_len) {
        csw.dCSWDataResidue = last_cbw.dCBWDataTransferLength - g_bot.short_inquiry_len;
        csw.bCSWStatus      = 0u;
    } else if (op != 0x03u && g_bot.sense_key != 0u) {
        csw.dCSWDataResidue = last_cbw.dCBWDataTransferLength;
        csw.bCSWStatus      = 1u; /* CHECK CONDITION */
    } else {
        csw.dCSWDataResidue = 0u;
        csw.bCSWStatus      = 0u;
    }
    memcpy(data_buf, &csw, 13u);
    if (actual_out) *actual_out = 13u;
    return STATUS_SUCCESS;
}

static NTSTATUS call_ctrl_ioctl(PVOID file_obj, ULONG code, PVOID buf, ULONG in_len, ULONG out_len, ULONG *info_out)
{
    UCHAR irp[128];
    UCHAR stack[64];
    memset(irp, 0, sizeof(irp));
    memset(stack, 0, sizeof(stack));
    *(PVOID *)(irp + 0x0cu) = buf;
    *(PVOID *)(irp + 0x60u) = stack;
    *(ULONG *)(stack + 0x04u) = out_len;
    *(ULONG *)(stack + 0x08u) = in_len;
    *(ULONG *)(stack + 0x0cu) = code;
    *(PVOID *)(stack + 0x18u) = file_obj;
    NTSTATUS st = usb_ctrl_ioctl(irp);
    if (info_out) *info_out = *(ULONG *)(irp + 0x1cu);
    return st;
}

static void format_mini_vbr(UCHAR *disk, ULONG sectors, int fat32, UCHAR tag_byte)
{
    memset(disk, 0, (size_t)sectors * 512u);
    disk[0] = 0xEBu; disk[1] = 0x58u; disk[2] = 0x90u;
    memcpy(disk + 3, "MSDOS5.0", 8);
    disk[11] = 0x00u; disk[12] = 0x02u; /* 512 bps */
    disk[13] = 1u;                      /* 1 spc */
    disk[14] = 1u; disk[15] = 0u;       /* rsvd */
    disk[16] = 2u;                      /* 2 FATs */
    if (fat32) {
        disk[22] = 0u; disk[23] = 0u;   /* FATSz16 = 0 */
        disk[36] = 8u;                  /* FATSz32 = 8 */
        memcpy(disk + 0x52, "FAT32   ", 8);
    } else {
        disk[17] = 0x00u; disk[18] = 0x02u;
        disk[22] = 8u;    disk[23] = 0u; /* FATSz16 = 8 */
        memcpy(disk + 0x36, "FAT16   ", 8);
    }
    disk[32] = (UCHAR)sectors;
    disk[33] = (UCHAR)(sectors >> 8);
    disk[67] = tag_byte; /* Volume serial / content distinguisher */
    disk[510] = 0x55u; disk[511] = 0xAAu;
}

static void ohci_hw_step(ULONG us)
{
    (void)us;
    USB_HC *ohci = &g_usb.hcs[1];
    ULONG fn = (hc_read32(ohci->mmio, OHCI_FMNUMBER) + 1u) & 0xffffu;
    hc_write32(ohci->mmio, OHCI_FMNUMBER, fn);
    ULONG ctrl = hc_read32(ohci->mmio, OHCI_CONTROL);
    if ((ctrl & (OHCI_CTRL_CLE | OHCI_CTRL_BLE)) == 0u)
        return;
    OHCI_ED *ed = (OHCI_ED *)(ohci->dma_kseg1 + 0x0200u);
    if (ed->info & OHCI_ED_SKIP)
        return;
    UCHAR ep_num = (UCHAR)((ed->info >> 7) & 0xfu);
    UCHAR is_ctrl = (ctrl & OHCI_CTRL_CLE) ? 1u : 0u;
    if (is_ctrl) {
        ed->headp = ed->tailp;
        OHCI_TD *tds = (OHCI_TD *)(ohci->dma_kseg1 + 0x0240u);
        tds[0].info &= 0x0fffffffu;
        tds[1].info &= 0x0fffffffu;
        return;
    }
    OHCI_TD *td = (OHCI_TD *)(ohci->dma_kseg1 + 0x0240u);
    if ((ed->headp & ~0xfu) == (ed->tailp & ~0xfu))
        return;
    UCHAR is_in = ((td->info >> 19) & 3u) == 2u ? 1u : 0u;
    ULONG len = (td->cbp == 0u) ? 0u : (td->be - td->cbp + 1u);
    UCHAR *bounce = ohci->dma_kseg1 + HC_SYNC_BUF_OFF;
    ULONG act = 0u;
    NTSTATUS st = bot_sim_ohci_xfer(ohci, &g_usb.devs[0], ep_num, 0u, is_in, 0, bounce, len, &act, 100u);
    if (st != STATUS_SUCCESS) {
        td->info = (td->info & 0x0fffffffu) | (4u << 28); /* CC_STALL */
        ed->headp = ed->tailp | 1u; /* Halted */
    } else {
        td->info &= 0x0fffffffu;
        if (act >= len) {
            td->cbp = 0u;
        } else {
            td->cbp = td->cbp + act;
        }
        ed->headp = ed->tailp;
    }
}

static void test_rr07_rr08_bot_and_media_lease(void)
{
    reset_test_usb_env();
    for (ULONG sl = 0u; sl < USB8089_MAX_SLOTS; ++sl)
        KeInitializeEvent(&g_msc[sl].io_lock, 1u, TRUE);

    UCHAR card_a[128 * 512], card_b[128 * 512], card_fat16[128 * 512];
    format_mini_vbr(card_a, 128u, 1, 0xA1u);
    format_mini_vbr(card_b, 128u, 1, 0xB2u); /* Identical capacity (128 secs), different FAT32 content! */
    format_mini_vbr(card_fat16, 128u, 0, 0x16u);

    /* Set up MSC slot 0 bound to dev 0 on HC 1, and drive OHCI TDs via g_on_stall_hook! */
    g_usb.devs[0].active     = 1u;
    g_usb.devs[0].generation = 1u;
    g_usb.devs[0].hc_idx     = 1u;
    g_usb.devs[0].usb_addr   = 5u;
    g_usb.devs[0].speed      = USB_SPEED_FULL;
    g_usb.devs[0].ep0_mps    = 64u;
    g_usb.devs[0].vid        = 0x0bdau;
    g_usb.devs[0].pid        = 0x0158u;
    g_usb.devs[0].num_ifcs   = 1u;
    g_usb.devs[0].ifcs[0].ifc_class = 0x08u;
    g_usb.devs[0].ifcs[0].ifc_proto = 0x50u;
    g_usb.devs[0].ifcs[0].ep_in     = 0x81u;
    g_usb.devs[0].ifcs[0].ep_out    = 0x02u;
    g_usb.devs[0].ifcs[0].ep_in_mps = 64u;
    g_usb.devs[0].ifcs[0].ep_out_mps= 64u;

    memset(&g_bot, 0, sizeof(g_bot));
    g_bot.media_img     = card_a;
    g_bot.media_sectors = 128u;
    g_on_stall_hook     = ohci_hw_step;

    /* Attach MSC device on slot 0 using short 18-byte INQUIRY reply (RR08 compatibility check!) */
    g_bot.short_inquiry_len = 18u;
    usb_msc_on_device_attach(0u);
    g_bot.short_inquiry_len = 0u;
    assert(g_msc[0].dev_present == 1u && g_msc[0].media_present == 1u && g_msc[0].is_fat32 == 1u);
    assert(g_msc[0].removable == 1u && strncmp(g_msc[0].vendor_prod, "YEELOONGSD", 10) == 0);
    ULONG gen_a = g_msc[0].media_gen;
    assert(gen_a != 0u);

    /* --- RR08 Matrix over real OHCI DMA + usb_msc_exec_scsi / usb_msc_rw_blocks_locked --- */
    UCHAR sec_buf[512];
    /* 8a. Full 512B READ(10) -> STATUS_SUCCESS */
    assert(usb_msc_rw_blocks_locked(&g_msc[0], 0u, 1u, 0u, sec_buf) == STATUS_SUCCESS);
    assert(sec_buf[67] == 0xA1u);

    /* 8b. Short IN data (256B) + bCSWStatus=0 + residue=256 -> fixed-block READ(10) MUST FAIL! */
    g_bot.expect_op = 0x28u; g_bot.force_data_st = STATUS_SUCCESS;
    g_bot.force_data_act = 256u; g_bot.force_residue = 256u; g_bot.force_csw_status = 0u;
    assert(usb_msc_rw_blocks_locked(&g_msc[0], 0u, 1u, 0u, sec_buf) != STATUS_SUCCESS);

    /* 8c. Short IN data (256B) + bCSWStatus=0 + residue=0 (CSW claims 512 > 256 actual!) -> MUST FAIL! */
    g_bot.force_data_act = 256u; g_bot.force_residue = 0u; g_bot.force_csw_status = 0u;
    assert(usb_msc_rw_blocks_locked(&g_msc[0], 0u, 1u, 0u, sec_buf) != STATUS_SUCCESS);

    /* 8d. Out-of-range residue (1024 > 512) -> MUST FAIL! */
    g_bot.force_data_act = 512u; g_bot.force_residue = 1024u; g_bot.force_csw_status = 0u;
    assert(usb_msc_rw_blocks_locked(&g_msc[0], 0u, 1u, 0u, sec_buf) != STATUS_SUCCESS);

    /* 8e. Data-stage STALL followed by valid bCSWStatus=0, residue=0 -> CSW MUST NOT mask data error! */
    g_bot.force_data_st = STATUS_IO_DEVICE_ERROR; g_bot.force_data_act = 0u;
    g_bot.force_residue = 0u; g_bot.force_csw_status = 0u;
    assert(usb_msc_rw_blocks_locked(&g_msc[0], 0u, 1u, 0u, sec_buf) != STATUS_SUCCESS);

    /* 8f. Non-zero residue on WRITE(10) -> MUST FAIL! */
    g_bot.expect_op = 0x2Au; g_bot.force_data_st = STATUS_SUCCESS;
    g_bot.force_data_act = 512u; g_bot.force_residue = 64u; g_bot.force_csw_status = 0u;
    assert(usb_msc_rw_blocks_locked(&g_msc[0], 10u, 1u, 1u, sec_buf) != STATUS_SUCCESS);
    g_bot.expect_op = 0u;

    /* --- RR07 Matrix: Same card reader, media swapped while raw lease is held! --- */
    PVOID fo1 = (PVOID)(uintptr_t)0xF11E0001u;
    ULONG locked_gen = 0u, info = 0u;
    ULONG lock_buf = 0u; /* slot 0 */
    assert(call_ctrl_ioctl(fo1, IOCTL_USB8089_RAW_LOCK, &lock_buf, 4u, 4u, &info) == STATUS_SUCCESS);
    locked_gen = lock_buf;
    assert(info == 4u && locked_gen != 0u);

    UCHAR wr_pkt[sizeof(USB8089_RAW_IO_HDR) + 512u];
    memset(wr_pkt, 0xCC, sizeof(wr_pkt));
    USB8089_RAW_IO_HDR *wh = (USB8089_RAW_IO_HDR *)wr_pkt;
    wh->slot_index = 0u; wh->use_raw_disk = 0u; wh->start_lba = 20u; wh->sector_count = 1u;
    wh->media_gen = locked_gen;
    assert(call_ctrl_ioctl(fo1, IOCTL_USB8089_RAW_WRITE, wr_pkt, sizeof(wr_pkt), 0u, &info) == STATUS_SUCCESS);
    assert(card_a[20 * 512] == 0xCCu);

    /* 7a. Swap to Card B (identical capacity FAT32!) with UNIT ATTENTION on next I/O! */
    g_bot.media_img = card_b;
    g_bot.write_count = 0u;
    g_bot.sense_key = 0x06u; /* UNIT ATTENTION */
    NTSTATUS swap_st = call_ctrl_ioctl(fo1, IOCTL_USB8089_RAW_WRITE, wr_pkt, sizeof(wr_pkt), 0u, &info);
    assert(swap_st == STATUS_VERIFY_REQUIRED);
    assert(g_bot.write_count == 0u && card_b[20 * 512] == 0x00u); /* Card B 100% untouched! */
    g_bot.sense_key = 0u;

    /* Even after Card B refreshes via RESCAN, fo1's old lease + old media_gen MUST still fail! */
    assert(call_ctrl_ioctl(fo1, IOCTL_USB8089_RESCAN, 0, 0u, 0u, &info) == STATUS_SUCCESS);
    assert(g_msc[0].media_gen > locked_gen);
    assert(call_ctrl_ioctl(fo1, IOCTL_USB8089_RAW_WRITE, wr_pkt, sizeof(wr_pkt), 0u, &info) == STATUS_ACCESS_DENIED);
    assert(card_b[20 * 512] == 0x00u);

    /* Re-acquire fresh RAW_LOCK on Card B -> succeeds with new media_gen; then test silent swap + RAW_LOCK/RESCAN */
    lock_buf = 0u;
    assert(call_ctrl_ioctl(fo1, IOCTL_USB8089_RAW_LOCK, &lock_buf, 4u, 4u, &info) == STATUS_SUCCESS);
    ULONG gen_b = lock_buf;
    assert(gen_b > locked_gen);

    /* 7b. Explicit EJECT_SLOT revokes lease immediately! */
    ULONG ej_slot = 0u;
    assert(call_ctrl_ioctl(fo1, IOCTL_USB8089_EJECT_SLOT, &ej_slot, 4u, 0u, &info) == STATUS_SUCCESS);
    wh->media_gen = gen_b;
    assert(call_ctrl_ioctl(fo1, IOCTL_USB8089_RAW_WRITE, wr_pkt, sizeof(wr_pkt), 0u, &info) == STATUS_NO_MEDIA_IN_DEVICE);

    /* 7c. Swap to FAT16 card -> rescan -> RAW_LOCK MUST fail with STATUS_ACCESS_DENIED! */
    g_bot.media_img = card_fat16;
    assert(call_ctrl_ioctl(fo1, IOCTL_USB8089_RESCAN, 0, 0u, 0u, &info) == STATUS_SUCCESS);
    assert(g_msc[0].is_fat32 == 0u);
    lock_buf = 0u;
    assert(call_ctrl_ioctl(fo1, IOCTL_USB8089_RAW_LOCK, &lock_buf, 4u, 4u, &info) == STATUS_ACCESS_DENIED);

    free_test_usb_env();
    printf("[PASS] RR07/RR08: BOT data-stage/residue/short-INQUIRY matrix & media_gen raw-lease revocation across card swaps verified.\n");
}

int main(void)
{
    test_rr03_dma_ownership_and_quarantine();
    test_rr04_dirql_iaa_dedup_and_batches();
    test_rr05_immutable_handle_generation();
    test_rr07_rr08_bot_and_media_lease();
    return 0;
}

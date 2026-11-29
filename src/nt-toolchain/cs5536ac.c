/* AMD CS5536 AC'97 + Realtek ALC203 Kernel Audio Driver for Windows NT 3.51 MIPS
 * Target: Lemote Yeeloong 8089B (CS5536 1022:2093, I/O base 0x4880, XT-PIC IRQ 9).
 *
 * Exposes \Device\CS5536AC0 (\DosDevices\CS5536AC0) with:
 *   - IRP_MJ_WRITE: direct 16-bit stereo PCM playback via Bus Master 0 PRD DMA ring
 *   - IOCTL_CS5536_SET_FORMAT  (0x80002000): { ULONG rate, channels, bits }
 *   - IOCTL_CS5536_SET_VOLUME  (0x80002004): { ULONG left_right } (0..0xffff per channel)
 *   - IOCTL_CS5536_PLAY_TONE   (0x80002008): { ULONG freq_hz, duration_ms }
 *   - IOCTL_CS5536_GET_STATUS  (0x8000200C): { ULONG hw_present, codec_id, irq_count, bytes_played, rate }
 */
#include <stdint.h>

typedef uint8_t  UCHAR, BOOLEAN;
typedef uint16_t USHORT, WCHAR;
typedef uint32_t ULONG, NTSTATUS, KSPIN_LOCK;
typedef int32_t  LONG;
typedef void    *PVOID;
typedef struct __attribute__((aligned(8))) { ULONG LowPart; LONG HighPart; } PHYSICAL_ADDRESS;

typedef struct {
    USHORT Length;
    USHORT MaximumLength;
    WCHAR *Buffer;
} UNICODE_STRING;

#define TRUE  1
#define FALSE 0

#define STATUS_SUCCESS                  0x00000000u
#define STATUS_UNSUCCESSFUL             0xC0000001u
#define STATUS_INVALID_PARAMETER        0xC000000Du
#define STATUS_INVALID_DEVICE_REQUEST   0xC0000010u
#define STATUS_BUFFER_TOO_SMALL         0xC0000023u
#define STATUS_INSUFFICIENT_RESOURCES   0xC000009Au

#define FILE_DEVICE_SOUND               0x0000001Du
#define DO_BUFFERED_IO                  0x00000004u
#define IO_NO_INCREMENT                 0

/* CS5536 ACC registers (PMON assigns 0xb200 on Yeeloong 8089B; Linux reassigns 0x4880) */
#define CS5536_AC97_IO_PMON     0xB200u
#define CS5536_AC97_IO_LINUX    0x4880u
#define CS5536_AC97_IRQ         9u

#define ACC_GPIO_STATUS         0x00u
#define ACC_GPIO_CNTL           0x04u
#define ACC_CODEC_STATUS        0x08u
#define ACC_CODEC_CNTL          0x0Cu
#define ACC_IRQ_STATUS          0x12u
#define ACC_ENGINE_CNTL         0x14u
#define ACC_BM0_CMD             0x20u
#define ACC_BM0_STATUS          0x21u
#define ACC_BM0_PRD             0x24u
#define ACC_BM0_PNTR            0x60u

#define ACC_STATUS_CODEC_READY  0x00800000u /* PRM_RDY_STS (bit 23 of ACC_CODEC_STATUS) */
#define ACC_CODEC_STATUS_NEW    0x00020000u /* STS_NEW (bit 17 of ACC_CODEC_STATUS) */
#define ACC_CODEC_CMD_NEW       0x00010000u /* CMD_NEW (bit 16 of ACC_CODEC_CNTL) */
#define ACC_CODEC_RD_CMD        0x80000000u /* RD_CMD  (bit 31 of ACC_CODEC_CNTL) */
#define ACC_IRQ_BM0_STS         0x0004u     /* BM0_IRQ_STS (bit 2 of 16-bit ACC_IRQ_STATUS) */

#define PRD_EOT                 0x80000000u
#define PRD_EOP                 0x40000000u
#define PRD_JMP                 0x20000000u

/* AC'97 2.2 / Realtek ALC203 codec registers */
#define AC97_RESET              0x00u
#define AC97_MASTER             0x02u
#define AC97_HEADPHONE          0x04u
#define AC97_MASTER_MONO        0x06u
#define AC97_PCM                0x18u
#define AC97_POWERDOWN          0x26u
#define AC97_EXTENDED_ID        0x28u
#define AC97_EXTENDED_STATUS    0x2Au
#define AC97_PCM_FRONT_DAC_RATE 0x2Cu
#define AC97_VENDOR_ID1         0x7Cu
#define AC97_VENDOR_ID2         0x7Eu

#define IOCTL_CS5536_SET_FORMAT 0x80002000u
#define IOCTL_CS5536_SET_VOLUME 0x80002004u
#define IOCTL_CS5536_PLAY_TONE  0x80002008u
#define IOCTL_CS5536_GET_STATUS 0x8000200Cu
#define IOCTL_CS5536_STOP       0x80002010u
#define IOCTL_CS5536_GET_HWPOS  0x80002014u
#define IOCTL_CS5536_PAUSE      0x80002018u
#define IOCTL_CS5536_RESUME     0x8000201Cu
#define IOCTL_CS5536_DRAIN_IDLE 0x80002020u

#define PCM_PERIOD_COUNT        16u
#define PCM_PERIOD_BYTES        4096u
#define PCM_RING_BYTES          (PCM_PERIOD_COUNT * PCM_PERIOD_BYTES)
#define DMA_ALLOC_BYTES         (4096u + PCM_RING_BYTES)

typedef struct {
    ULONG base;
    ULONG size_flags;
} CS5536_PRD;

/* Imported NT / HAL functions */
extern NTSTATUS IoCreateDevice(PVOID DriverObject, ULONG DeviceExtensionSize,
                               UNICODE_STRING *DeviceName, ULONG DeviceType,
                               ULONG DeviceCharacteristics, BOOLEAN Exclusive,
                               PVOID *DeviceObject);
extern void     IoDeleteDevice(PVOID DeviceObject);
extern NTSTATUS IoCreateSymbolicLink(UNICODE_STRING *SymLink, UNICODE_STRING *DeviceName);
extern NTSTATUS IoDeleteSymbolicLink(UNICODE_STRING *SymLink);
extern void     IofCompleteRequest(PVOID Irp, UCHAR PriorityBoost);
extern NTSTATUS IoConnectInterrupt(PVOID *InterruptObject, PVOID ServiceRoutine,
                                   PVOID ServiceContext, PVOID SpinLock, ULONG Vector,
                                   UCHAR Irql, UCHAR SynchronizeIrql, ULONG InterruptMode,
                                   BOOLEAN ShareVector, ULONG ProcessorEnableMask,
                                   BOOLEAN FloatingSave);
extern void     IoDisconnectInterrupt(PVOID InterruptObject);
extern void     KeInitializeSpinLock(KSPIN_LOCK *SpinLock);
extern void     KeAcquireSpinLock(KSPIN_LOCK *SpinLock, UCHAR *OldIrql);
extern void     KeReleaseSpinLock(KSPIN_LOCK *SpinLock, UCHAR NewIrql);

extern BOOLEAN  HalTranslateBusAddress(ULONG Iface, ULONG Bus, PHYSICAL_ADDRESS BusAddr,
                                       ULONG *AddrSpace, PHYSICAL_ADDRESS *Translated);
extern ULONG    HalGetInterruptVector(ULONG Iface, ULONG Bus, ULONG Level, ULONG Vector,
                                      UCHAR *Irql, ULONG *Affinity);
extern void     KeStallExecutionProcessor(ULONG Microseconds);

extern PVOID    MmAllocateContiguousMemory(ULONG Bytes, PHYSICAL_ADDRESS HighestAcceptable);
extern void     MmFreeContiguousMemory(PVOID BaseAddress);
extern PHYSICAL_ADDRESS MmGetPhysicalAddress(PVOID BaseAddress);
extern PVOID    MmMapIoSpace(PHYSICAL_ADDRESS PhysAddr, ULONG Bytes, ULONG CacheEnable);
extern void     MmUnmapIoSpace(PVOID BaseAddress, ULONG Bytes);

typedef struct {
    PVOID            device_obj;
    PVOID            irq_obj;
    volatile UCHAR  *io;
    PVOID            dma_va;
    UCHAR           *dma_kseg1;
    ULONG            dma_bus;
    KSPIN_LOCK       lock;
    ULONG            hw_present;
    ULONG            codec_id;
    ULONG            irq_count;
    ULONG            bytes_played;
    ULONG            sample_rate;
    ULONG            channels;
    ULONG            bits;
    ULONG            volume;
    ULONG            running;
    ULONG            started;
    ULONG            paused;
    ULONG            write_pos;
    ULONG            last_hw_off;
    ULONG            bytes_submitted;
    ULONG            hw_consumed_bytes;
} CS5536_AC_DEV;

static CS5536_AC_DEV g_ac;

static const WCHAR g_dev_name_buf[] = {
    '\\','D','e','v','i','c','e','\\','C','S','5','5','3','6','A','C','0',0
};
static const WCHAR g_sym_name_buf[] = {
    '\\','D','o','s','D','e','v','i','c','e','s','\\','C','S','5','5','3','6','A','C','0',0
};

static void mem_zero(void *dst, ULONG n)
{
    UCHAR *d = (UCHAR *)dst;
    while (n--) *d++ = 0u;
}

static UCHAR acc_in8(CS5536_AC_DEV *d, ULONG reg)
{
    return *(const volatile UCHAR *)(d->io + reg);
}

static USHORT acc_in16(CS5536_AC_DEV *d, ULONG reg)
{
    return *(const volatile USHORT *)(d->io + reg);
}

static ULONG acc_in32(CS5536_AC_DEV *d, ULONG reg)
{
    return *(const volatile ULONG *)(d->io + reg);
}

static void acc_out8(CS5536_AC_DEV *d, ULONG reg, UCHAR val)
{
    *(volatile UCHAR *)(d->io + reg) = val;
    __asm__ volatile("sync" ::: "memory");
}

static void acc_out32(CS5536_AC_DEV *d, ULONG reg, ULONG val)
{
    *(volatile ULONG *)(d->io + reg) = val;
    __asm__ volatile("sync" ::: "memory");
}

static void ac97_wait_cmd_acked(CS5536_AC_DEV *d)
{
    for (ULONG i = 0u; i < 500u; ++i) {
        if (!(acc_in32(d, ACC_CODEC_CNTL) & ACC_CODEC_CMD_NEW))
            break;
        KeStallExecutionProcessor(5u);
    }
}

static void ac97_write(CS5536_AC_DEV *d, UCHAR reg, USHORT val)
{
    if (!d->hw_present)
        return;
    ac97_wait_cmd_acked(d);
    acc_out32(d, ACC_CODEC_CNTL, ((ULONG)reg << 24) | (ULONG)val | ACC_CODEC_CMD_NEW);
    ac97_wait_cmd_acked(d);
}

static USHORT ac97_read(CS5536_AC_DEV *d, UCHAR reg)
{
    if (!d->hw_present)
        return 0u;
    ac97_wait_cmd_acked(d);
    (void)acc_in32(d, ACC_CODEC_STATUS);
    acc_out32(d, ACC_CODEC_CNTL, ACC_CODEC_RD_CMD | ((ULONG)reg << 24) | ACC_CODEC_CMD_NEW);
    ac97_wait_cmd_acked(d);
    for (ULONG i = 0u; i < 500u; ++i) {
        ULONG st = acc_in32(d, ACC_CODEC_STATUS);
        if ((st & ACC_CODEC_STATUS_NEW) && (((st >> 24) & 0x7fu) == reg))
            return (USHORT)(st & 0xffffu);
        KeStallExecutionProcessor(5u);
    }
    return 0xffffu;
}

static void ac97_set_volume(CS5536_AC_DEV *d, ULONG vol)
{
    d->volume = vol;
    if (!d->hw_present)
        return;
    ULONG left = vol & 0xffffu;
    ULONG right = (vol >> 16) & 0xffffu;
    if (left == 0u && right == 0u) {
        ac97_write(d, AC97_MASTER, 0x8000u);
        ac97_write(d, AC97_HEADPHONE, 0x8000u);
        ac97_write(d, AC97_PCM, 0x8000u);
        return;
    }
    USHORT al = (USHORT)((65535u - left) >> 11) & 0x1fu;
    USHORT ar = (USHORT)((65535u - right) >> 11) & 0x1fu;
    USHORT regval = (USHORT)((al << 8) | ar);
    ac97_write(d, AC97_MASTER, regval);
    ac97_write(d, AC97_HEADPHONE, regval);
    ac97_write(d, AC97_MASTER_MONO, al);
    ac97_write(d, AC97_PCM, 0x0808u);
}

static void ac97_init_codec(CS5536_AC_DEV *d)
{
    /* Stop BM0 & clear any stale status before codec init. */
    acc_out8(d, ACC_BM0_CMD, 0x00u);
    (void)acc_in8(d, ACC_BM0_STATUS);

    ac97_write(d, AC97_RESET, 0x0000u);
    KeStallExecutionProcessor(1000u);
    ac97_write(d, AC97_POWERDOWN, 0x0000u);
    KeStallExecutionProcessor(1000u);

    USHORT id1 = ac97_read(d, AC97_VENDOR_ID1);
    USHORT id2 = ac97_read(d, AC97_VENDOR_ID2);
    d->codec_id = ((ULONG)id1 << 16) | (ULONG)id2;

    /* Enable Variable Rate Audio if supported. */
    USHORT ext = ac97_read(d, AC97_EXTENDED_ID);
    if (ext & 0x0001u) {
        ac97_write(d, AC97_EXTENDED_STATUS, 0x0001u);
        ac97_write(d, AC97_PCM_FRONT_DAC_RATE, (USHORT)d->sample_rate);
    }
    ac97_set_volume(d, 0xd000d000u);
}

static void ac97_setup_prd_ring(CS5536_AC_DEV *d)
{
    CS5536_PRD *prd = (CS5536_PRD *)d->dma_kseg1;
    ULONG pcm_bus_base = d->dma_bus + 4096u;
    for (ULONG i = 0u; i < PCM_PERIOD_COUNT; ++i) {
        prd[i].base = pcm_bus_base + i * PCM_PERIOD_BYTES;
        prd[i].size_flags = PCM_PERIOD_BYTES; /* No EOP IRQ stall: continuous looping DMA */
    }
    /* Loop back to PRD[0] seamlessly. */
    prd[PCM_PERIOD_COUNT].base = d->dma_bus;
    prd[PCM_PERIOD_COUNT].size_flags = PRD_JMP;
    __asm__ volatile("sync" ::: "memory");
}

/* AMD CS5536 Data Book 33238G §6.3.2.7 ACC_BM0_CMD BM_CTL[1:0] encodings:
 *   00b = Disable bus master, 01b = Enable bus master, 10b = Reserved, 11b = Pause bus master */
#define BM_CTL_DIS   0x00u
#define BM_CTL_EN    0x01u
#define BM_CTL_PAUSE 0x03u

static void ac97_start_bm0(CS5536_AC_DEV *d)
{
    if (!d->hw_present || d->running)
        return;
    acc_out8(d, ACC_BM0_CMD, BM_CTL_DIS);
    (void)acc_in8(d, ACC_BM0_STATUS);
    acc_out32(d, ACC_BM0_PRD, d->dma_bus);
    acc_out8(d, ACC_BM0_CMD, BM_CTL_EN); /* Enable Bus Master 0 PCM Out */
    d->running = 1u;
    d->started = 1u;
    d->last_hw_off = 0u;
}

static void ac97_stop_bm0(CS5536_AC_DEV *d)
{
    if (d->hw_present && d->io) {
        acc_out8(d, ACC_BM0_CMD, BM_CTL_DIS);
        (void)acc_in8(d, ACC_BM0_STATUS);
    }
    d->running = 0u;
    d->started = 0u;
    d->paused  = 0u;
}

static void ac97_sync_hwpos_locked(CS5536_AC_DEV *d)
{
    if (!d->hw_present || !d->started || d->paused || !d->io)
        return;
    ULONG pntr = acc_in32(d, ACC_BM0_PNTR);
    ULONG pcm_bus = d->dma_bus + 4096u;
    if (pntr >= pcm_bus && pntr < pcm_bus + PCM_RING_BYTES) {
        ULONG cur_off = pntr - pcm_bus;
        ULONG delta = (cur_off - d->last_hw_off) & (PCM_RING_BYTES - 1u);
        d->last_hw_off = cur_off;
        if (d->hw_consumed_bytes + delta >= d->bytes_submitted)
            d->hw_consumed_bytes = d->bytes_submitted;
        else
            d->hw_consumed_bytes += delta;
    }
}

static BOOLEAN Ac97Isr(PVOID irq_obj, PVOID ctx)
{
    CS5536_AC_DEV *d = (CS5536_AC_DEV *)ctx;
    (void)irq_obj;
    if (!d->hw_present || !d->io)
        return FALSE;
    USHORT ist = acc_in16(d, ACC_IRQ_STATUS);
    if (!(ist & ACC_IRQ_BM0_STS))
        return FALSE;
    (void)acc_in8(d, ACC_BM0_STATUS); /* Read-to-clear BM0 EOP */
    d->irq_count++;
    return TRUE;
}

static void ac97_play_square_tone(CS5536_AC_DEV *d, ULONG freq_hz, ULONG duration_ms)
{
    if (freq_hz < 100u || freq_hz > 8000u) freq_hz = 440u;
    if (duration_ms < 20u || duration_ms > 3000u) duration_ms = 250u;

    ULONG rate = d->sample_rate ? d->sample_rate : 48000u;
    ULONG half_period = rate / (2u * freq_hz);
    if (half_period == 0u) half_period = 1u;
    ULONG total_frames = (rate / 1000u) * duration_ms;
    ULONG max_frames = PCM_RING_BYTES / 4u;
    if (total_frames > max_frames) total_frames = max_frames;

    volatile int16_t *pcm = (volatile int16_t *)(d->dma_kseg1 + 4096u);
    mem_zero((void *)(d->dma_kseg1 + 4096u), PCM_RING_BYTES);
    for (ULONG i = 0u; i < total_frames; ++i) {
        int16_t s = ((i / half_period) & 1u) ? 8000 : -8000;
        pcm[i * 2u] = s;
        pcm[i * 2u + 1u] = s;
    }
    __asm__ volatile("sync" ::: "memory");
    d->bytes_played += total_frames * 4u;

    if (d->hw_present) {
        ac97_start_bm0(d);
        KeStallExecutionProcessor(duration_ms * 1000u);
        ac97_stop_bm0(d);
    }
}

static NTSTATUS complete_irp(PVOID irp, NTSTATUS status, ULONG info)
{
    *(NTSTATUS *)((UCHAR *)irp + 0x18u) = status;
    *(ULONG *)((UCHAR *)irp + 0x1cu) = info;
    IofCompleteRequest(irp, IO_NO_INCREMENT);
    return status;
}

static NTSTATUS AcDispatchCreateClose(PVOID dev_obj, PVOID irp)
{
    (void)dev_obj;
    return complete_irp(irp, STATUS_SUCCESS, 0u);
}

static NTSTATUS AcDispatchWrite(PVOID dev_obj, PVOID irp)
{
    (void)dev_obj;
    CS5536_AC_DEV *d = &g_ac;
    UCHAR *irp_bytes = (UCHAR *)irp;
    UCHAR *stack = *(UCHAR **)(irp_bytes + 0x60u);
    ULONG len = *(ULONG *)(stack + 0x04u);
    const UCHAR *src = *(const UCHAR **)(irp_bytes + 0x0cu);
    if (!src || len == 0u)
        return complete_irp(irp, STATUS_SUCCESS, 0u);
    if (len > PCM_RING_BYTES)
        len = PCM_RING_BYTES;

    UCHAR oirql = 0u;
    KeAcquireSpinLock(&d->lock, &oirql);

    ac97_sync_hwpos_locked(d);
    /* If BM0 ran past the previous end-of-stream into silence, restart cleanly at offset 0. */
    if (d->started && !d->paused && d->hw_consumed_bytes >= d->bytes_submitted) {
        ac97_stop_bm0(d);
        d->write_pos = 0u;
        d->last_hw_off = 0u;
    }

    UCHAR *ring = d->dma_kseg1 + 4096u;
    for (ULONG i = 0u; i < len; ++i) {
        ring[d->write_pos] = src[i];
        d->write_pos++;
        if (d->write_pos >= PCM_RING_BYTES)
            d->write_pos = 0u;
    }
    /* Keep lookahead silence ahead of write_pos when ring has headroom so drain never echoes. */
    ULONG buffered = d->bytes_submitted + len - d->hw_consumed_bytes;
    if (buffered + 4096u <= PCM_RING_BYTES) {
        ULONG zpos = d->write_pos;
        for (ULONG z = 0u; z < 4096u; ++z) {
            ring[zpos] = 0u;
            zpos++;
            if (zpos >= PCM_RING_BYTES)
                zpos = 0u;
        }
    }
    __asm__ volatile("sync" ::: "memory");
    d->bytes_played += len;
    d->bytes_submitted += len;
    if (d->hw_present && !d->paused && !d->running)
        ac97_start_bm0(d);

    KeReleaseSpinLock(&d->lock, oirql);
    return complete_irp(irp, STATUS_SUCCESS, len);
}

static NTSTATUS AcDispatchIoctl(PVOID dev_obj, PVOID irp)
{
    (void)dev_obj;
    CS5536_AC_DEV *d = &g_ac;
    UCHAR *irp_bytes = (UCHAR *)irp;
    UCHAR *stack = *(UCHAR **)(irp_bytes + 0x60u);
    ULONG out_len = *(ULONG *)(stack + 0x04u);
    ULONG in_len  = *(ULONG *)(stack + 0x08u);
    ULONG code    = *(ULONG *)(stack + 0x0cu);
    ULONG *buf    = *(ULONG **)(irp_bytes + 0x0cu);

    switch (code) {
    case IOCTL_CS5536_SET_FORMAT:
        if (!buf || in_len < 12u)
            return complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u);
        d->sample_rate = 48000u; /* Always run ALC203 DAC at native 48 kHz; DLL resamples */
        d->channels = 2u;
        d->bits = 16u;
        if (d->hw_present) {
            ac97_write(d, AC97_EXTENDED_STATUS, 0x0001u);
            ac97_write(d, AC97_PCM_FRONT_DAC_RATE, 48000u);
        }
        return complete_irp(irp, STATUS_SUCCESS, 0u);

    case IOCTL_CS5536_SET_VOLUME:
        if (!buf || in_len < 4u)
            return complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u);
        ac97_set_volume(d, buf[0]);
        return complete_irp(irp, STATUS_SUCCESS, 0u);

    case IOCTL_CS5536_PLAY_TONE:
        if (!buf || in_len < 8u)
            return complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u);
        ac97_play_square_tone(d, buf[0], buf[1]);
        return complete_irp(irp, STATUS_SUCCESS, 0u);

    case IOCTL_CS5536_GET_STATUS:
        if (!buf || out_len < 20u)
            return complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u);
        buf[0] = d->hw_present;
        buf[1] = d->codec_id;
        buf[2] = d->irq_count;
        buf[3] = d->bytes_played;
        buf[4] = d->sample_rate;
        return complete_irp(irp, STATUS_SUCCESS, 20u);

    case IOCTL_CS5536_STOP: {
        UCHAR oirql = 0u;
        KeAcquireSpinLock(&d->lock, &oirql);
        ac97_stop_bm0(d);
        mem_zero((void *)(d->dma_kseg1 + 4096u), PCM_RING_BYTES);
        d->write_pos = 0u;
        d->last_hw_off = 0u;
        d->bytes_submitted = 0u;
        d->hw_consumed_bytes = 0u;
        KeReleaseSpinLock(&d->lock, oirql);
        return complete_irp(irp, STATUS_SUCCESS, 0u);
    }

    case IOCTL_CS5536_PAUSE: {
        UCHAR oirql = 0u;
        KeAcquireSpinLock(&d->lock, &oirql);
        ac97_sync_hwpos_locked(d);
        if (!d->paused) {
            UCHAR was_running = d->running;
            d->paused  = 1u;
            d->running = 0u;
            /* RR12: Write BM_CTL_PAUSE (0x03 = 11b per CS5536 §6.3.2.7) ONLY when BM0 is active */
            if (d->hw_present && d->started && was_running && d->io)
                acc_out8(d, ACC_BM0_CMD, BM_CTL_PAUSE);
        }
        KeReleaseSpinLock(&d->lock, oirql);
        return complete_irp(irp, STATUS_SUCCESS, 0u);
    }

    case IOCTL_CS5536_RESUME: {
        UCHAR oirql = 0u;
        KeAcquireSpinLock(&d->lock, &oirql);
        if (d->paused) {
            d->paused = 0u;
            if (d->hw_present && d->bytes_submitted > d->hw_consumed_bytes) {
                if (d->started && d->io) {
                    acc_out8(d, ACC_BM0_CMD, BM_CTL_EN); /* Resume BM0 from paused PRD pointer */
                    d->running = 1u;
                } else {
                    ac97_start_bm0(d);
                }
            }
        }
        KeReleaseSpinLock(&d->lock, oirql);
        return complete_irp(irp, STATUS_SUCCESS, 0u);
    }

    case IOCTL_CS5536_DRAIN_IDLE: {
        UCHAR oirql = 0u;
        KeAcquireSpinLock(&d->lock, &oirql);
        ac97_sync_hwpos_locked(d);
        if (!d->paused && d->hw_consumed_bytes >= d->bytes_submitted) {
            ac97_stop_bm0(d);
            mem_zero((void *)(d->dma_kseg1 + 4096u), PCM_RING_BYTES);
            d->write_pos = 0u;
            d->last_hw_off = 0u;
        }
        KeReleaseSpinLock(&d->lock, oirql);
        return complete_irp(irp, STATUS_SUCCESS, 0u);
    }

    case IOCTL_CS5536_GET_HWPOS: {
        if (!buf || out_len < 16u)
            return complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u);
        UCHAR oirql = 0u;
        KeAcquireSpinLock(&d->lock, &oirql);
        ac97_sync_hwpos_locked(d);
        buf[0] = d->hw_present;
        buf[1] = d->running;
        buf[2] = d->bytes_submitted;
        buf[3] = d->hw_consumed_bytes;
        KeReleaseSpinLock(&d->lock, oirql);
        return complete_irp(irp, STATUS_SUCCESS, 16u);
    }

    default:
        return complete_irp(irp, STATUS_INVALID_DEVICE_REQUEST, 0u);
    }
}

static void AcUnload(PVOID driver_obj)
{
    (void)driver_obj;
    CS5536_AC_DEV *d = &g_ac;
    ac97_stop_bm0(d);
    if (d->irq_obj) {
        IoDisconnectInterrupt(d->irq_obj);
        d->irq_obj = 0;
    }
    if (d->dma_va) {
        MmFreeContiguousMemory(d->dma_va);
        d->dma_va = 0;
    }
    if (d->io) {
        MmUnmapIoSpace((PVOID)d->io, 0x80u);
        d->io = 0;
    }
    UNICODE_STRING sym = { 42u, 44u, (WCHAR *)g_sym_name_buf };
    IoDeleteSymbolicLink(&sym);
    if (d->device_obj) {
        IoDeleteDevice(d->device_obj);
        d->device_obj = 0;
    }
}

NTSTATUS DriverEntry(PVOID driver_obj, PVOID reg_path)
{
    (void)reg_path;
    CS5536_AC_DEV *d = &g_ac;
    mem_zero(d, sizeof(*d));
    KeInitializeSpinLock(&d->lock);
    d->sample_rate = 48000u;
    d->channels = 2u;
    d->bits = 16u;

    UNICODE_STRING dev_name = { 34u, 36u, (WCHAR *)g_dev_name_buf };
    UNICODE_STRING sym_name = { 42u, 44u, (WCHAR *)g_sym_name_buf };

    NTSTATUS st = IoCreateDevice(driver_obj, 0u, &dev_name, FILE_DEVICE_SOUND,
                                 0u, FALSE, &d->device_obj);
    if (st != STATUS_SUCCESS)
        return st;

    *(ULONG *)((UCHAR *)d->device_obj + 0x1cu) |= DO_BUFFERED_IO;
    IoCreateSymbolicLink(&sym_name, &dev_name);

    PHYSICAL_ADDRESS max_dma = { 0x0fffffffu, 0 };
    d->dma_va = MmAllocateContiguousMemory(DMA_ALLOC_BYTES, max_dma);
    if (!d->dma_va) {
        AcUnload(driver_obj);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    PHYSICAL_ADDRESS dma_phys = MmGetPhysicalAddress(d->dma_va);
    ULONG bonito_dma_base = (*(const volatile ULONG *)(uintptr_t)0xbfe00010u) & 0xfffffff0u;
    d->dma_bus = dma_phys.LowPart | bonito_dma_base;
    d->dma_kseg1 = (UCHAR *)(uintptr_t)(0xa0000000u | dma_phys.LowPart);
    /* Writeback+invalidate any stale KSEG0 L1/L2 lines before using KSEG1 DMA buffer. */
    for (ULONG off = 0u; off < DMA_ALLOC_BYTES; off += 32u) {
        ULONG ka = (0x80000000u | dma_phys.LowPart) + off;
        __asm__ volatile("cache 0x15,0(%0)\n\tcache 0x17,0(%0)" :: "r"(ka) : "memory");
    }
    __asm__ volatile("sync" ::: "memory");
    mem_zero(d->dma_kseg1, DMA_ALLOC_BYTES);
    ac97_setup_prd_ring(d);

    /* Probe CS5536 AC'97 I/O aperture: PMON assigns 0xb200 on Yeeloong 8089B, fallback 0x4880. */
    static const ULONG io_bases[2] = { CS5536_AC97_IO_PMON, CS5536_AC97_IO_LINUX };
    for (ULONG idx = 0u; idx < 2u; ++idx) {
        PHYSICAL_ADDRESS bus_io = { io_bases[idx], 0 };
        PHYSICAL_ADDRESS phys_io = { 0, 0 };
        ULONG space = 1u;
        if (!HalTranslateBusAddress(1u, 0u, bus_io, &space, &phys_io))
            continue;
        volatile UCHAR *mapped = (volatile UCHAR *)MmMapIoSpace(phys_io, 0x80u, 0u);
        if (!mapped)
            continue;
        ULONG cst = *(const volatile ULONG *)(mapped + ACC_CODEC_STATUS);
        if (cst != 0xffffffffu && (cst & ACC_STATUS_CODEC_READY)) {
            d->io = mapped;
            d->hw_present = 1u;
            break;
        }
        MmUnmapIoSpace((PVOID)mapped, 0x80u);
    }

    if (d->hw_present) {
        ac97_init_codec(d);

        UCHAR irql = 0u;
        ULONG aff = 0u;
        ULONG vec = HalGetInterruptVector(1u, 0u, CS5536_AC97_IRQ, CS5536_AC97_IRQ, &irql, &aff);
        if (vec) {
            IoConnectInterrupt(&d->irq_obj, (PVOID)Ac97Isr, d, 0, vec,
                               irql, irql, 0u, TRUE, aff, FALSE);
        }
    }

    UCHAR *drv = (UCHAR *)driver_obj;
    *(PVOID *)(drv + 0x34u) = (PVOID)AcUnload;
    *(PVOID *)(drv + 0x38u) = (PVOID)AcDispatchCreateClose; /* IRP_MJ_CREATE */
    *(PVOID *)(drv + 0x40u) = (PVOID)AcDispatchCreateClose; /* IRP_MJ_CLOSE */
    *(PVOID *)(drv + 0x48u) = (PVOID)AcDispatchWrite;       /* IRP_MJ_WRITE */
    *(PVOID *)(drv + 0x70u) = (PVOID)AcDispatchIoctl;       /* IRP_MJ_DEVICE_CONTROL */
    return STATUS_SUCCESS;
}

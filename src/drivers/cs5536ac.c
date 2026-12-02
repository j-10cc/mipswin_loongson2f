/* AMD CS5536 AC'97 + Realtek ALC203 Full-Duplex & Mixer Kernel Driver for Windows NT 3.51 MIPS
 * Target: Lemote Yeeloong 8089B (CS5536 1022:2093, I/O base 0xB200 / 0x4880, XT-PIC IRQ 9).
 *
 * Exposes \Device\CS5536AC0 (\DosDevices\CS5536AC0) with:
 *   - Bus Master 0 (BM0, +0x20..+0x27, +0x60): 48 kHz 16-bit stereo playback,
 *     RR12 in-place PAUSE (0x03) / RESUME (0x01), monotonic hardware progress,
 *     and dual-stream Wave + GM MIDI mixing.
 *   - Bus Master 1 (BM1, +0x28..+0x2F, +0x64): 48 kHz 16-bit stereo capture (Mic / Stereo Mix / Line).
 *   - Persistent kernel mixer state driving Realtek ALC203 Master, Headphone, PCM, Mic (+20dB), RecMux & RecGain.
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

/* CS5536 ACC registers (PMON assigns 0xB200 on Yeeloong 8089B; Linux reassigns 0x4880) */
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
#define ACC_BM1_CMD             0x28u
#define ACC_BM1_STATUS          0x29u
#define ACC_BM1_PRD             0x2Cu
#define ACC_BM0_PNTR            0x60u
#define ACC_BM1_PNTR            0x64u

#define ACC_STATUS_CODEC_READY  0x00800000u
#define ACC_CODEC_STATUS_NEW    0x00020000u
#define ACC_CODEC_CMD_NEW       0x00010000u
#define ACC_CODEC_RD_CMD        0x80000000u
#define ACC_IRQ_BM0_STS         0x0004u
#define ACC_IRQ_BM1_STS         0x0008u

#define PRD_EOT                 0x80000000u
#define PRD_EOP                 0x40000000u
#define PRD_JMP                 0x20000000u

/* CS5536 Bus Master Command bits (AMD CS5536 Data Book §6.3.2.7) */
#define BM_CTL_DISABLE          0x00u /* 00b: Disable / Stop */
#define BM_CTL_EN               0x01u /* 01b: Enable / Run */
#define BM_CTL_PAUSE            0x03u /* 11b: Pause in-place (preserve PRD pointer) */

/* AC'97 2.2 / Realtek ALC203 codec registers */
#define AC97_RESET              0x00u
#define AC97_MASTER             0x02u
#define AC97_HEADPHONE          0x04u
#define AC97_MASTER_MONO        0x06u
#define AC97_MIC                0x0Eu
#define AC97_LINE_IN            0x10u
#define AC97_PCM                0x18u
#define AC97_REC_SEL            0x1Au
#define AC97_REC_GAIN           0x1Cu
#define AC97_GENERAL_PURPOSE    0x20u
#define AC97_POWERDOWN          0x26u
#define AC97_EXTENDED_ID        0x28u
#define AC97_EXTENDED_STATUS    0x2Au
#define AC97_PCM_FRONT_DAC_RATE 0x2Cu
#define AC97_PCM_LR_ADC_RATE    0x32u
#define AC97_VENDOR_ID1         0x7Cu
#define AC97_VENDOR_ID2         0x7Eu

/* IOCTL interface (backwards-compatible with NT 3.51 + full NT4 Mixer/WaveIn/MIDI extensions) */
#define IOCTL_CS5536_SET_FORMAT     0x80002000u
#define IOCTL_CS5536_SET_VOLUME     0x80002004u
#define IOCTL_CS5536_PLAY_TONE      0x80002008u
#define IOCTL_CS5536_GET_STATUS     0x8000200Cu
#define IOCTL_CS5536_STOP           0x80002010u
#define IOCTL_CS5536_GET_HWPOS      0x80002014u
#define IOCTL_CS5536_PAUSE          0x80002018u
#define IOCTL_CS5536_RESUME         0x8000201Cu
#define IOCTL_CS5536_GET_MIXER      0x80002020u
#define IOCTL_CS5536_SET_MIXER      0x80002024u
#define IOCTL_CS5536_REC_START      0x80002028u
#define IOCTL_CS5536_REC_STOP       0x8000202Cu
#define IOCTL_CS5536_REC_READ       0x80002030u
#define IOCTL_CS5536_PLAY_OPEN      0x80002034u
#define IOCTL_CS5536_PLAY_CLOSE     0x80002038u
#define IOCTL_CS5536_WRITE_STREAM   0x8000203Cu
#define IOCTL_CS5536_DRAIN_IDLE     0x80002040u

/* Mixer flag bits in CS5536_MIXER_STATE.flags */
#define MIX_FLAG_MIC_MON_MUTE   0x00000001u
#define MIX_FLAG_REC_MUTE       0x00000002u
#define MIX_FLAG_MIC_BOOST_20DB 0x00000004u
#define MIX_FLAG_REC_SRC_SHIFT  8u
#define MIX_FLAG_REC_SRC_MASK   0x00000300u /* 0=Mic, 1=StereoMix, 2=LineIn */

#define PCM_PERIOD_COUNT        16u
#define PCM_PERIOD_BYTES        4096u
#define PCM_RING_BYTES          (PCM_PERIOD_COUNT * PCM_PERIOD_BYTES) /* 65536 B */
#define PRD_BM0_OFF             0x0000u
#define PRD_BM1_OFF             0x0800u
#define PLAY_RING_OFF           0x1000u
#define REC_RING_OFF            (PLAY_RING_OFF + PCM_RING_BYTES)      /* 0x11000 */
#define DMA_ALLOC_BYTES         (4096u + PCM_RING_BYTES * 2u)         /* 135168 B */

typedef struct {
    ULONG base;
    ULONG size_flags;
} CS5536_PRD;

typedef struct {
    ULONG master_vol;
    ULONG master_mute;
    ULONG wave_vol;
    ULONG wave_mute;
    ULONG midi_vol;
    ULONG midi_mute;
    ULONG mic_mon_vol;
    ULONG rec_vol;
    ULONG flags;
} CS5536_MIXER_STATE;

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
    PVOID              device_obj;
    PVOID              irq_obj;
    volatile UCHAR    *io;
    PVOID              dma_va;
    UCHAR             *dma_kseg1;
    ULONG              dma_bus;
    KSPIN_LOCK         lock;
    ULONG              hw_present;
    ULONG              codec_id;
    ULONG              irq_count;
    ULONG              bytes_played;
    ULONG              bytes_captured;
    ULONG              sample_rate;
    ULONG              channels;
    ULONG              bits;
    ULONG              running;
    ULONG              started;
    ULONG              paused;
    ULONG              rec_running;
    ULONG              write_pos;
    ULONG              last_hw_off;
    ULONG              bytes_submitted;
    ULONG              hw_consumed_bytes;
    ULONG              play_mask;       /* bit0=WaveOut, bit1=MIDI Synth */
    ULONG              mix_frontier;
    ULONG              stream_pos[2];
    ULONG              stream_seq[2];
    ULONG              rec_read_pos;
    ULONG              sim_rec_phase;
    CS5536_MIXER_STATE mix;
} CS5536_AC_DEV;

static CS5536_AC_DEV g_ac;

static const WCHAR g_dev_name_buf[] = {
    '\\','D','e','v','i','c','e','\\','C','S','5','5','3','6','A','C','0',0
};
static const WCHAR g_sym_name_buf[] = {
    '\\','D','o','s','D','e','v','i','c','e','s','\\','C','S','5','5','3','6','A','C','0',0
};

/* 16-entry sine wave table for QEMU (no-hardware) synthetic capture fallback */
static const int16_t g_test_sine16[16] = {
    0, 3826, 7071, 9238, 10000, 9238, 7071, 3826,
    0, -3826, -7071, -9238, -10000, -9238, -7071, -3826
};

static void mem_zero(void *dst, ULONG n)
{
    volatile UCHAR *p = (volatile UCHAR *)dst;
    for (ULONG i = 0u; i < n; ++i)
        p[i] = 0u;
}

static UCHAR acc_in8(CS5536_AC_DEV *d, ULONG reg)
{
    return *(const volatile UCHAR *)(d->io + reg);
}

static void acc_out8(CS5536_AC_DEV *d, ULONG reg, UCHAR val)
{
    *(volatile UCHAR *)(d->io + reg) = val;
    __asm__ volatile("sync" ::: "memory");
}

static USHORT acc_in16(CS5536_AC_DEV *d, ULONG reg)
{
    return *(const volatile USHORT *)(d->io + reg);
}

static __attribute__((unused)) void acc_out16(CS5536_AC_DEV *d, ULONG reg, USHORT val)
{
    *(volatile USHORT *)(d->io + reg) = val;
    __asm__ volatile("sync" ::: "memory");
}

static ULONG acc_in32(CS5536_AC_DEV *d, ULONG reg)
{
    return *(const volatile ULONG *)(d->io + reg);
}

static void acc_out32(CS5536_AC_DEV *d, ULONG reg, ULONG val)
{
    *(volatile ULONG *)(d->io + reg) = val;
    __asm__ volatile("sync" ::: "memory");
}

static void ac97_wait_cmd_acked(CS5536_AC_DEV *d)
{
    for (ULONG i = 0u; i < 500u; ++i) {
        if ((acc_in32(d, ACC_CODEC_CNTL) & ACC_CODEC_CMD_NEW) == 0u)
            return;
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

static void ac97_apply_mixer(CS5536_AC_DEV *d)
{
    if (!d->hw_present)
        return;

    /* 1. Master & Headphone analog output (0x02, 0x04, 0x06) */
    ULONG ml = d->mix.master_vol & 0xffffu;
    ULONG mr = (d->mix.master_vol >> 16) & 0xffffu;
    if (d->mix.master_mute || (ml == 0u && mr == 0u)) {
        ac97_write(d, AC97_MASTER, 0x8000u);
        ac97_write(d, AC97_HEADPHONE, 0x8000u);
        ac97_write(d, AC97_MASTER_MONO, 0x8000u);
    } else {
        USHORT al = (USHORT)((65535u - ml) >> 11) & 0x1fu;
        USHORT ar = (USHORT)((65535u - mr) >> 11) & 0x1fu;
        USHORT regval = (USHORT)((al << 8) | ar);
        ac97_write(d, AC97_MASTER, regval);
        ac97_write(d, AC97_HEADPHONE, regval);
        ac97_write(d, AC97_MASTER_MONO, al);
    }

    /* 2. PCM DAC output (0x18): 0 dB unity when either Wave or MIDI is unmuted */
    if (d->mix.wave_mute && d->mix.midi_mute)
        ac97_write(d, AC97_PCM, 0x8000u);
    else
        ac97_write(d, AC97_PCM, 0x0808u);

    /* 3. Microphone preamp (+20 dB boost bit 0x0040) & playback monitor (0x0E) */
    ULONG mic_l = d->mix.mic_mon_vol & 0xffffu;
    USHORT mic_att = (USHORT)((65535u - mic_l) >> 11) & 0x1fu;
    USHORT mic_reg = mic_att;
    if (d->mix.flags & MIX_FLAG_MIC_BOOST_20DB)
        mic_reg |= 0x0040u;
    if ((d->mix.flags & MIX_FLAG_MIC_MON_MUTE) || mic_l == 0u)
        mic_reg |= 0x8000u;
    ac97_write(d, AC97_MIC, mic_reg);

    /* 4. Record MUX (0x1A): 0=Mic (0x0000), 1=StereoMix (0x0505), 2=LineIn (0x0404) */
    ULONG rec_src = (d->mix.flags & MIX_FLAG_REC_SRC_MASK) >> MIX_FLAG_REC_SRC_SHIFT;
    USHORT mux_val = 0x0000u;
    if (rec_src == 1u)
        mux_val = 0x0505u;
    else if (rec_src == 2u)
        mux_val = 0x0404u;
    ac97_write(d, AC97_REC_SEL, mux_val);

    /* 5. Record ADC Gain (0x1C): 0..15 (+0..+22.5 dB), bit 15 mute */
    ULONG rl = d->mix.rec_vol & 0xffffu;
    ULONG rr = (d->mix.rec_vol >> 16) & 0xffffu;
    if ((d->mix.flags & MIX_FLAG_REC_MUTE) || (rl == 0u && rr == 0u)) {
        ac97_write(d, AC97_REC_GAIN, 0x8000u);
    } else {
        USHORT gl = (USHORT)(rl >> 12) & 0x0fu;
        USHORT gr = (USHORT)(rr >> 12) & 0x0fu;
        ac97_write(d, AC97_REC_GAIN, (USHORT)((gl << 8) | gr));
    }
}

static void ac97_init_codec(CS5536_AC_DEV *d)
{
    acc_out8(d, ACC_BM0_CMD, BM_CTL_DISABLE);
    (void)acc_in8(d, ACC_BM0_STATUS);
    acc_out8(d, ACC_BM1_CMD, BM_CTL_DISABLE);
    (void)acc_in8(d, ACC_BM1_STATUS);

    ac97_write(d, AC97_RESET, 0x0000u);
    KeStallExecutionProcessor(1000u);
    ac97_write(d, AC97_POWERDOWN, 0x0000u);
    KeStallExecutionProcessor(1000u);

    USHORT id1 = ac97_read(d, AC97_VENDOR_ID1);
    USHORT id2 = ac97_read(d, AC97_VENDOR_ID2);
    d->codec_id = ((ULONG)id1 << 16) | (ULONG)id2;

    USHORT ext = ac97_read(d, AC97_EXTENDED_ID);
    if (ext & 0x0001u) {
        ac97_write(d, AC97_EXTENDED_STATUS, 0x0001u);
        ac97_write(d, AC97_PCM_FRONT_DAC_RATE, 48000u);
        ac97_write(d, AC97_PCM_LR_ADC_RATE, 48000u);
    }
    ac97_apply_mixer(d);
}

static void ac97_setup_prd_rings(CS5536_AC_DEV *d)
{
    CS5536_PRD *prd0 = (CS5536_PRD *)(d->dma_kseg1 + PRD_BM0_OFF);
    ULONG play_bus_base = d->dma_bus + PLAY_RING_OFF;
    for (ULONG i = 0u; i < PCM_PERIOD_COUNT; ++i) {
        prd0[i].base = play_bus_base + i * PCM_PERIOD_BYTES;
        prd0[i].size_flags = PCM_PERIOD_BYTES;
    }
    prd0[PCM_PERIOD_COUNT].base = d->dma_bus + PRD_BM0_OFF;
    prd0[PCM_PERIOD_COUNT].size_flags = PRD_JMP;

    CS5536_PRD *prd1 = (CS5536_PRD *)(d->dma_kseg1 + PRD_BM1_OFF);
    ULONG rec_bus_base = d->dma_bus + REC_RING_OFF;
    for (ULONG i = 0u; i < PCM_PERIOD_COUNT; ++i) {
        prd1[i].base = rec_bus_base + i * PCM_PERIOD_BYTES;
        prd1[i].size_flags = PCM_PERIOD_BYTES;
    }
    prd1[PCM_PERIOD_COUNT].base = d->dma_bus + PRD_BM1_OFF;
    prd1[PCM_PERIOD_COUNT].size_flags = PRD_JMP;
    __asm__ volatile("sync" ::: "memory");
}

static void ac97_start_bm0(CS5536_AC_DEV *d)
{
    if (!d->hw_present || d->running)
        return;
    acc_out8(d, ACC_BM0_CMD, BM_CTL_DISABLE);
    (void)acc_in8(d, ACC_BM0_STATUS);
    acc_out32(d, ACC_BM0_PRD, d->dma_bus + PRD_BM0_OFF);
    acc_out8(d, ACC_BM0_CMD, BM_CTL_EN);
    d->running = 1u;
    d->started = 1u;
    d->paused  = 0u;
    d->last_hw_off = 0u;
}

static void ac97_stop_bm0(CS5536_AC_DEV *d)
{
    if (d->hw_present && d->io) {
        acc_out8(d, ACC_BM0_CMD, BM_CTL_DISABLE);
        (void)acc_in8(d, ACC_BM0_STATUS);
    }
    d->running = 0u;
    d->started = 0u;
    d->paused  = 0u;
}

static void ac97_sync_hwpos_locked(CS5536_AC_DEV *d)
{
    if (!d->hw_present || !d->started || !d->io)
        return;
    ULONG pntr = acc_in32(d, ACC_BM0_PNTR);
    ULONG pcm_bus = d->dma_bus + PLAY_RING_OFF;
    if (pntr < pcm_bus || pntr >= pcm_bus + PCM_RING_BYTES)
        return;
    ULONG cur_off = pntr - pcm_bus;
    ULONG delta = (cur_off >= d->last_hw_off)
        ? (cur_off - d->last_hw_off)
        : (PCM_RING_BYTES - d->last_hw_off + cur_off);
    d->last_hw_off = cur_off;
    if (delta > 0u && d->running) {
        if (d->hw_consumed_bytes + delta >= d->bytes_submitted)
            d->hw_consumed_bytes = d->bytes_submitted;
        else
            d->hw_consumed_bytes += delta;
    }
}

static void ac97_start_bm1(CS5536_AC_DEV *d)
{
    mem_zero((void *)(d->dma_kseg1 + REC_RING_OFF), PCM_RING_BYTES);
    d->rec_read_pos = 0u;
    d->sim_rec_phase = 0u;
    if (d->hw_present && d->io) {
        ac97_apply_mixer(d);
        acc_out8(d, ACC_BM1_CMD, BM_CTL_DISABLE);
        (void)acc_in8(d, ACC_BM1_STATUS);
        acc_out32(d, ACC_BM1_PRD, d->dma_bus + PRD_BM1_OFF);
        acc_out8(d, ACC_BM1_CMD, BM_CTL_EN);
    }
    d->rec_running = 1u;
}

static void ac97_stop_bm1(CS5536_AC_DEV *d)
{
    if (d->hw_present && d->io) {
        acc_out8(d, ACC_BM1_CMD, BM_CTL_DISABLE);
        (void)acc_in8(d, ACC_BM1_STATUS);
    }
    d->rec_running = 0u;
}

static BOOLEAN Ac97Isr(PVOID irq_obj, PVOID ctx)
{
    CS5536_AC_DEV *d = (CS5536_AC_DEV *)ctx;
    (void)irq_obj;
    if (!d->hw_present || !d->io)
        return FALSE;
    USHORT ist = acc_in16(d, ACC_IRQ_STATUS);
    BOOLEAN handled = FALSE;
    if (ist & ACC_IRQ_BM0_STS) {
        (void)acc_in8(d, ACC_BM0_STATUS);
        handled = TRUE;
    }
    if (ist & ACC_IRQ_BM1_STS) {
        (void)acc_in8(d, ACC_BM1_STATUS);
        handled = TRUE;
    }
    if (handled)
        d->irq_count++;
    return handled;
}

static void ac97_play_square_tone(CS5536_AC_DEV *d, ULONG freq_hz, ULONG duration_ms)
{
    if (freq_hz < 100u || freq_hz > 8000u) freq_hz = 440u;
    if (duration_ms < 20u || duration_ms > 3000u) duration_ms = 250u;

    ULONG rate = 48000u;
    ULONG half_period = rate / (2u * freq_hz);
    if (half_period == 0u) half_period = 1u;
    ULONG total_frames = (rate / 1000u) * duration_ms;
    ULONG max_frames = PCM_RING_BYTES / 4u;
    if (total_frames > max_frames) total_frames = max_frames;

    volatile int16_t *pcm = (volatile int16_t *)(d->dma_kseg1 + PLAY_RING_OFF);
    mem_zero((void *)(d->dma_kseg1 + PLAY_RING_OFF), PCM_RING_BYTES);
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
        if (d->play_mask == 0u)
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

static void write_mixed_stream_locked(CS5536_AC_DEV *d, ULONG sid, const int16_t *src_s16, ULONG byte_len)
{
    sid &= 1u;
    ULONG n_samples = (byte_len & ~3u) >> 1;
    volatile int16_t *ring16 = (volatile int16_t *)(d->dma_kseg1 + PLAY_RING_OFF);
    ULONG pos = d->stream_pos[sid] & (PCM_RING_BYTES - 4u);
    ULONG seq = d->stream_seq[sid];

    if ((ULONG)(d->mix_frontier - seq) > PCM_RING_BYTES) {
        seq = d->mix_frontier;
        pos = seq & (PCM_RING_BYTES - 4u);
    }

    for (ULONG i = 0u; i < n_samples; i += 2u) {
        ULONG s_idx = pos >> 1;
        int32_t l = (int32_t)src_s16[i];
        int32_t r = (int32_t)src_s16[i + 1u];
        if ((LONG)(d->mix_frontier - seq) > 0 && d->play_mask == 3u) {
            l += (int32_t)ring16[s_idx];
            r += (int32_t)ring16[s_idx + 1u];
            if (l > 32767) l = 32767;
            else if (l < -32768) l = -32768;
            if (r > 32767) r = 32767;
            else if (r < -32768) r = -32768;
        }
        ring16[s_idx] = (int16_t)l;
        ring16[s_idx + 1u] = (int16_t)r;
        pos = (pos + 4u) & (PCM_RING_BYTES - 1u);
        seq += 4u;
        if ((LONG)(seq - d->mix_frontier) > 0)
            d->mix_frontier = seq;
    }
    __asm__ volatile("sync" ::: "memory");
    d->stream_pos[sid] = pos;
    d->stream_seq[sid] = seq;
    d->write_pos = pos;
    d->bytes_played += (n_samples << 1);
    d->bytes_submitted += (n_samples << 1);
    if (d->hw_present && !d->paused && !d->running)
        ac97_start_bm0(d);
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
    if (d->started && !d->paused && d->hw_consumed_bytes >= d->bytes_submitted && d->play_mask <= 1u) {
        ac97_stop_bm0(d);
        d->write_pos = 0u;
        d->last_hw_off = 0u;
        d->stream_pos[0] = 0u;
        d->stream_seq[0] = d->mix_frontier;
    }

    UCHAR *ring = d->dma_kseg1 + PLAY_RING_OFF;
    for (ULONG i = 0u; i < len; ++i) {
        ring[d->write_pos] = src[i];
        d->write_pos++;
        if (d->write_pos >= PCM_RING_BYTES)
            d->write_pos = 0u;
    }
    ULONG buffered = d->bytes_submitted + len - d->hw_consumed_bytes;
    if (d->play_mask <= 1u && buffered + 4096u <= PCM_RING_BYTES) {
        ULONG zpos = d->write_pos;
        for (ULONG z = 0u; z < 4096u; ++z) {
            ring[zpos] = 0u;
            zpos++;
            if (zpos >= PCM_RING_BYTES)
                zpos = 0u;
        }
    }
    __asm__ volatile("sync" ::: "memory");
    d->stream_pos[0] = d->write_pos;
    d->stream_seq[0] += len;
    if ((LONG)(d->stream_seq[0] - d->mix_frontier) > 0)
        d->mix_frontier = d->stream_seq[0];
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
        d->sample_rate = 48000u;
        d->channels = 2u;
        d->bits = 16u;
        if (d->hw_present) {
            ac97_write(d, AC97_EXTENDED_STATUS, 0x0001u);
            ac97_write(d, AC97_PCM_FRONT_DAC_RATE, 48000u);
            ac97_write(d, AC97_PCM_LR_ADC_RATE, 48000u);
        }
        return complete_irp(irp, STATUS_SUCCESS, 0u);

    case IOCTL_CS5536_SET_VOLUME:
        if (!buf || in_len < 4u)
            return complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u);
        d->mix.master_vol = buf[0];
        d->mix.master_mute = (buf[0] == 0u) ? 1u : 0u;
        ac97_apply_mixer(d);
        return complete_irp(irp, STATUS_SUCCESS, 0u);

    case IOCTL_CS5536_GET_MIXER:
        if (!buf || out_len < sizeof(CS5536_MIXER_STATE))
            return complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u);
        for (ULONG i = 0u; i < 9u; ++i)
            buf[i] = ((const ULONG *)&d->mix)[i];
        return complete_irp(irp, STATUS_SUCCESS, sizeof(CS5536_MIXER_STATE));

    case IOCTL_CS5536_SET_MIXER:
        if (!buf || in_len < sizeof(CS5536_MIXER_STATE))
            return complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u);
        for (ULONG i = 0u; i < 9u; ++i)
            ((ULONG *)&d->mix)[i] = buf[i];
        ac97_apply_mixer(d);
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
        if (d->play_mask <= 1u) {
            d->play_mask = 0u;
            ac97_stop_bm0(d);
            mem_zero((void *)(d->dma_kseg1 + PLAY_RING_OFF), PCM_RING_BYTES);
            d->write_pos = 0u;
            d->last_hw_off = 0u;
            d->bytes_submitted = 0u;
            d->hw_consumed_bytes = 0u;
            d->mix_frontier = 0u;
            d->stream_pos[0] = 0u;
            d->stream_seq[0] = 0u;
        }
        KeReleaseSpinLock(&d->lock, oirql);
        return complete_irp(irp, STATUS_SUCCESS, 0u);
    }

    case IOCTL_CS5536_PAUSE: {
        UCHAR oirql = 0u;
        KeAcquireSpinLock(&d->lock, &oirql);
        ac97_sync_hwpos_locked(d);
        if (!d->paused) {
            UCHAR was_running = (UCHAR)d->running;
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
                    acc_out8(d, ACC_BM0_CMD, BM_CTL_EN);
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
        if (!d->paused && d->hw_consumed_bytes >= d->bytes_submitted && d->play_mask <= 1u) {
            ac97_stop_bm0(d);
            mem_zero((void *)(d->dma_kseg1 + PLAY_RING_OFF), PCM_RING_BYTES);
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

    case IOCTL_CS5536_PLAY_OPEN: {
        UCHAR oirql = 0u;
        KeAcquireSpinLock(&d->lock, &oirql);
        ULONG bit = (buf && in_len >= 4u && (buf[0] & 1u)) ? 2u : 1u;
        ULONG sid = (bit == 2u) ? 1u : 0u;
        if (d->play_mask == 0u) {
            mem_zero((void *)(d->dma_kseg1 + PLAY_RING_OFF), PCM_RING_BYTES);
            d->write_pos = 0u;
            d->mix_frontier = 0u;
            d->stream_pos[0] = 0u; d->stream_pos[1] = 0u;
            d->stream_seq[0] = 0u; d->stream_seq[1] = 0u;
        } else {
            ULONG hw_cur = 0u;
            if (d->hw_present && d->running && d->io) {
                ULONG pntr = acc_in32(d, ACC_BM0_PNTR);
                ULONG play_bus = d->dma_bus + PLAY_RING_OFF;
                if (pntr >= play_bus && pntr < play_bus + PCM_RING_BYTES)
                    hw_cur = (pntr - play_bus) & ~3u;
            }
            ULONG start_off = (hw_cur + 3840u) & (PCM_RING_BYTES - 1u);
            ULONG delta = (start_off - (d->mix_frontier & (PCM_RING_BYTES - 1u))) & (PCM_RING_BYTES - 1u);
            if (delta < 32768u)
                d->stream_seq[sid] = d->mix_frontier;
            else
                d->stream_seq[sid] = d->mix_frontier - (PCM_RING_BYTES - delta);
            d->stream_pos[sid] = d->stream_seq[sid] & (PCM_RING_BYTES - 1u);
        }
        d->play_mask |= bit;
        KeReleaseSpinLock(&d->lock, oirql);
        return complete_irp(irp, STATUS_SUCCESS, 0u);
    }

    case IOCTL_CS5536_PLAY_CLOSE: {
        UCHAR oirql = 0u;
        KeAcquireSpinLock(&d->lock, &oirql);
        ULONG bit = (buf && in_len >= 4u && (buf[0] & 1u)) ? 2u : 1u;
        d->play_mask &= ~bit;
        if (d->play_mask == 0u) {
            ac97_stop_bm0(d);
            mem_zero((void *)(d->dma_kseg1 + PLAY_RING_OFF), PCM_RING_BYTES);
            d->write_pos = 0u;
            d->mix_frontier = 0u;
        }
        KeReleaseSpinLock(&d->lock, oirql);
        return complete_irp(irp, STATUS_SUCCESS, 0u);
    }

    case IOCTL_CS5536_WRITE_STREAM: {
        if (!buf || in_len <= 4u)
            return complete_irp(irp, STATUS_SUCCESS, 0u);
        ULONG sid = buf[0] & 1u;
        ULONG pcm_bytes = (in_len - 4u) & ~3u;
        if (pcm_bytes > 0u) {
            UCHAR oirql = 0u;
            KeAcquireSpinLock(&d->lock, &oirql);
            write_mixed_stream_locked(d, sid, (const int16_t *)(buf + 1), pcm_bytes);
            KeReleaseSpinLock(&d->lock, oirql);
        }
        return complete_irp(irp, STATUS_SUCCESS, pcm_bytes);
    }

    case IOCTL_CS5536_REC_START: {
        UCHAR oirql = 0u;
        KeAcquireSpinLock(&d->lock, &oirql);
        ac97_start_bm1(d);
        KeReleaseSpinLock(&d->lock, oirql);
        return complete_irp(irp, STATUS_SUCCESS, 0u);
    }

    case IOCTL_CS5536_REC_STOP: {
        UCHAR oirql = 0u;
        KeAcquireSpinLock(&d->lock, &oirql);
        ac97_stop_bm1(d);
        KeReleaseSpinLock(&d->lock, oirql);
        return complete_irp(irp, STATUS_SUCCESS, 0u);
    }

    case IOCTL_CS5536_REC_READ: {
        if (!buf || out_len < 4u || !d->rec_running)
            return complete_irp(irp, STATUS_SUCCESS, 0u);
        ULONG want = out_len & ~3u;
        if (d->hw_present && d->io) {
            ULONG pntr = acc_in32(d, ACC_BM1_PNTR);
            ULONG rec_bus = d->dma_bus + REC_RING_OFF;
            if (pntr < rec_bus || pntr >= rec_bus + PCM_RING_BYTES)
                return complete_irp(irp, STATUS_SUCCESS, 0u);
            ULONG hw_pos = (pntr - rec_bus) & ~3u;
            ULONG avail = (hw_pos - d->rec_read_pos) & (PCM_RING_BYTES - 1u);
            if (avail == 0u)
                return complete_irp(irp, STATUS_SUCCESS, 0u);
            if (want > avail)
                want = avail;
            const volatile UCHAR *ring = d->dma_kseg1 + REC_RING_OFF;
            UCHAR *dst = (UCHAR *)buf;
            ULONG rp = d->rec_read_pos;
            for (ULONG i = 0u; i < want; ++i) {
                dst[i] = ring[rp];
                rp = (rp + 1u) & (PCM_RING_BYTES - 1u);
            }
            d->rec_read_pos = rp;
            d->bytes_captured += want;
            return complete_irp(irp, STATUS_SUCCESS, want);
        } else {
            /* QEMU fallback (no physical CS5536 BM1): return 20 ms (3840 B) synthetic capture chunk */
            if (want > 3840u)
                want = 3840u;
            int16_t *dst16 = (int16_t *)buf;
            ULONG frames = want >> 2;
            ULONG muted = (d->mix.flags & MIX_FLAG_REC_MUTE) ? 1u : 0u;
            ULONG gl = d->mix.rec_vol & 0xffffu;
            ULONG gr = (d->mix.rec_vol >> 16) & 0xffffu;
            for (ULONG f = 0u; f < frames; ++f) {
                int32_t s = muted ? 0 : (int32_t)g_test_sine16[(d->sim_rec_phase >> 3) & 15u];
                d->sim_rec_phase += 1u;
                dst16[f * 2u] = (int16_t)((s * (int32_t)gl) >> 16);
                dst16[f * 2u + 1u] = (int16_t)((s * (int32_t)gr) >> 16);
            }
            d->bytes_captured += want;
            return complete_irp(irp, STATUS_SUCCESS, want);
        }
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
    ac97_stop_bm1(d);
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

    /* Initial mixer defaults: Master 85%, Wave 100%, MIDI 90%, Rec 75% (+20dB boost, monitor muted) */
    d->mix.master_vol  = 0xD800D800u;
    d->mix.master_mute = 0u;
    d->mix.wave_vol    = 0xFFFFFFFFu;
    d->mix.wave_mute   = 0u;
    d->mix.midi_vol    = 0xE600E600u;
    d->mix.midi_mute   = 0u;
    d->mix.mic_mon_vol = 0x80008000u;
    d->mix.rec_vol     = 0xC000C000u;
    d->mix.flags       = MIX_FLAG_MIC_MON_MUTE | MIX_FLAG_MIC_BOOST_20DB;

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

    /* Loongson-2F strict L1 (0x15) -> sync -> L2 (0x17) -> sync writeback+invalidate before KSEG1 DMA. */
    for (ULONG off = 0u; off < DMA_ALLOC_BYTES; off += 32u) {
        ULONG ka = (0x80000000u | dma_phys.LowPart) + off;
        __asm__ volatile("cache 0x15,0(%0)" :: "r"(ka) : "memory");
    }
    __asm__ volatile("sync" ::: "memory");
    for (ULONG off = 0u; off < DMA_ALLOC_BYTES; off += 32u) {
        ULONG ka = (0x80000000u | dma_phys.LowPart) + off;
        __asm__ volatile("cache 0x17,0(%0)" :: "r"(ka) : "memory");
    }
    __asm__ volatile("sync" ::: "memory");

    mem_zero(d->dma_kseg1, DMA_ALLOC_BYTES);
    ac97_setup_prd_rings(d);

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

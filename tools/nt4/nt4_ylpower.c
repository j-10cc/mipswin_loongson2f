/* Lemote Yeeloong 8089B Power Management & ENE KB3310B EC Kernel Driver (YLPOWER.SYS)
 * Dedicated NT 4.0 MIPS implementation with cross-driver EC index/data serialization
 * (nt4_ec_lock.h), leaving NT 3.51 nt-toolchain/ylpower.c 100% untouched.
 */
#include "nt4_ec_lock.h"

typedef uint8_t  UCHAR, BOOLEAN;
typedef uint16_t USHORT, WCHAR;
typedef uint32_t ULONG, NTSTATUS;
typedef int32_t  LONG;
typedef void    *PVOID;
typedef struct __attribute__((aligned(8))) { ULONG LowPart; LONG HighPart; } PHYSICAL_ADDRESS;

typedef struct {
    USHORT Length;
    USHORT MaximumLength;
    WCHAR *Buffer;
} UNICODE_STRING;

#define TRUE  1u
#define FALSE 0u

#define STATUS_SUCCESS                  0x00000000u
#define STATUS_INVALID_PARAMETER        0xC000000Du
#define STATUS_INVALID_DEVICE_REQUEST   0xC0000010u
#define STATUS_BUFFER_TOO_SMALL         0xC0000023u
#define STATUS_INSUFFICIENT_RESOURCES   0xC000009Au

#define FILE_DEVICE_UNKNOWN             0x00000022u
#define DO_BUFFERED_IO                  0x00000004u
#define IO_NO_INCREMENT                 0

#define IOCTL_YLPWR_EC_READ             0x80002100u
#define IOCTL_YLPWR_EC_WRITE            0x80002104u
#define IOCTL_YLPWR_GET_INFO            0x80002108u
#define IOCTL_YLPWR_SET_BRIGHT          0x8000210Cu
#define IOCTL_YLPWR_POWEROFF            0x80002110u
#define IOCTL_YLPWR_REBOOT              0x80002114u
#define IOCTL_YLPWR_GET_CACHE           0x80002118u
#define IOCTL_YLPWR_EC_DIAG             0x8000211Cu

/* ENE KB3310B EC registers (Lemote Yeeloong 8089B) */
#define EC_REG_TEMP                     0xF458u
#define EC_REG_BAT_POWER                0xF4B0u
#define EC_REG_BACKLIGHT                0xF4F4u
#define EC_REG_BRIGHTNESS               0xF4F5u
#define EC_REG_FAN_AUTO                 0xF4DAu
#define EC_REG_FAN_CTRL                 0xF4DBu
#define EC_REG_FAN_STATUS               0xF4DCu
#define EC_REG_FAN_SPEED_HI             0xF4E2u
#define EC_REG_FAN_SPEED_LO             0xF4E3u
#define EC_REG_RESET                    0xF4ECu
#define EC_REG_WLAN                     0xF4FAu
#define EC_REG_BAT_FULL_HI              0xF782u
#define EC_REG_BAT_VOLT_HI              0xF786u
#define EC_REG_BAT_CURR_HI              0xF788u
#define EC_REG_BAT_CAP_HI               0xF78Au
#define EC_REG_BAT_STATUS               0xF799u
#define EC_REG_BAT_CHARGE               0xF79Au

typedef struct {
    ULONG cmd;            /* 0=query, 1=enable QEMU sim + stall, 2=disable sim & clear counters */
    ULONG stall_us;
    ULONG ylpwr_tx_count;
    ULONG wifi_tx_count;
    ULONG reentrancy_violations;
    ULONG pair_mismatch_count;
    ULONG irql_reject_count;
    ULONG last_addr;
    ULONG last_val;
    ULONG sim_enable;
} YLPWR_EC_DIAG_IO;

extern NTSTATUS IoCreateDevice(PVOID DriverObject, ULONG DeviceExtensionSize,
                               UNICODE_STRING *DeviceName, ULONG DeviceType,
                               ULONG DeviceCharacteristics, BOOLEAN Exclusive,
                               PVOID *DeviceObject);
extern void     IoDeleteDevice(PVOID DeviceObject);
extern NTSTATUS IoCreateSymbolicLink(UNICODE_STRING *SymLink, UNICODE_STRING *DeviceName);
extern NTSTATUS IoDeleteSymbolicLink(UNICODE_STRING *SymLink);
extern void     IofCompleteRequest(PVOID Irp, UCHAR PriorityBoost);
extern PVOID    MmMapIoSpace(PHYSICAL_ADDRESS PhysAddr, ULONG Bytes, ULONG CacheEnable);
extern void     MmUnmapIoSpace(PVOID BaseAddress, ULONG Bytes);

typedef struct {
    PVOID           device_obj;
    volatile UCHAR *ec_io;   /* 0x1fd00380 (+1=HIGH, +2=LOW, +3=DATA) */
    volatile ULONG *gpio_io; /* 0x1fe00110 (+3=GPIODATA 0x11c, +4=GPIOIE 0x120) */
    volatile ULONG *m3_stats;/* KSEG0 pointer to NT4-8089B.ELF m3_stats_block */
    ULONG           ec_present;
} YLPWR_DEV;

static YLPWR_DEV g_pwr;

static const WCHAR g_dev_name_buf[] = {
    '\\','D','e','v','i','c','e','\\','Y','L','P','O','W','E','R','0',0
};
static const WCHAR g_sym_name_buf[] = {
    '\\','D','o','s','D','e','v','i','c','e','s','\\','Y','L','P','O','W','E','R','0',0
};

static inline UCHAR ec_read(YLPWR_DEV *d, USHORT addr)
{
    return nt4_ec_tx_read8(d->ec_io, addr, NT4_EC_CALLER_YLPWR);
}

static inline void ec_write(YLPWR_DEV *d, USHORT addr, UCHAR val)
{
    nt4_ec_tx_write8(d->ec_io, addr, val, NT4_EC_CALLER_YLPWR);
}

static inline USHORT ec_read16(YLPWR_DEV *d, USHORT addr_hi)
{
    return nt4_ec_tx_read16(d->ec_io, addr_hi, NT4_EC_CALLER_YLPWR);
}

static NTSTATUS complete_irp(PVOID irp, NTSTATUS status, ULONG info)
{
    *(NTSTATUS *)((UCHAR *)irp + 0x18u) = status;
    *(ULONG *)((UCHAR *)irp + 0x1cu) = info;
    IofCompleteRequest(irp, IO_NO_INCREMENT);
    return status;
}

static NTSTATUS PwrCreateClose(PVOID dev_obj, PVOID irp)
{
    (void)dev_obj;
    return complete_irp(irp, STATUS_SUCCESS, 0u);
}

static NTSTATUS PwrIoctl(PVOID dev_obj, PVOID irp)
{
    (void)dev_obj;
    YLPWR_DEV *d = &g_pwr;
    UCHAR *irp_b = (UCHAR *)irp;
    UCHAR *stack = *(UCHAR **)(irp_b + 0x60u);
    ULONG out_len = *(ULONG *)(stack + 0x04u);
    ULONG in_len  = *(ULONG *)(stack + 0x08u);
    ULONG code    = *(ULONG *)(stack + 0x0cu);
    ULONG *buf    = *(ULONG **)(irp_b + 0x0cu);

    switch (code) {
    case IOCTL_YLPWR_EC_READ: {
        if (!buf || in_len < 8u)
            return complete_irp(irp, STATUS_INVALID_PARAMETER, 0u);
        ULONG addr = buf[0] & 0xffffu;
        ULONG len  = buf[1];
        if (len == 0u || len > 256u || out_len < len)
            return complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u);
        UCHAR *out = (UCHAR *)buf;
        for (ULONG i = 0u; i < len; ++i)
            out[i] = ec_read(d, (USHORT)((addr + i) & 0xffffu));
        return complete_irp(irp, STATUS_SUCCESS, len);
    }

    case IOCTL_YLPWR_EC_WRITE: {
        if (!buf || in_len < 8u)
            return complete_irp(irp, STATUS_INVALID_PARAMETER, 0u);
        ec_write(d, (USHORT)(buf[0] & 0xffffu), (UCHAR)(buf[1] & 0xffu));
        return complete_irp(irp, STATUS_SUCCESS, 0u);
    }

    case IOCTL_YLPWR_GET_INFO: {
        if (!buf || out_len < 64u)
            return complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u);
        buf[0]  = (d->ec_present || NT4_EC_IS_SIM_ACTIVE()) ? 1u : 0u;
        buf[1]  = ec_read(d, EC_REG_BRIGHTNESS);
        buf[2]  = ec_read(d, EC_REG_BACKLIGHT);
        buf[3]  = ec_read(d, EC_REG_TEMP);
        buf[4]  = ec_read(d, EC_REG_FAN_AUTO);
        buf[5]  = ec_read(d, EC_REG_FAN_CTRL);
        buf[6]  = ec_read(d, EC_REG_FAN_STATUS);
        buf[7]  = ec_read16(d, EC_REG_FAN_SPEED_HI);
        buf[8]  = ec_read(d, EC_REG_BAT_POWER);
        buf[9]  = ec_read(d, EC_REG_BAT_STATUS);
        buf[10] = ec_read(d, EC_REG_BAT_CHARGE);
        buf[11] = ec_read16(d, EC_REG_BAT_VOLT_HI);
        buf[12] = ec_read16(d, EC_REG_BAT_CURR_HI);
        buf[13] = ec_read16(d, EC_REG_BAT_CAP_HI);
        buf[14] = ec_read16(d, EC_REG_BAT_FULL_HI);
        buf[15] = d->gpio_io ? d->gpio_io[3] : 0u; /* LOONGSON_GPIODATA */
        return complete_irp(irp, STATUS_SUCCESS, 64u);
    }

    case IOCTL_YLPWR_SET_BRIGHT: {
        if (!buf || in_len < 4u)
            return complete_irp(irp, STATUS_INVALID_PARAMETER, 0u);
        ULONG lvl = buf[0];
        if (lvl > 8u) lvl = 8u;
        ec_write(d, EC_REG_BRIGHTNESS, (UCHAR)lvl);
        return complete_irp(irp, STATUS_SUCCESS, 0u);
    }

    case IOCTL_YLPWR_POWEROFF: {
        if (d->gpio_io) {
            d->gpio_io[3] &= ~0x00000001u; /* LOONGSON_GPIODATA: GPIO0 low */
            __asm__ volatile("sync" ::: "memory");
            d->gpio_io[4] &= ~0x00000001u; /* LOONGSON_GPIOIE: GPIO0 output */
            __asm__ volatile("sync" ::: "memory");
        }
        return complete_irp(irp, STATUS_SUCCESS, 0u);
    }

    case IOCTL_YLPWR_REBOOT: {
        ec_write(d, EC_REG_RESET, 0x01u);
        return complete_irp(irp, STATUS_SUCCESS, 0u);
    }

    case IOCTL_YLPWR_GET_CACHE: {
        if (!buf || out_len < 16u)
            return complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u);
        if (d->m3_stats) {
            buf[0] = 1u;
            buf[1] = d->m3_stats[2]; /* m3_stats_mode */
            buf[2] = d->m3_stats[3]; /* m3_same_color_cnt */
            buf[3] = d->m3_stats[4]; /* m3_diff_color_cnt */
        } else {
            buf[0] = 0u; buf[1] = 0u; buf[2] = 0u; buf[3] = 0u;
        }
        return complete_irp(irp, STATUS_SUCCESS, 16u);
    }

    case IOCTL_YLPWR_EC_DIAG: {
        if (!buf || out_len < sizeof(YLPWR_EC_DIAG_IO))
            return complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u);
        ULONG cmd = (in_len >= 4u) ? buf[0] : 0u;
#ifndef NT4_TEST_INJECT
        if (cmd != 0u)
            return complete_irp(irp, STATUS_INVALID_DEVICE_REQUEST, 0u);
#else
        ULONG stall = (in_len >= 8u) ? buf[1] : 0u;
        ULONG arm_cnt = (in_len >= 8u) ? buf[1] : 1u; /* captured BEFORE output buffer is zeroed */
        if (stall > 50u) stall = 50u;
#endif
        nt4_ec_ensure_init();
        NT4_EC_SHARED_DIAG *diag = NT4_EC_DIAG;
        for (ULONG z = 0u; z < sizeof(YLPWR_EC_DIAG_IO); ++z)
            ((UCHAR *)buf)[z] = 0u;

        uint8_t oirql = 0u;
        KeAcquireSpinLock(NT4_EC_SPINLOCK, &oirql);
#ifdef NT4_TEST_INJECT
        if (cmd == 1u) {
            for (ULONG k = 0u; k < sizeof(NT4_EC_SIM->sim_regs); ++k)
                NT4_EC_SIM->sim_regs[k] = 0u;
            /* Seed realistic KB3310B defaults: temp=44C, bright=6, backlight=1, AC=1, WLAN=1, 12.1V */
            NT4_EC_SIM->sim_regs[EC_REG_TEMP - 0xF400u]            = 44u;
            NT4_EC_SIM->sim_regs[EC_REG_BAT_POWER - 0xF400u]       = 1u;
            NT4_EC_SIM->sim_regs[EC_REG_BACKLIGHT - 0xF400u]       = 1u;
            NT4_EC_SIM->sim_regs[EC_REG_BRIGHTNESS - 0xF400u]      = 6u;
            NT4_EC_SIM->sim_regs[EC_REG_WLAN - 0xF400u]            = 1u;
            NT4_EC_SIM->sim_regs[EC_REG_BAT_VOLT_HI - 0xF400u]     = 0x2Fu;
            NT4_EC_SIM->sim_regs[EC_REG_BAT_VOLT_HI + 1u - 0xF400u] = 0x44u;
            diag->ylpwr_tx_count        = 0u;
            diag->wifi_tx_count         = 0u;
            diag->reentrancy_violations = 0u;
            diag->pair_mismatch_count   = 0u;
            diag->irql_reject_count     = 0u;
            NT4_EC_SIM->test_stall_us   = stall;
            NT4_EC_SIM->sim_enable      = 1u;
        } else if (cmd == 2u) {
            NT4_EC_SIM->sim_enable    = 0u;
            NT4_EC_SIM->test_stall_us = 0u;
            NT4_EC_SIM->pad[1]        = 0u;
        } else if (cmd == 3u) {
            /* Arm 1-shot EAPOL TX failure count for F11 verification */
            NT4_EC_SIM->pad[1] = arm_cnt;
        }
#endif
        YLPWR_EC_DIAG_IO *out_d = (YLPWR_EC_DIAG_IO *)buf;
        out_d->cmd                   = cmd;
        out_d->ylpwr_tx_count        = diag->ylpwr_tx_count;
        out_d->wifi_tx_count         = diag->wifi_tx_count;
        out_d->reentrancy_violations = diag->reentrancy_violations;
        out_d->pair_mismatch_count   = diag->pair_mismatch_count;
        out_d->irql_reject_count     = diag->irql_reject_count;
        out_d->last_addr             = diag->last_addr;
        out_d->last_val              = diag->last_val;
#ifdef NT4_TEST_INJECT
        out_d->stall_us              = NT4_EC_SIM->test_stall_us;
        out_d->sim_enable            = NT4_EC_SIM->sim_enable;
#endif
        KeReleaseSpinLock(NT4_EC_SPINLOCK, oirql);
        return complete_irp(irp, STATUS_SUCCESS, sizeof(YLPWR_EC_DIAG_IO));
    }

    default:
        return complete_irp(irp, STATUS_INVALID_DEVICE_REQUEST, 0u);
    }
}

static void PwrUnload(PVOID driver_obj)
{
    (void)driver_obj;
    YLPWR_DEV *d = &g_pwr;
    if (d->ec_io) {
        MmUnmapIoSpace((PVOID)d->ec_io, 16u);
        d->ec_io = 0;
    }
    if (d->gpio_io) {
        MmUnmapIoSpace((PVOID)d->gpio_io, 32u);
        d->gpio_io = 0;
    }
    UNICODE_STRING sym = { 40u, 42u, (WCHAR *)g_sym_name_buf };
    IoDeleteSymbolicLink(&sym);
    if (d->device_obj) {
        IoDeleteDevice(d->device_obj);
        d->device_obj = 0;
    }
}

NTSTATUS DriverEntry(PVOID driver_obj, PVOID reg_path)
{
    (void)reg_path;
    YLPWR_DEV *d = &g_pwr;
    d->device_obj = 0;
    d->ec_io = 0;
    d->gpio_io = 0;
    d->m3_stats = 0;
    d->ec_present = 0u;

    nt4_ec_ensure_init();

    /* Locate NT4-8089B.ELF M3 cache telemetry block in ARC resident RAM (0x80200000..0x80240000). */
    for (ULONG a = 0x80200000u; a < 0x80240000u; a += 16u) {
        volatile ULONG *p = (volatile ULONG *)(uintptr_t)a;
        if (p[0] == 0x334d544eu && p[1] == 0x38393830u) {
            d->m3_stats = p;
            break;
        }
    }

    UNICODE_STRING dev_name = { 32u, 34u, (WCHAR *)g_dev_name_buf };
    UNICODE_STRING sym_name = { 40u, 42u, (WCHAR *)g_sym_name_buf };

    NTSTATUS st = IoCreateDevice(driver_obj, 0u, &dev_name, FILE_DEVICE_UNKNOWN,
                                 0u, FALSE, &d->device_obj);
    if (st != STATUS_SUCCESS)
        return st;
    *(ULONG *)((UCHAR *)d->device_obj + 0x1cu) |= DO_BUFFERED_IO;
    IoCreateSymbolicLink(&sym_name, &dev_name);

    PHYSICAL_ADDRESS ec_phys = { 0x1fd00380u, 0 };
    d->ec_io = (volatile UCHAR *)MmMapIoSpace(ec_phys, 16u, 0u);
    PHYSICAL_ADDRESS gpio_phys = { 0x1fe00110u, 0 };
    d->gpio_io = (volatile ULONG *)MmMapIoSpace(gpio_phys, 32u, 0u);
    if (!d->ec_io) {
        PwrUnload(driver_obj);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    /* Detect KB3310B EC presence (not all 0xFF across brightness/temp/power regs). */
    UCHAR b = ec_read(d, EC_REG_BRIGHTNESS);
    UCHAR t = ec_read(d, EC_REG_TEMP);
    UCHAR p = ec_read(d, EC_REG_BAT_POWER);
    if (b != 0xffu || t != 0xffu || p != 0xffu)
        d->ec_present = 1u;

    UCHAR *drv = (UCHAR *)driver_obj;
    *(PVOID *)(drv + 0x34u) = (PVOID)PwrUnload;
    *(PVOID *)(drv + 0x38u) = (PVOID)PwrCreateClose;
    *(PVOID *)(drv + 0x40u) = (PVOID)PwrCreateClose;
    *(PVOID *)(drv + 0x70u) = (PVOID)PwrIoctl;
    return STATUS_SUCCESS;
}

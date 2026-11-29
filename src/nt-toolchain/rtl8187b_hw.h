/* RTL8187B.SYS — Hardware Layer for Realtek RTL8187B (0bda:8189) + RTL8225z2 RF
 * + Lemote Yeeloong 8089B KB3310B EC RF-Kill (0xF4FA) + QEMU YL8187SIM Transport.
 *
 * Register sequences, timing, EEPROM bit-banging, and PHY/RF tables ported 1:1
 * from upstream Linux drivers/net/wireless/realtek/rtl818x/rtl8187/ (dev.c & rtl8225.c).
 */
#ifndef RTL8187B_HW_H
#define RTL8187B_HW_H

#include "rtl8187b_crypto.h"

typedef uint8_t  UCHAR, BOOLEAN;
typedef uint16_t USHORT, WCHAR;
typedef uint32_t ULONG, UINT, NTSTATUS, NDIS_STATUS, KSPIN_LOCK;
typedef int32_t  LONG;
typedef void    *PVOID, *HANDLE, *NDIS_HANDLE;
typedef struct __attribute__((aligned(8))) { ULONG LowPart; LONG HighPart; } PHYSICAL_ADDRESS, LARGE_INTEGER;

#define TRUE  1u
#define FALSE 0u

#define STATUS_SUCCESS                0x00000000u
#define STATUS_BUFFER_TOO_SMALL       0xC0000023u
#define STATUS_INVALID_PARAMETER      0xC000000Du
#define STATUS_INVALID_DEVICE_REQUEST 0xC0000010u
#define STATUS_DEVICE_NOT_CONNECTED   0xC000009Du

/* Imported USB8089.SYS Kernel URB Exports */
typedef void (*USB8089_ASYNC_CB)(PVOID ctx, NTSTATUS status, ULONG actual_len);
extern ULONG    Usb8089FindDevice(USHORT vid, USHORT pid, ULONG instance);
extern NTSTATUS Usb8089ControlTransfer(ULONG dev_handle, UCHAR bmReqType, UCHAR bReq,
                                       USHORT wValue, USHORT wIndex, PVOID buf, ULONG len,
                                       ULONG *actual_len);
extern NTSTATUS Usb8089BulkTransfer(ULONG dev_handle, UCHAR ep_addr, PVOID buf, ULONG len,
                                    ULONG *actual_len, ULONG timeout_ms);
extern NTSTATUS Usb8089SubmitAsyncBulk(ULONG dev_handle, UCHAR ep_addr, PVOID buf, ULONG len,
                                       USB8089_ASYNC_CB cb, PVOID ctx);
extern void     Usb8089CancelEndpoint(ULONG dev_handle, UCHAR ep_addr);

/* Imported NTOSKRNL / HAL primitives needed by HW layer */
extern void     KeInitializeSpinLock(KSPIN_LOCK *SpinLock);
extern void     KeAcquireSpinLock(KSPIN_LOCK *SpinLock, UCHAR *OldIrql);
extern void     KeReleaseSpinLock(KSPIN_LOCK *SpinLock, UCHAR NewIrql);
extern NTSTATUS KeDelayExecutionThread(char WaitMode, BOOLEAN Alertable, LARGE_INTEGER *Interval);
extern void     KeStallExecutionProcessor(ULONG Microseconds);
extern PVOID    MmMapIoSpace(PHYSICAL_ADDRESS PhysAddr, ULONG Bytes, ULONG CacheEnable);
extern void     MmUnmapIoSpace(PVOID BaseAddress, ULONG Bytes);

static void hw_msleep(ULONG ms)
{
    if (!ms) return;
    ULONG ticks = ms * 10000u;
    LARGE_INTEGER li = { (ULONG)(0u - ticks), -1 };
    KeDelayExecutionThread(0, FALSE, &li);
}

/* ============================================================================
 * Lemote Yeeloong 8089B ENE KB3310B EC RF-Kill (REG_WLAN = 0xF4FA)
 * R13: Serialized across YLPOWER.SYS & RTL8187B.SYS via M0_DIAG->ec_lock_kseg0
 * ============================================================================ */
#define EC_REG_BRIGHTNESS       0xF4F5u
#define EC_REG_TEMP             0xF458u
#define EC_REG_WLAN             0xF4FAu
#define R8187_M0_DIAG_MAGIC     0x44494147u
#define R8187_M0_DIAG_BASE      0xa02ff000u
#define R8187_M0_DIAG_ECLOCK    0x11cu

static KSPIN_LOCK g_r8187_ec_fallback_lock;

static inline KSPIN_LOCK *r8187_get_ec_lock(void)
{
    if (*(const volatile ULONG *)(uintptr_t)R8187_M0_DIAG_BASE == R8187_M0_DIAG_MAGIC) {
        ULONG ptr = *(const volatile ULONG *)(uintptr_t)(R8187_M0_DIAG_BASE + R8187_M0_DIAG_ECLOCK);
        if (ptr >= 0x80200000u && ptr < 0x80300000u && (ptr & 3u) == 0u)
            return (KSPIN_LOCK *)(uintptr_t)ptr;
    }
    return &g_r8187_ec_fallback_lock;
}

static inline ULONG r8187_ec_irq_disable(void)
{
    ULONG sr, masked;
    __asm__ volatile(
        ".set push\n\t"
        ".set noreorder\n\t"
        "mfc0 %0, $12\n\t"
        "nop\n\t"
        "li   %1, -2\n\t"
        "and  %1, %0, %1\n\t"
        "mtc0 %1, $12\n\t"
        "nop\n\t"
        "nop\n\t"
        ".set pop"
        : "=&r"(sr), "=&r"(masked)
        :
        : "memory");
    return sr;
}

static inline void r8187_ec_irq_restore(ULONG sr)
{
    __asm__ volatile(
        ".set push\n\t"
        ".set noreorder\n\t"
        "mtc0 %0, $12\n\t"
        "nop\n\t"
        "nop\n\t"
        ".set pop"
        :
        : "r"(sr)
        : "memory");
}

static u8 ec_raw_read(volatile UCHAR *ec_io, u16 addr)
{
    if (!ec_io) return 0xffu;
    KSPIN_LOCK *lk = r8187_get_ec_lock();
    UCHAR oirql = 0u;
    KeAcquireSpinLock(lk, &oirql);
    ULONG sr = r8187_ec_irq_disable();
    ec_io[1] = (UCHAR)(addr >> 8);
    ec_io[2] = (UCHAR)(addr & 0xffu);
    __asm__ volatile("sync" ::: "memory");
    KeStallExecutionProcessor(3u);
    u8 val = ec_io[3];
    r8187_ec_irq_restore(sr);
    KeReleaseSpinLock(lk, oirql);
    return val;
}

static void ec_raw_write(volatile UCHAR *ec_io, u16 addr, u8 val)
{
    if (!ec_io) return;
    KSPIN_LOCK *lk = r8187_get_ec_lock();
    UCHAR oirql = 0u;
    KeAcquireSpinLock(lk, &oirql);
    ULONG sr = r8187_ec_irq_disable();
    ec_io[1] = (UCHAR)(addr >> 8);
    ec_io[2] = (UCHAR)(addr & 0xffu);
    __asm__ volatile("sync" ::: "memory");
    ec_io[3] = val;
    __asm__ volatile("sync" ::: "memory");
    KeStallExecutionProcessor(3u);
    r8187_ec_irq_restore(sr);
    KeReleaseSpinLock(lk, oirql);
}

/* ============================================================================
 * RTL8187B CSR Register Map (Base 0xFF00), Descriptors & Endpoints
 * ============================================================================ */
#define R8187_REQT_READ               0xC0u
#define R8187_REQT_WRITE              0x40u
#define R8187_REQ_GET_REG             0x05u
#define R8187_REQ_SET_REG             0x05u

#define R8187B_EP_RX                  0x83u
#define R8187B_EP_STATUS              0x89u
#define R8187B_EP_TX_BE               0x06u
#define R8187B_EP_TX_MGMT             0x0Cu

#define SIM_EP_RX                     0x81u
#define SIM_EP_TX                     0x02u

#define CSR_MAC0                      0xFF00u
#define CSR_MAR0                      0xFF08u
#define CSR_TSFT0                     0xFF18u
#define CSR_BRSR                      0xFF2Cu
#define CSR_BSSID0                    0xFF2Eu
#define CSR_RESP_RATE                 0xFF34u
#define CSR_CMD                       0xFF37u
#define CSR_INT_MASK                  0xFF3Cu
#define CSR_TX_CONF                   0xFF40u
#define CSR_RX_CONF                   0xFF44u
#define CSR_INT_TIMEOUT               0xFF48u
#define CSR_EEPROM_CMD                0xFF50u
#define CSR_CONFIG1                   0xFF52u
#define CSR_ANAPARAM                  0xFF54u
#define CSR_MSR                       0xFF58u
#define CSR_CONFIG3                   0xFF59u
#define CSR_CONFIG4                   0xFF5Au
#define CSR_TESTR                     0xFF5Bu
#define CSR_PGSELECT                  0xFF5Eu
#define CSR_ANAPARAM2                 0xFF60u
#define CSR_ATIM_WND                  0xFF72u
#define CSR_BEACON_INT                0xFF70u
#define CSR_BEACON_INT_TIME           0xFF74u
#define CSR_ATIMTR_INT                0xFF76u
#define CSR_CARRIER_SENSE             0xFF79u
#define CSR_PHY0                      0xFF7Cu
#define CSR_RFPINS_OUTPUT             0xFF80u
#define CSR_RFPINS_ENABLE             0xFF82u
#define CSR_RFPINS_SELECT             0xFF84u
#define CSR_RFPINS_INPUT              0xFF86u
#define CSR_RF_PARA                   0xFF88u
#define CSR_RF_TIMING                 0xFF8Cu
#define CSR_HSSI_PARA                 0xFF94u
#define CSR_TX_AGC_CTL                0xFF9Cu
#define CSR_TX_GAIN_CCK               0xFF9Du
#define CSR_TX_GAIN_OFDM              0xFF9Eu
#define CSR_TX_ANTENNA                0xFF9Fu
#define CSR_WPA_CONF                  0xFFB0u
#define CSR_SIFS                      0xFFB4u
#define CSR_DIFS                      0xFFB5u
#define CSR_SLOT                      0xFFB6u
#define CSR_CW_CONF                   0xFFBCu
#define CSR_ACM_CONTROL               0xFFBFu
#define CSR_INT_MIG                   0xFFE2u
#define CSR_TID_AC_MAP                0xFFE8u
#define CSR_ANAPARAM3A                0xFFEEu

#define R818X_CMD_TX_ENABLE           (1u << 2)
#define R818X_CMD_RX_ENABLE           (1u << 3)
#define R818X_CMD_RESET               (1u << 4)

#define R818X_EEPROM_CMD_READ         (1u << 0)
#define R818X_EEPROM_CMD_WRITE        (1u << 1)
#define R818X_EEPROM_CMD_CK           (1u << 2)
#define R818X_EEPROM_CMD_CS           (1u << 3)
#define R818X_EEPROM_CMD_NORMAL       (0u << 6)
#define R818X_EEPROM_CMD_LOAD         (1u << 6)
#define R818X_EEPROM_CMD_PROGRAM      (2u << 6)
#define R818X_EEPROM_CMD_CONFIG       (3u << 6)

#define R818X_CONFIG3_ANAPARAM_WRITE  (1u << 6)
#define R818X_CONFIG4_VCOOFF          (1u << 7)

#define R818X_MSR_NO_LINK             (0u << 2)
#define R818X_MSR_ADHOC               (1u << 2)
#define R818X_MSR_INFRA               (2u << 2)
#define R818X_MSR_ENEDCA              (4u << 2)

#define R818X_RX_CONF_MONITOR         (1u << 0)
#define R818X_RX_CONF_NICMAC          (1u << 1)
#define R818X_RX_CONF_MULTICAST       (1u << 2)
#define R818X_RX_CONF_BROADCAST       (1u << 3)
#define R818X_RX_CONF_DATA            (1u << 18)
#define R818X_RX_CONF_MGMT            (1u << 20)
#define R818X_RX_CONF_BSSID           (1u << 23)
#define R818X_RX_CONF_RX_AUTORESETPHY (1u << 28)
#define R818X_RX_CONF_ONLYERLPKT      (1u << 31)

#define R818X_TX_CONF_LOOPBACK_MAC    (1u << 17)
#define R818X_TX_CONF_DISREQQSIZE     (1u << 28)
#define R818X_TX_CONF_HW_SEQNUM       (1u << 30)

#define R818X_TX_DESC_FLAG_NO_ENC     (1u << 15)
#define R818X_TX_DESC_FLAG_SPLCP      (1u << 16)
#define R818X_TX_DESC_FLAG_MOREFRAG   (1u << 17)

#define R818X_RX_DESC_FLAG_CRC32_ERR  (1u << 13)
#define R818X_RX_DESC_FLAG_RX_ERR     (1u << 15)
#define R818X_RX_DESC_FLAG_DMA_FAIL   (1u << 27)

#define R8187B_ANAPARAM_ON            0x45090658u
#define R8187B_ANAPARAM2_ON           0x727f3f52u
#define R8187B_ANAPARAM3_ON           0x00u
#define R8187B_ANAPARAM_OFF           0x55480658u
#define R8187B_ANAPARAM2_OFF          0x72003f50u
#define R8187B_ANAPARAM3_OFF          0x00u

typedef struct __attribute__((packed)) {
    u32 flags;
    u16 rts_duration;
    u16 len;
    u32 unused_1;
    u16 unused_2;
    u16 tx_duration;
    u32 unused_3;
    u32 retry;
    u32 unused_4[2];
} RTL8187B_TX_HDR; /* 32 bytes */

typedef struct __attribute__((packed)) {
    u32 flags;
    u32 mac_time_lo;
    u32 mac_time_hi;
    u8  sq;
    u8  rssi;
    u8  agc;
    u8  flags2;
    u16 snr_long2end;
    int8_t pwdb_g12;
    u8  fot;
} RTL8187B_RX_HDR; /* 20 bytes */

typedef struct {
    ULONG           usb_handle;
    u8              is_sim;        /* 1 when running over QEMU YL8187SIM usb-serial */
    u8              hw_rev;        /* 0=BvB, 1=BvD, 2=BvE */
    u8              asic_rev;      /* 0=bitbang RF, 1=8051 USB RF */
    u8              cur_channel;   /* 1..14 */
    u16             txpwr_base;
    u8              chan_txpwr[14];
    u8              slot_time;
    u8              aifsn[4];
    u32             rx_conf;
    u8              mac[6];
} R8187_HW;

/* ============================================================================
 * USB Control Register Accessors (PASSIVE_LEVEL)
 * ============================================================================ */
static u8 r8187_read8_idx(R8187_HW *hw, u16 addr, u8 idx)
{
    if (hw->is_sim || !hw->usb_handle) return 0u;
    u8 val = 0u;
    ULONG act = 0u;
    Usb8089ControlTransfer(hw->usb_handle, R8187_REQT_READ, R8187_REQ_GET_REG,
                           addr, (u16)(idx & 3u), &val, 1u, &act);
    return val;
}
static u16 r8187_read16_idx(R8187_HW *hw, u16 addr, u8 idx)
{
    if (hw->is_sim || !hw->usb_handle) return 0u;
    u8 b[2] = {0, 0};
    ULONG act = 0u;
    Usb8089ControlTransfer(hw->usb_handle, R8187_REQT_READ, R8187_REQ_GET_REG,
                           addr, (u16)(idx & 3u), b, 2u, &act);
    return (u16)b[0] | ((u16)b[1] << 8);
}
static u32 r8187_read32_idx(R8187_HW *hw, u16 addr, u8 idx)
{
    if (hw->is_sim || !hw->usb_handle) return 0u;
    u8 b[4] = {0, 0, 0, 0};
    ULONG act = 0u;
    Usb8089ControlTransfer(hw->usb_handle, R8187_REQT_READ, R8187_REQ_GET_REG,
                           addr, (u16)(idx & 3u), b, 4u, &act);
    return (u32)b[0] | ((u32)b[1] << 8) | ((u32)b[2] << 16) | ((u32)b[3] << 24);
}
static void r8187_write8_idx(R8187_HW *hw, u16 addr, u8 val, u8 idx)
{
    if (hw->is_sim || !hw->usb_handle) return;
    ULONG act = 0u;
    Usb8089ControlTransfer(hw->usb_handle, R8187_REQT_WRITE, R8187_REQ_SET_REG,
                           addr, (u16)(idx & 3u), &val, 1u, &act);
}
static void r8187_write16_idx(R8187_HW *hw, u16 addr, u16 val, u8 idx)
{
    if (hw->is_sim || !hw->usb_handle) return;
    u8 b[2] = { (u8)(val & 0xffu), (u8)(val >> 8) };
    ULONG act = 0u;
    Usb8089ControlTransfer(hw->usb_handle, R8187_REQT_WRITE, R8187_REQ_SET_REG,
                           addr, (u16)(idx & 3u), b, 2u, &act);
}
static void r8187_write32_idx(R8187_HW *hw, u16 addr, u32 val, u8 idx)
{
    if (hw->is_sim || !hw->usb_handle) return;
    u8 b[4] = { (u8)val, (u8)(val >> 8), (u8)(val >> 16), (u8)(val >> 24) };
    ULONG act = 0u;
    Usb8089ControlTransfer(hw->usb_handle, R8187_REQT_WRITE, R8187_REQ_SET_REG,
                           addr, (u16)(idx & 3u), b, 4u, &act);
}

#define r8187_read8(h, a)       r8187_read8_idx((h), (a), 0u)
#define r8187_read16(h, a)      r8187_read16_idx((h), (a), 0u)
#define r8187_read32(h, a)      r8187_read32_idx((h), (a), 0u)
#define r8187_write8(h, a, v)   r8187_write8_idx((h), (a), (v), 0u)
#define r8187_write16(h, a, v)  r8187_write16_idx((h), (a), (v), 0u)
#define r8187_write32(h, a, v)  r8187_write32_idx((h), (a), (v), 0u)

/* ============================================================================
 * 93C46 / 93C66 Microwire EEPROM Reader (matches Linux drivers/misc/eeprom/eeprom_93cx6.c)
 * ============================================================================ */
static void eep_pulse(R8187_HW *hw, u8 reg_base)
{
    r8187_write8(hw, CSR_EEPROM_CMD, reg_base | R818X_EEPROM_CMD_CK);
    KeStallExecutionProcessor(10u);
    r8187_write8(hw, CSR_EEPROM_CMD, reg_base);
    KeStallExecutionProcessor(10u);
}

static u16 r8187_eeprom_read16(R8187_HW *hw, u8 word_addr, u8 addr_bits)
{
    /* Startup: CS=0, CK=0, DI=0 -> CS=1 -> send start bit '1', opcode '10', addr[addr_bits-1..0] */
    r8187_write8(hw, CSR_EEPROM_CMD, R818X_EEPROM_CMD_PROGRAM);
    KeStallExecutionProcessor(10u);
    r8187_write8(hw, CSR_EEPROM_CMD, R818X_EEPROM_CMD_PROGRAM | R818X_EEPROM_CMD_CS);
    KeStallExecutionProcessor(10u);

    u32 cmd = (0x6u << addr_bits) | (word_addr & ((1u << addr_bits) - 1u));
    u32 total_bits = 3u + addr_bits;
    for (int i = (int)total_bits - 1; i >= 0; --i) {
        u8 base = R818X_EEPROM_CMD_PROGRAM | R818X_EEPROM_CMD_CS |
                  (((cmd >> i) & 1u) ? R818X_EEPROM_CMD_WRITE : 0u);
        r8187_write8(hw, CSR_EEPROM_CMD, base);
        KeStallExecutionProcessor(10u);
        eep_pulse(hw, base);
    }

    r8187_write8(hw, CSR_EEPROM_CMD, R818X_EEPROM_CMD_PROGRAM | R818X_EEPROM_CMD_CS);
    KeStallExecutionProcessor(10u);

    u16 out = 0u;
    for (u32 i = 0u; i < 16u; ++i) {
        r8187_write8(hw, CSR_EEPROM_CMD, R818X_EEPROM_CMD_PROGRAM | R818X_EEPROM_CMD_CS | R818X_EEPROM_CMD_CK);
        KeStallExecutionProcessor(10u);
        r8187_write8(hw, CSR_EEPROM_CMD, R818X_EEPROM_CMD_PROGRAM | R818X_EEPROM_CMD_CS);
        KeStallExecutionProcessor(10u);
        out = (u16)((out << 1) | ((r8187_read8(hw, CSR_EEPROM_CMD) & R818X_EEPROM_CMD_READ) ? 1u : 0u));
    }

    r8187_write8(hw, CSR_EEPROM_CMD, R818X_EEPROM_CMD_NORMAL);
    KeStallExecutionProcessor(10u);
    return out;
}

/* ============================================================================
 * Baseband PHY & RTL8225z2-B RF Transceiver Programming (1:1 with Linux rtl8225.c)
 * ============================================================================ */
static void r8187_write_phy(R8187_HW *hw, u8 addr, u32 data)
{
    data = (data << 8) | addr | 0x80u;
    r8187_write8(hw, CSR_PHY0 + 3u, (u8)((data >> 24) & 0xffu));
    r8187_write8(hw, CSR_PHY0 + 2u, (u8)((data >> 16) & 0xffu));
    r8187_write8(hw, CSR_PHY0 + 1u, (u8)((data >> 8) & 0xffu));
    r8187_write8(hw, CSR_PHY0 + 0u, (u8)(data & 0xffu));
}
static inline void r8225_write_phy_ofdm(R8187_HW *hw, u8 a, u32 d) { r8187_write_phy(hw, a, d); }
static inline void r8225_write_phy_cck(R8187_HW *hw, u8 a, u32 d)  { r8187_write_phy(hw, a, d | 0x10000u); }

static void r8225_write_bitbang(R8187_HW *hw, u8 addr, u16 data)
{
    u32 bang = ((u32)data << 4) | (addr & 0x0fu);
    u16 reg80 = r8187_read16(hw, CSR_RFPINS_OUTPUT) & 0xfff3u;
    u16 reg82 = r8187_read16(hw, CSR_RFPINS_ENABLE);
    r8187_write16(hw, CSR_RFPINS_ENABLE, reg82 | 0x0007u);
    u16 reg84 = r8187_read16(hw, CSR_RFPINS_SELECT);
    r8187_write16(hw, CSR_RFPINS_SELECT, reg84 | 0x0007u);
    KeStallExecutionProcessor(10u);

    r8187_write16(hw, CSR_RFPINS_OUTPUT, reg80 | (1u << 2));
    KeStallExecutionProcessor(2u);
    r8187_write16(hw, CSR_RFPINS_OUTPUT, reg80);
    KeStallExecutionProcessor(10u);

    for (int i = 15; i >= 0; --i) {
        u16 reg = (u16)(reg80 | ((bang >> i) & 1u));
        if (i & 1) r8187_write16(hw, CSR_RFPINS_OUTPUT, reg);
        r8187_write16(hw, CSR_RFPINS_OUTPUT, reg | (1u << 1));
        r8187_write16(hw, CSR_RFPINS_OUTPUT, reg | (1u << 1));
        if (!(i & 1)) r8187_write16(hw, CSR_RFPINS_OUTPUT, reg);
    }
    r8187_write16(hw, CSR_RFPINS_OUTPUT, reg80 | (1u << 2));
    KeStallExecutionProcessor(10u);
    r8187_write16(hw, CSR_RFPINS_OUTPUT, reg80 | (1u << 2));
    r8187_write16(hw, CSR_RFPINS_SELECT, reg84);
}

static void r8225_write_8051(R8187_HW *hw, u8 addr, u16 data)
{
    u16 reg80 = r8187_read16(hw, CSR_RFPINS_OUTPUT);
    u16 reg82 = r8187_read16(hw, CSR_RFPINS_ENABLE);
    u16 reg84 = r8187_read16(hw, CSR_RFPINS_SELECT);
    reg80 &= ~(3u << 2);
    reg84 &= ~0x0fu;

    r8187_write16(hw, CSR_RFPINS_ENABLE, reg82 | 0x0007u);
    r8187_write16(hw, CSR_RFPINS_SELECT, reg84 | 0x0007u);
    KeStallExecutionProcessor(10u);
    r8187_write16(hw, CSR_RFPINS_OUTPUT, reg80 | (1u << 2));
    KeStallExecutionProcessor(2u);
    r8187_write16(hw, CSR_RFPINS_OUTPUT, reg80);
    KeStallExecutionProcessor(10u);

    u8 le[2] = { (u8)(data & 0xffu), (u8)(data >> 8) };
    ULONG act = 0u;
    Usb8089ControlTransfer(hw->usb_handle, R8187_REQT_WRITE, R8187_REQ_SET_REG,
                           addr, 0x8225u, le, 2u, &act);

    r8187_write16(hw, CSR_RFPINS_OUTPUT, reg80 | (1u << 2));
    KeStallExecutionProcessor(10u);
    r8187_write16(hw, CSR_RFPINS_OUTPUT, reg80 | (1u << 2));
    r8187_write16(hw, CSR_RFPINS_SELECT, reg84);
}

static void r8225_write(R8187_HW *hw, u8 addr, u16 data)
{
    if (hw->is_sim) return;
    if (hw->asic_rev) r8225_write_8051(hw, addr, data);
    else              r8225_write_bitbang(hw, addr, data);
}

static const u16 g_r8225z2_rxgain[95] = {
    0x0400,0x0401,0x0402,0x0403,0x0404,0x0405,0x0408,0x0409,
    0x040a,0x040b,0x0502,0x0503,0x0504,0x0505,0x0540,0x0541,
    0x0542,0x0543,0x0544,0x0545,0x0580,0x0581,0x0582,0x0583,
    0x0584,0x0585,0x0588,0x0589,0x058a,0x058b,0x0643,0x0644,
    0x0645,0x0680,0x0681,0x0682,0x0683,0x0684,0x0685,0x0688,
    0x0689,0x068a,0x068b,0x068c,0x0742,0x0743,0x0744,0x0745,
    0x0780,0x0781,0x0782,0x0783,0x0784,0x0785,0x0788,0x0789,
    0x078a,0x078b,0x078c,0x078d,0x0790,0x0791,0x0792,0x0793,
    0x0794,0x0795,0x0798,0x0799,0x079a,0x079b,0x079c,0x079d,
    0x07a0,0x07a1,0x07a2,0x07a3,0x07a4,0x07a5,0x07a8,0x07a9,
    0x03aa,0x03ab,0x03ac,0x03ad,0x03b0,0x03b1,0x03b2,0x03b3,
    0x03b4,0x03b5,0x03b8,0x03b9,0x03ba,0x03bb,0x03bb
};

static const u8 g_r8225z2_agc[128] = {
    0x5e,0x5e,0x5e,0x5e,0x5d,0x5b,0x59,0x57,0x55,0x53,0x51,0x4f,
    0x4d,0x4b,0x49,0x47,0x45,0x43,0x41,0x3f,0x3d,0x3b,0x39,0x37,
    0x35,0x33,0x31,0x2f,0x2d,0x2b,0x29,0x27,0x25,0x23,0x21,0x1f,
    0x1d,0x1b,0x19,0x17,0x15,0x13,0x11,0x0f,0x0d,0x0b,0x09,0x07,
    0x05,0x03,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,
    0x01,0x01,0x01,0x01,0x19,0x19,0x19,0x19,0x19,0x19,0x19,0x19,
    0x19,0x20,0x21,0x22,0x23,0x24,0x25,0x26,0x26,0x27,0x27,0x28,
    0x28,0x29,0x2a,0x2a,0x2a,0x2b,0x2b,0x2b,0x2c,0x2c,0x2c,0x2d,
    0x2d,0x2d,0x2d,0x2e,0x2e,0x2e,0x2e,0x2f,0x2f,0x2f,0x30,0x30,
    0x31,0x31,0x31,0x31,0x31,0x31,0x31,0x31,0x31,0x31,0x31,0x31,
    0x31,0x31,0x31,0x31,0x31,0x31,0x31,0x31
};

static const u8 g_r8225z2_ofdm[60] = {
    0x10,0x0d,0x01,0x00,0x14,0xfb,0xfb,0x60,0x00,0x60,0x00,0x00,0x00,0x5c,0x00,0x00,
    0x40,0x00,0x40,0x00,0x00,0x00,0xa8,0x26,0x32,0x33,0x07,0xa5,0x6f,0x55,0xc8,0xb3,
    0x0a,0xe1,0x2C,0x8a,0x86,0x83,0x34,0x0f,0x4f,0x24,0x6f,0xc2,0x6b,0x40,0x80,0x00,
    0xc0,0xc1,0x58,0xf1,0x00,0xe4,0x90,0x3e,0x6d,0x3c,0xfb,0x07
};

static const u8 g_r8225z2_txpwr_cck[32] = {
    0x36,0x35,0x2e,0x25,0x1c,0x12,0x09,0x04,
    0x30,0x2f,0x29,0x21,0x19,0x10,0x08,0x03,
    0x2b,0x2a,0x25,0x1e,0x16,0x0e,0x07,0x03,
    0x26,0x25,0x21,0x1b,0x14,0x0d,0x06,0x03
};

static const u8 g_r8225z2_txpwr_cck_ch14[32] = {
    0x36,0x35,0x2e,0x1b,0x00,0x00,0x00,0x00,
    0x30,0x2f,0x29,0x15,0x00,0x00,0x00,0x00,
    0x30,0x2f,0x29,0x15,0x00,0x00,0x00,0x00,
    0x30,0x2f,0x29,0x15,0x00,0x00,0x00,0x00
};

static const u16 g_r8225_chan[14] = {
    0x085cu,0x08dcu,0x095cu,0x09dcu,0x0a5cu,0x0adcu,0x0b5cu,
    0x0bdcu,0x0c5cu,0x0cdcu,0x0d5cu,0x0ddcu,0x0e5cu,0x0f72u
};

static void r8225z2_b_rf_init(R8187_HW *hw)
{
    if (hw->is_sim) return;
    r8225_write(hw, 0x0, 0x0B7); r8225_write(hw, 0x1, 0xEE0);
    r8225_write(hw, 0x2, 0x44D); r8225_write(hw, 0x3, 0x441);
    r8225_write(hw, 0x4, 0x8C3); r8225_write(hw, 0x5, 0xC72);
    r8225_write(hw, 0x6, 0x0E6); r8225_write(hw, 0x7, 0x82A);
    r8225_write(hw, 0x8, 0x03F); r8225_write(hw, 0x9, 0x335);
    r8225_write(hw, 0xa, 0x9D4); r8225_write(hw, 0xb, 0x7BB);
    r8225_write(hw, 0xc, 0x850); r8225_write(hw, 0xd, 0xCDF);
    r8225_write(hw, 0xe, 0x02B); r8225_write(hw, 0xf, 0x114);

    r8225_write(hw, 0x0, 0x1B7);
    for (u32 i = 0u; i < 95u; ++i) {
        r8225_write(hw, 0x1, (u16)(i + 1u));
        r8225_write(hw, 0x2, g_r8225z2_rxgain[i]);
    }
    r8225_write(hw, 0x3, 0x080);
    r8225_write(hw, 0x5, 0x004);
    r8225_write(hw, 0x0, 0x0B7);
    r8225_write(hw, 0x2, 0xC4D);
    r8225_write(hw, 0x2, 0x44D);
    r8225_write(hw, 0x0, 0x2BF);

    r8187_write8(hw, CSR_TX_GAIN_CCK, 0x03u);
    r8187_write8(hw, CSR_TX_GAIN_OFDM, 0x07u);
    r8187_write8(hw, CSR_TX_ANTENNA, 0x03u);

    r8225_write_phy_ofdm(hw, 0x80u, 0x12u);
    for (u32 i = 0u; i < 128u; ++i) {
        r8225_write_phy_ofdm(hw, 0x0Fu, g_r8225z2_agc[i]);
        r8225_write_phy_ofdm(hw, 0x0Eu, 0x80u + i);
        r8225_write_phy_ofdm(hw, 0x0Eu, 0u);
    }
    r8225_write_phy_ofdm(hw, 0x80u, 0x10u);

    for (u32 i = 0u; i < 60u; ++i)
        r8225_write_phy_ofdm(hw, (u8)i, g_r8225z2_ofdm[i]);

    r8225_write_phy_ofdm(hw, 0x97u, 0x46u);
    r8225_write_phy_ofdm(hw, 0xa4u, 0xb6u);
    r8225_write_phy_ofdm(hw, 0x85u, 0xfcu);
    r8225_write_phy_cck(hw, 0xc1u, 0x88u);
}

static void r8225z2_b_set_tx_power(R8187_HW *hw, u8 channel)
{
    if (hw->is_sim || channel < 1u || channel > 14u) return;
    u8 raw = hw->chan_txpwr[channel - 1u];
    u8 cck_pwr  = raw & 0x0fu;
    u8 ofdm_pwr = raw >> 4;

    cck_pwr += (hw->hw_rev == 0u) ? 0u : 7u;
    cck_pwr += (u8)(hw->txpwr_base & 0x0fu);
    if (cck_pwr > 35u) cck_pwr = 35u;

    if (ofdm_pwr > 15u)
        ofdm_pwr = (hw->hw_rev == 0u) ? 17u : 25u;
    else
        ofdm_pwr += (hw->hw_rev == 0u) ? 2u : 10u;
    ofdm_pwr += (u8)((hw->txpwr_base >> 4) & 0x0fu);
    if (ofdm_pwr > 35u) ofdm_pwr = 35u;

    const u8 *tmp = (channel == 14u) ? g_r8225z2_txpwr_cck_ch14 : g_r8225z2_txpwr_cck;
    if (hw->hw_rev == 0u) {
        if (cck_pwr > 11u) tmp += 16;
        else if (cck_pwr > 6u) tmp += 8;
    } else {
        if (cck_pwr > 17u) tmp += 24;
        else if (cck_pwr > 11u) tmp += 16;
        else if (cck_pwr > 5u) tmp += 8;
    }

    for (u8 i = 0u; i < 8u; ++i)
        r8225_write_phy_cck(hw, 0x44u + i, tmp[i]);

    r8187_write8(hw, CSR_TX_GAIN_CCK, (u8)(cck_pwr << 1));
    hw_msleep(1u);
    r8187_write8(hw, CSR_TX_GAIN_OFDM, (u8)(ofdm_pwr << 1));

    u8 v87 = 0x50u;
    if (hw->hw_rev == 0u)
        v87 = (ofdm_pwr <= 11u) ? 0x60u : 0x5cu;
    else if (ofdm_pwr <= 11u)
        v87 = 0x5cu;
    else if (ofdm_pwr <= 17u)
        v87 = 0x54u;
    r8225_write_phy_ofdm(hw, 0x87u, v87);
    r8225_write_phy_ofdm(hw, 0x89u, v87);
    hw_msleep(1u);
}

static void r8187_hw_set_channel(R8187_HW *hw, u8 channel)
{
    if (channel < 1u || channel > 14u) channel = 1u;
    hw->cur_channel = channel;
    if (hw->is_sim) return;

    u32 txc = r8187_read32(hw, CSR_TX_CONF);
    r8187_write32(hw, CSR_TX_CONF, txc | R818X_TX_CONF_LOOPBACK_MAC);
    r8225z2_b_set_tx_power(hw, channel);
    r8225_write(hw, 0x7u, g_r8225_chan[channel - 1u]);
    hw_msleep(10u);
    r8187_write32(hw, CSR_TX_CONF, txc);
}

static void r8187_set_anaparam(R8187_HW *hw, u8 rfon)
{
    if (hw->is_sim) return;
    u32 a1 = rfon ? R8187B_ANAPARAM_ON  : R8187B_ANAPARAM_OFF;
    u32 a2 = rfon ? R8187B_ANAPARAM2_ON : R8187B_ANAPARAM2_OFF;
    u8  a3 = rfon ? R8187B_ANAPARAM3_ON : R8187B_ANAPARAM3_OFF;

    r8187_write8(hw, CSR_EEPROM_CMD, R818X_EEPROM_CMD_CONFIG);
    u8 c3 = r8187_read8(hw, CSR_CONFIG3) | R818X_CONFIG3_ANAPARAM_WRITE;
    r8187_write8(hw, CSR_CONFIG3, c3);
    r8187_write32(hw, CSR_ANAPARAM, a1);
    r8187_write32(hw, CSR_ANAPARAM2, a2);
    r8187_write8(hw, CSR_ANAPARAM3A, a3);
    c3 &= ~R818X_CONFIG3_ANAPARAM_WRITE;
    r8187_write8(hw, CSR_CONFIG3, c3);
    r8187_write8(hw, CSR_EEPROM_CMD, R818X_EEPROM_CMD_NORMAL);
}

static const u8 g_r8187b_reg_table[][3] = {
    {0xF0,0x32,0},{0xF1,0x32,0},{0xF2,0x00,0},{0xF3,0x00,0},
    {0xF4,0x32,0},{0xF5,0x43,0},{0xF6,0x00,0},{0xF7,0x00,0},
    {0xF8,0x46,0},{0xF9,0xA4,0},{0xFA,0x00,0},{0xFB,0x00,0},
    {0xFC,0x96,0},{0xFD,0xA4,0},{0xFE,0x00,0},{0xFF,0x00,0},
    {0x58,0x4B,1},{0x59,0x00,1},{0x5A,0x4B,1},{0x5B,0x00,1},
    {0x60,0x4B,1},{0x61,0x09,1},{0x62,0x4B,1},{0x63,0x09,1},
    {0xCE,0x0F,1},{0xCF,0x00,1},{0xF0,0x4E,1},{0xF1,0x01,1},
    {0xF2,0x02,1},{0xF3,0x03,1},{0xF4,0x04,1},{0xF5,0x05,1},
    {0xF6,0x06,1},{0xF7,0x07,1},{0xF8,0x08,1},
    {0x4E,0x00,2},{0x0C,0x04,2},{0x21,0x61,2},{0x22,0x68,2},
    {0x23,0x6F,2},{0x24,0x76,2},{0x25,0x7D,2},{0x26,0x84,2},
    {0x27,0x8D,2},{0x4D,0x08,2},{0x50,0x05,2},{0x51,0xF5,2},
    {0x52,0x04,2},{0x53,0xA0,2},{0x54,0x1F,2},{0x55,0x23,2},
    {0x56,0x45,2},{0x57,0x67,2},{0x58,0x08,2},{0x59,0x08,2},
    {0x5A,0x08,2},{0x5B,0x08,2},{0x60,0x08,2},{0x61,0x08,2},
    {0x62,0x08,2},{0x63,0x08,2},{0x64,0xCF,2},
    {0x5B,0x40,0},{0x84,0x88,0},{0x85,0x24,0},{0x88,0x54,0},
    {0x8B,0xB8,0},{0x8C,0x07,0},{0x8D,0x00,0},{0x94,0x1B,0},
    {0x95,0x12,0},{0x96,0x00,0},{0x97,0x06,0},{0x9D,0x1A,0},
    {0x9F,0x10,0},{0xB4,0x22,0},{0xBE,0x80,0},{0xDB,0x00,0},
    {0xEE,0x00,0},{0x4C,0x00,2},
    {0x9F,0x00,3},{0x8C,0x01,0},{0x8D,0x10,0},{0x8E,0x08,0},{0x8F,0x00,0}
};

static void r8187_hw_conf_erp(R8187_HW *hw, u8 short_slot, u8 short_preamble)
{
    if (hw->is_sim) return;
    u8 difs = short_slot ? 0x1cu : 0x32u;
    u8 eifs = short_slot ? 0x53u : 0x5bu;
    hw->slot_time = short_slot ? 0x09u : 0x14u;

    r8187_write8(hw, CSR_SIFS, 0x22u);
    r8187_write8(hw, CSR_SLOT, hw->slot_time);
    r8187_write8(hw, CSR_DIFS, difs);
    r8187_write8(hw, CSR_BRSR + 1u, eifs);

    u16 ack_to = (u16)(112u + 48u + difs + (short_preamble ? 72u : 144u));
    r8187_write8(hw, CSR_CARRIER_SENSE, (u8)((ack_to + 3u) / 4u));

    static const u16 ac_addrs[4] = { 0xFFF0u, 0xFFF4u, 0xFFFCu, 0xFFF8u };
    for (u32 q = 0u; q < 4u; ++q)
        r8187_write8(hw, ac_addrs[q], (u8)(hw->aifsn[q] * hw->slot_time + 0x0au));
}

static void r8187_hw_set_bssid(R8187_HW *hw, const u8 bssid[6], u8 linked)
{
    if (hw->is_sim) return;
    for (u32 i = 0u; i < 6u; ++i)
        r8187_write8(hw, (u16)(CSR_BSSID0 + i), bssid ? bssid[i] : 0u);
    u8 msr = R818X_MSR_ENEDCA | (linked ? R818X_MSR_INFRA : R818X_MSR_NO_LINK);
    r8187_write8(hw, CSR_MSR, msr);
}

static void r8187_hw_set_rx_filter(R8187_HW *hw, u8 scan_all_bss)
{
    if (hw->is_sim) return;
    u32 rc = R818X_RX_CONF_MGMT | R818X_RX_CONF_DATA |
             R818X_RX_CONF_BROADCAST | R818X_RX_CONF_MULTICAST |
             R818X_RX_CONF_NICMAC | R818X_RX_CONF_BSSID |
             (7u << 13) | (7u << 10) |
             R818X_RX_CONF_RX_AUTORESETPHY | R818X_RX_CONF_ONLYERLPKT;
    if (scan_all_bss)
        rc |= R818X_RX_CONF_MONITOR;
    hw->rx_conf = rc;
    r8187_write32(hw, CSR_RX_CONF, rc);
}

/* Probe EEPROM (MAC + Channel TX Power) & run full rtl8187b_init_hw + rtl8225z2_b_rf_init */
static int r8187_hw_probe_and_start(R8187_HW *hw)
{
    if (hw->is_sim) {
        /* Configure FTDI usb-serial bridge cleanly (RESET + 3Mbaud + LatencyTimer=2ms) */
        ULONG act = 0u;
        Usb8089ControlTransfer(hw->usb_handle, 0x40u, 0x00u /* FTDI_RESET */, 0u, 0u, 0, 0u, &act);
        Usb8089ControlTransfer(hw->usb_handle, 0x40u, 0x03u /* FTDI_BAUD */, 0x0001u, 0u, 0, 0u, &act);
        Usb8089ControlTransfer(hw->usb_handle, 0x40u, 0x09u /* FTDI_LATENCY */, 2u, 0u, 0, 0u, &act);
        if ((hw->mac[0] | hw->mac[1] | hw->mac[2] | hw->mac[3] | hw->mac[4] | hw->mac[5]) == 0u) {
            hw->mac[0] = 0x02u; hw->mac[1] = 0x80u; hw->mac[2] = 0x89u;
            hw->mac[3] = 0x81u; hw->mac[4] = 0x87u; hw->mac[5] = 0x01u;
        }
        hw->cur_channel = 1u;
        return 0;
    }

    /* 1. Read EEPROM width, MAC address & per-channel TX power */
    u8 addr_bits = (r8187_read32(hw, CSR_RX_CONF) & (1u << 6)) ? 8u : 6u;
    r8187_write8(hw, CSR_EEPROM_CMD, R818X_EEPROM_CMD_CONFIG);
    KeStallExecutionProcessor(10u);

    u16 m0 = r8187_eeprom_read16(hw, 0x07u, addr_bits);
    u16 m1 = r8187_eeprom_read16(hw, 0x08u, addr_bits);
    u16 m2 = r8187_eeprom_read16(hw, 0x09u, addr_bits);
    u8 mac_cand[6] = { (u8)m0, (u8)(m0 >> 8), (u8)m1, (u8)(m1 >> 8), (u8)m2, (u8)(m2 >> 8) };

    u32 ch_idx = 0u;
    for (u8 i = 0u; i < 3u; ++i) {
        u16 p = r8187_eeprom_read16(hw, 0x16u + i, addr_bits);
        hw->chan_txpwr[ch_idx++] = (u8)(p & 0xffu);
        hw->chan_txpwr[ch_idx++] = (u8)(p >> 8);
    }
    for (u8 i = 0u; i < 2u; ++i) {
        u16 p = r8187_eeprom_read16(hw, 0x3Du + i, addr_bits);
        hw->chan_txpwr[ch_idx++] = (u8)(p & 0xffu);
        hw->chan_txpwr[ch_idx++] = (u8)(p >> 8);
    }
    hw->chan_txpwr[ch_idx++] = (u8)(r8187_eeprom_read16(hw, 0x1Bu, addr_bits) & 0xffu);
    hw->chan_txpwr[ch_idx++] = (u8)(r8187_eeprom_read16(hw, 0x0Au, addr_bits) & 0xffu);
    {
        u16 p = r8187_eeprom_read16(hw, 0x1Cu, addr_bits);
        hw->chan_txpwr[ch_idx++] = (u8)(p & 0xffu);
        hw->chan_txpwr[ch_idx++] = (u8)(p >> 8);
    }
    hw->txpwr_base = r8187_eeprom_read16(hw, 0x05u, addr_bits);

    u8 pgs = r8187_read8(hw, CSR_PGSELECT) & ~1u;
    r8187_write8(hw, CSR_PGSELECT, pgs | 1u);
    hw->asic_rev = r8187_read8(hw, 0xFFFEu) & 0x03u;
    r8187_write8(hw, CSR_PGSELECT, pgs);
    r8187_write8(hw, CSR_EEPROM_CMD, R818X_EEPROM_CMD_NORMAL);

    u8 rev_reg = r8187_read8(hw, 0xFFE1u);
    hw->hw_rev = (rev_reg <= 2u) ? rev_reg : 0u;

    /* 2. Execute rtl8187b_init_hw */
    r8187_set_anaparam(hw, 1u);

    /* PLL power-saving reset sequence on 8187B */
    r8187_write8(hw, 0xFF61u, 0x10u);
    u8 r62 = r8187_read8(hw, 0xFF62u);
    r8187_write8(hw, 0xFF62u, r62 & ~(1u << 5));
    r8187_write8(hw, 0xFF62u, r62 | (1u << 5));

    /* CMD reset + EEPROM autoload */
    u8 cmd = (r8187_read8(hw, CSR_CMD) & (1u << 1)) | R818X_CMD_RESET;
    r8187_write8(hw, CSR_CMD, cmd);
    for (u32 w = 0u; w < 15u; ++w) {
        hw_msleep(2u);
        if (!(r8187_read8(hw, CSR_CMD) & R818X_CMD_RESET)) break;
    }
    r8187_write8(hw, CSR_EEPROM_CMD, R818X_EEPROM_CMD_LOAD);
    for (u32 w = 0u; w < 15u; ++w) {
        hw_msleep(4u);
        if (!(r8187_read8(hw, CSR_EEPROM_CMD) & R818X_EEPROM_CMD_CONFIG)) break;
    }

    /* Validate MAC (fallback to autoloaded CSR_MAC0 or local MAC) */
    if ((mac_cand[0] & 1u) ||
        (mac_cand[0] == 0u && mac_cand[1] == 0u && mac_cand[2] == 0u &&
         mac_cand[3] == 0u && mac_cand[4] == 0u && mac_cand[5] == 0u)) {
        for (u32 i = 0u; i < 6u; ++i)
            mac_cand[i] = r8187_read8(hw, (u16)(CSR_MAC0 + i));
    }
    if ((mac_cand[0] & 1u) ||
        (mac_cand[0] == 0u && mac_cand[1] == 0u && mac_cand[2] == 0u)) {
        mac_cand[0] = 0x02u; mac_cand[1] = 0x80u; mac_cand[2] = 0x89u;
        mac_cand[3] = 0x81u; mac_cand[4] = 0x87u; mac_cand[5] = 0x01u;
    }
    c_mem_copy(hw->mac, mac_cand, 6u);

    r8187_set_anaparam(hw, 1u);
    r8187_write16(hw, CSR_RESP_RATE, 0x0FFFu);
    r8187_write8(hw, CSR_CW_CONF, r8187_read8(hw, CSR_CW_CONF) | (1u << 1));

    r8187_write16_idx(hw, 0xFFE0u, 0x0FFFu, 1u);
    r8187_write8_idx(hw, 0xFFE2u, 0x00u, 1u);
    r8187_write16_idx(hw, 0xFFD4u, 0xFFFFu, 1u);

    r8187_write8(hw, CSR_EEPROM_CMD, R818X_EEPROM_CMD_CONFIG);
    r8187_write8(hw, CSR_CONFIG1, (r8187_read8(hw, CSR_CONFIG1) & 0x3Fu) | 0x80u);
    for (u32 i = 0u; i < 6u; ++i)
        r8187_write8(hw, (u16)(CSR_MAC0 + i), hw->mac[i]);
    r8187_write8(hw, CSR_EEPROM_CMD, R818X_EEPROM_CMD_NORMAL);

    r8187_write8(hw, CSR_WPA_CONF, 0u);
    for (u32 i = 0u; i < sizeof(g_r8187b_reg_table) / 3u; ++i) {
        r8187_write8_idx(hw, (u16)(0xFF00u | g_r8187b_reg_table[i][0]),
                         g_r8187b_reg_table[i][1], g_r8187b_reg_table[i][2]);
    }

    r8187_write16(hw, CSR_TID_AC_MAP, 0xFA50u);
    r8187_write16(hw, CSR_INT_MIG, 0u);
    r8187_write32_idx(hw, 0xFFF0u, 0u, 1u);
    r8187_write32_idx(hw, 0xFFF4u, 0u, 1u);
    r8187_write8_idx(hw, 0xFFF8u, 0u, 1u);
    r8187_write32(hw, CSR_RF_TIMING, 0x00004001u);
    r8187_write16_idx(hw, 0xFF72u, 0x569Au, 2u);

    r8187_write16(hw, CSR_RFPINS_OUTPUT, 0x0480u);
    r8187_write16(hw, CSR_RFPINS_SELECT, 0x2488u);
    r8187_write16(hw, CSR_RFPINS_ENABLE, 0x1FFFu);
    hw_msleep(100u);

    r8225z2_b_rf_init(hw);

    r8187_write8(hw, CSR_CMD, R818X_CMD_TX_ENABLE | R818X_CMD_RX_ENABLE);
    r8187_write16(hw, CSR_INT_MASK, 0xFFFFu);

    r8187_write8(hw, 0xFE41u, 0xF4u);
    r8187_write8(hw, 0xFE40u, 0x00u);
    r8187_write8(hw, 0xFE42u, 0x00u);
    r8187_write8(hw, 0xFE42u, 0x01u);
    r8187_write8(hw, 0xFE40u, 0x0Fu);
    r8187_write8(hw, 0xFE42u, 0x00u);
    r8187_write8(hw, 0xFE42u, 0x01u);

    r8187_write8(hw, 0xFFDBu, r8187_read8(hw, 0xFFDBu) | (1u << 2));
    r8187_write16_idx(hw, 0xFF72u, 0x59FAu, 3u);
    r8187_write16_idx(hw, 0xFF74u, 0x59D2u, 3u);
    r8187_write16_idx(hw, 0xFF76u, 0x59D2u, 3u);
    r8187_write16_idx(hw, 0xFF78u, 0x19FAu, 3u);
    r8187_write16_idx(hw, 0xFF7Au, 0x19FAu, 3u);
    r8187_write16_idx(hw, 0xFF7Cu, 0x00D0u, 3u);
    r8187_write8(hw, 0xFF61u, 0u);
    r8187_write8_idx(hw, 0xFF80u, 0x0Fu, 1u);
    r8187_write8_idx(hw, 0xFF83u, 0x03u, 1u);
    r8187_write8(hw, 0xFFDAu, 0x10u);
    r8187_write8_idx(hw, 0xFF4Du, 0x08u, 2u);
    r8187_write32(hw, CSR_HSSI_PARA, 0x0600321Bu);
    r8187_write16_idx(hw, 0xFFECu, 0x0800u, 1u);

    hw->slot_time = 0x09u;
    hw->aifsn[0] = 2u; hw->aifsn[1] = 2u; hw->aifsn[2] = 7u; hw->aifsn[3] = 3u;
    r8187_write8(hw, CSR_ACM_CONTROL, 0u);
    r8187_write8(hw, CSR_MSR, R818X_MSR_ENEDCA);

    /* Configure RX_CONF & TX_CONF */
    r8187_hw_set_rx_filter(hw, 0u);
    r8187_write8(hw, CSR_TX_AGC_CTL, r8187_read8(hw, CSR_TX_AGC_CTL) & ~0x07u);
    r8187_write32(hw, CSR_TX_CONF,
                  R818X_TX_CONF_HW_SEQNUM | R818X_TX_CONF_DISREQQSIZE |
                  (7u << 8) | (7u << 0) | (7u << 21));
    r8187_write32(hw, CSR_MAR0 + 0u, 0xffffffffu);
    r8187_write32(hw, CSR_MAR0 + 4u, 0xffffffffu);
    r8187_write16(hw, CSR_ATIM_WND, 2u);
    r8187_write16(hw, CSR_ATIMTR_INT, 100u);
    r8187_write16(hw, CSR_BEACON_INT, 100u);
    r8187_write16(hw, CSR_BEACON_INT_TIME, 100u);

    r8187_hw_conf_erp(hw, 1u, 1u);
    r8187_hw_set_channel(hw, 1u);
    return 0;
}

static void r8187_hw_stop(R8187_HW *hw)
{
    if (!hw->usb_handle) return;
    if (!hw->is_sim) {
        r8187_write16(hw, CSR_INT_MASK, 0u);
        u8 c = r8187_read8(hw, CSR_CMD) & ~(R818X_CMD_TX_ENABLE | R818X_CMD_RX_ENABLE);
        r8187_write8(hw, CSR_CMD, c);
        r8225_write(hw, 0x4u, 0x001fu);
        r8187_set_anaparam(hw, 0u);
        r8187_write8(hw, CSR_EEPROM_CMD, R818X_EEPROM_CMD_CONFIG);
        r8187_write8(hw, CSR_CONFIG4, r8187_read8(hw, CSR_CONFIG4) | R818X_CONFIG4_VCOOFF);
        r8187_write8(hw, CSR_EEPROM_CMD, R818X_EEPROM_CMD_NORMAL);
    }
    Usb8089CancelEndpoint(hw->usb_handle, 0xffu);
}

#endif /* RTL8187B_HW_H */

/* USB8089.SYS — M4.1 OHCI 1.0 + EHCI 1.0 Dual-Engine Host Controller & USB Core
 * Supports:
 *   - NEC uPD720102 OHCI/EHCI (00:09.0/1, bonito_irq 39 / IP6)
 *   - AMD CS5536 OHCI/EHCI (00:0e.4/5, XT-PIC IRQ 11 / IP2)
 *   - Generic PCI OHCI (0x0C0310) & EHCI (0x0C0320) for QEMU verification
 *   - Companion port routing (480M High-Speed on EHCI, 1.5M/12M handoff to OHCI)
 *   - 1-level External USB Hub enumeration & hotplug
 *   - M4.3 RTL8187B (0bda:8189) kernel URB exports (Control / Sync Bulk / Async Bulk)
 */
#ifndef USB8089_HCD_H
#define USB8089_HCD_H

#include "usb8089_defs.h"

#define HC_TYPE_OHCI  1u
#define HC_TYPE_EHCI  2u

#define USB_SPEED_LOW  0u
#define USB_SPEED_FULL 1u
#define USB_SPEED_HIGH 2u

/* OHCI Operational Registers */
#define OHCI_REVISION         0x00u
#define OHCI_CONTROL          0x04u
#define OHCI_CMDSTATUS        0x08u
#define OHCI_INTRSTATUS       0x0Cu
#define OHCI_INTRENABLE       0x10u
#define OHCI_INTRDISABLE      0x14u
#define OHCI_HCCA_REG         0x18u
#define OHCI_PERIODCURRENT    0x1Cu
#define OHCI_CTRLHEADED       0x20u
#define OHCI_CTRLCURRENTED    0x24u
#define OHCI_BULKHEADED       0x28u
#define OHCI_BULKCURRENTED    0x2Cu
#define OHCI_DONEHEAD         0x30u
#define OHCI_FMINTERVAL       0x34u
#define OHCI_FMREMAINING      0x38u
#define OHCI_FMNUMBER         0x3Cu
#define OHCI_PERIODICSTART    0x40u
#define OHCI_LSTHRESH         0x44u
#define OHCI_RHDESCA          0x48u
#define OHCI_RHDESCB          0x4Cu
#define OHCI_RHSTATUS         0x50u
#define OHCI_RHPORTSTATUS(p)  (0x54u + ((p) * 4u))

#define OHCI_CTRL_PLE         (1u << 2)
#define OHCI_CTRL_CLE         (1u << 4)
#define OHCI_CTRL_BLE         (1u << 5)
#define OHCI_CTRL_HCFS_MASK   (3u << 6)
#define OHCI_CTRL_HCFS_RESET  (0u << 6)
#define OHCI_CTRL_HCFS_OPER   (2u << 6)
#define OHCI_CTRL_IR          (1u << 8)

#define OHCI_CMD_HCR          (1u << 0)
#define OHCI_CMD_CLF          (1u << 1)
#define OHCI_CMD_BLF          (1u << 2)
#define OHCI_CMD_OCR          (1u << 3)

#define OHCI_INTR_WDH         (1u << 1)
#define OHCI_INTR_SF          (1u << 2)
#define OHCI_INTR_RHSC        (1u << 6)
#define OHCI_INTR_MIE         (1u << 31)

#define OHCI_RHS_LPSC         (1u << 16)
#define OHCI_RH_CCS           (1u << 0)
#define OHCI_RH_PES           (1u << 1)
#define OHCI_RH_PRS           (1u << 4)
#define OHCI_RH_PPS           (1u << 8)
#define OHCI_RH_LSDA          (1u << 9)
#define OHCI_RH_CSC           (1u << 16)
#define OHCI_RH_PESC          (1u << 17)
#define OHCI_RH_PRSC          (1u << 20)

/* OHCI DMA Descriptors */
typedef struct __attribute__((aligned(256))) {
    volatile ULONG intr_table[32];
    volatile USHORT frame_no;
    volatile USHORT pad1;
    volatile ULONG done_head;
    UCHAR reserved[116];
    UCHAR extra[4];
} OHCI_HCCA;

typedef struct __attribute__((aligned(16))) {
    volatile ULONG info;
    volatile ULONG tailp;
    volatile ULONG headp;
    volatile ULONG nexted;
} OHCI_ED;

typedef struct __attribute__((aligned(32))) {
    volatile ULONG info;
    volatile ULONG cbp;
    volatile ULONG nexttd;
    volatile ULONG be;
    ULONG pad[4];
} OHCI_TD;

#define OHCI_ED_SKIP          (1u << 14)
#define OHCI_ED_LOWSPEED      (1u << 13)
#define OHCI_TD_R             (1u << 18)
#define OHCI_TD_DP_SETUP      (0u << 19)
#define OHCI_TD_DP_OUT        (1u << 19)
#define OHCI_TD_DP_IN         (2u << 19)
#define OHCI_TD_DI_NONE       (7u << 21)
#define OHCI_TD_T_AUTO        (0u << 24)
#define OHCI_TD_T_DATA0       (2u << 24)
#define OHCI_TD_T_DATA1       (3u << 24)
#define OHCI_TD_CC_NOTACC     (0xFu << 28)

/* EHCI Capability & Operational Offsets */
#define EHCI_CAPLENGTH        0x00u
#define EHCI_HCSPARAMS        0x04u
#define EHCI_HCCPARAMS        0x08u

#define EHCI_USBCMD           0x00u
#define EHCI_USBSTS           0x04u
#define EHCI_USBINTR          0x08u
#define EHCI_FRINDEX          0x0Cu
#define EHCI_CTRLDSSEGMENT    0x10u
#define EHCI_PERIODICLISTBASE 0x14u
#define EHCI_ASYNCLISTADDR    0x18u
#define EHCI_CONFIGFLAG       0x40u
#define EHCI_PORTSC(p)        (0x44u + ((p) * 4u))

#define EHCI_CMD_RS           (1u << 0)
#define EHCI_CMD_HCRESET      (1u << 1)
#define EHCI_CMD_PSE          (1u << 4)
#define EHCI_CMD_ASE          (1u << 5)
#define EHCI_CMD_IAAD         (1u << 6)
#define EHCI_CMD_ITC_1MF      (1u << 16)
#define EHCI_CMD_ITC_8MF      (8u << 16)

#define EHCI_STS_INT          (1u << 0)
#define EHCI_STS_ERRINT       (1u << 1)
#define EHCI_STS_PCD          (1u << 2)
#define EHCI_STS_FLR          (1u << 3)
#define EHCI_STS_HSE          (1u << 4)
#define EHCI_STS_IAA          (1u << 5)
#define EHCI_STS_HALT         (1u << 12)
#define EHCI_STS_PSS          (1u << 14)
#define EHCI_STS_ASS          (1u << 15)
#define EHCI_STS_ACK_MASK     0x0000003Fu

#define EHCI_PORT_CCS         (1u << 0)
#define EHCI_PORT_CSC         (1u << 1)
#define EHCI_PORT_PE          (1u << 2)
#define EHCI_PORT_PEC         (1u << 3)
#define EHCI_PORT_OCA         (1u << 4)
#define EHCI_PORT_OCC         (1u << 5)
#define EHCI_PORT_RESET       (1u << 8)
#define EHCI_PORT_LS_MASK     (3u << 10)
#define EHCI_PORT_LS_KSTATE   (1u << 10)
#define EHCI_PORT_PP          (1u << 12)
#define EHCI_PORT_OWNER       (1u << 13)
#define EHCI_PORT_RWC         (EHCI_PORT_CSC | EHCI_PORT_PEC | EHCI_PORT_OCC)

#define EHCI_LP_TERMINATE     1u
#define EHCI_LP_TYPE_QH       (1u << 1)

typedef struct __attribute__((aligned(32))) {
    volatile ULONG next_qtd;
    volatile ULONG alt_next_qtd;
    volatile ULONG token;
    volatile ULONG buf[5];
    ULONG pad[8]; /* Pad to 64 bytes for clean indexing */
} EHCI_QTD;

typedef struct __attribute__((aligned(64))) {
    volatile ULONG horiz_link;
    volatile ULONG ep_char;
    volatile ULONG ep_caps;
    volatile ULONG cur_qtd;
    volatile ULONG next_qtd;
    volatile ULONG alt_next_qtd;
    volatile ULONG token;
    volatile ULONG buf[5];
    ULONG pad[4]; /* 64 bytes */
} EHCI_QH;

#define EHCI_QTD_ACTIVE       (1u << 7)
#define EHCI_QTD_HALTED       (1u << 6)
#define EHCI_QTD_DBERR        (1u << 5)
#define EHCI_QTD_BABBLE       (1u << 4)
#define EHCI_QTD_XACTERR      (1u << 3)
#define EHCI_QTD_ERR_MASK     0x0000007Cu
#define EHCI_QTD_PID_OUT      (0u << 8)
#define EHCI_QTD_PID_IN       (1u << 8)
#define EHCI_QTD_PID_SETUP    (2u << 8)
#define EHCI_QTD_CERR_3       (3u << 10)
#define EHCI_QTD_IOC          (1u << 15)
#define EHCI_QTD_TOGGLE       (1u << 31)

/* Per-HC DMA layout (96 KiB contiguous physical RAM, accessed via KSEG1):
 *   +0x0000..0x0FFF : Head QHs / HCCA / Sync EDs, TDs, qTDs & 8B setup buf (+0x0F00)
 *   +0x1000..0x1FFF : EHCI 1024-entry Periodic Frame List (4 KiB)
 *   +0x2000..0x2FFF : 12 Async Pipe Descriptors (12 * 128 B = 1536 B)
 *   +0x4000..0xFFFF : 12 Page-Aligned 4 KiB Async Pipe Buffers (48 KiB, up to 4096B/URB)
 *   +0x10000..0x17FFF: 32 KiB Synchronous Control/Bulk Bounce Buffer
 */
#define HC_DMA_BYTES          0x18000u
#define HC_MAX_ASYNC_PIPES    12u
#define HC_ASYNC_BUF_MAX      4096u
#define HC_SYNC_BUF_OFF       0x10000u
#define HC_SYNC_BUF_BYTES     32768u

/* Standard USB Requests & Descriptors */
#define USB_REQ_GET_STATUS        0x00u
#define USB_REQ_CLEAR_FEATURE     0x01u
#define USB_REQ_SET_FEATURE       0x03u
#define USB_REQ_SET_ADDRESS       0x05u
#define USB_REQ_GET_DESCRIPTOR    0x06u
#define USB_REQ_SET_CONFIGURATION 0x09u
#define USB_REQ_SET_INTERFACE     0x0Bu

#define USB_DT_DEVICE             0x01u
#define USB_DT_CONFIG             0x02u
#define USB_DT_STRING             0x03u
#define USB_DT_INTERFACE          0x04u
#define USB_DT_ENDPOINT           0x05u
#define USB_DT_HID                0x21u
#define USB_DT_HID_REPORT         0x22u
#define USB_DT_HUB                0x29u

typedef struct __attribute__((aligned(4))) {
    UCHAR  bmRequestType;
    UCHAR  bRequest;
    USHORT wValue;
    USHORT wIndex;
    USHORT wLength;
} USB_SETUP_PKT;

#define USB_PIPE_FREE       0u
#define USB_PIPE_ACTIVE     1u
#define USB_PIPE_RECLAIMING 2u

/* Async Pipe / URB Slot (used for HID Interrupt IN & M4.3 Async Bulk IN/OUT) */
typedef struct {
    ULONG             in_use;      /* USB_PIPE_FREE / USB_PIPE_ACTIVE / USB_PIPE_RECLAIMING */
    ULONG             is_periodic; /* 1 = Interrupt IN (auto-resubmit), 0 = One-shot Async Bulk */
    ULONG             reclaim_stamp;/* Async: async_reclaim_gen; Periodic/OHCI: USB frame index */
    ULONG             reclaim_tick;/* g_usb.reap_ticks when unlinked */
    ULONG             dev_idx;
    UCHAR             ep_addr;     /* bit 7 = IN */
    UCHAR             ep_num;
    USHORT            max_pkt;
    UCHAR            *kseg1_buf;
    ULONG             bus_buf;
    ULONG             req_len;
    PVOID             user_buf;    /* For one-shot async bulk */
    USB8089_ASYNC_CB  cb;
    PVOID             cb_ctx;
    /* Controller descriptor pointers */
    OHCI_ED          *ohci_ed;
    ULONG             ohci_ed_bus;
    OHCI_TD          *ohci_td;
    ULONG             ohci_td_bus;
    OHCI_TD          *ohci_dummy;
    ULONG             ohci_dummy_bus;
    EHCI_QH          *ehci_qh;
    ULONG             ehci_qh_bus;
    EHCI_QTD         *ehci_qtd;
    ULONG             ehci_qtd_bus;
} USB_ASYNC_PIPE;

typedef struct {
    ULONG             present;
    ULONG             type;         /* HC_TYPE_OHCI / HC_TYPE_EHCI */
    ULONG             index;
    ULONG             pci_slot;
    ULONG             vendor_dev;
    ULONG             bar0_raw;
    ULONG             irq_level;
    ULONG             irq_count;
    ULONG             num_ports;
    ULONG             operational;
    volatile UCHAR   *mmio;
    ULONG             mmio_size;
    volatile UCHAR   *op_base;      /* EHCI operational base (mmio + caplength) */
    PVOID             dma_va;
    UCHAR            *dma_kseg1;
    ULONG             dma_bus;
    KEVENT_BUF        xfer_lock;    /* SynchronizationEvent (1) serializing sync xfers on this HC */
    KEVENT_BUF        done_event;   /* NotificationEvent woken by DPC */
    ULONG             next_addr;
    ULONG             port_dev_idx[8]; /* 0 = none, else dev_idx + 1 */
    ULONG             port_handoff[8]; /* EHCI: 1 if handed off to companion */
    ULONG             async_reclaim_gen;
    ULONG             async_iaa_acked_gen;
    ULONG             iaa_target_gen;
    ULONG             iaa_armed;
    ULONG             iaa_arm_tick;
    ULONG             ohci_ple_stop_tick;
    ULONG             sync_qh_dirty;
    ULONG             dma_pinned;
    USB_ASYNC_PIPE    async_pipes[HC_MAX_ASYNC_PIPES];
} USB_HC;

#define USB_MAX_IFCS_PER_DEV 6u

typedef struct {
    UCHAR  ifc_num;
    UCHAR  ifc_class;
    UCHAR  ifc_subclass;
    UCHAR  ifc_proto;
    UCHAR  ep_in;
    UCHAR  ep_out;
    USHORT ep_in_mps;
    USHORT ep_out_mps;
    UCHAR  ep_in_attr;
    UCHAR  ep_in_interval;
    USHORT hid_desc_len;
} USB_IFC_DESC_PARSED;

typedef struct {
    ULONG               active;
    ULONG               generation;
    ULONG               hc_idx;
    ULONG               root_port;    /* 1-based root port */
    ULONG               parent_dev;   /* 0 = root hub, else hub dev_idx + 1 */
    ULONG               hub_port;     /* 1-based external hub port if parent_dev != 0 */
    UCHAR               usb_addr;
    UCHAR               speed;        /* USB_SPEED_* */
    UCHAR               ep0_mps;
    UCHAR               dev_class;
    USHORT              vid;
    USHORT              pid;
    UCHAR               config_val;
    UCHAR               num_ifcs;
    USB_IFC_DESC_PARSED ifcs[USB_MAX_IFCS_PER_DEV];
    UCHAR               toggle_in[16];
    UCHAR               toggle_out[16];
    ULONG               driver_role;  /* 0=None,1=Hub,2=Kbd,3=Mou,4=MSC,5=RTL8187B */
    ULONG               msc_slot;     /* 0xff or 0..2 */
    /* External Hub state (if driver_role == 1) */
    UCHAR               hub_nports;
    ULONG               hub_child_dev[8]; /* 0 = none, else dev_idx + 1 */
    char                product[36];
} USB_DEV;

typedef struct {
    ULONG               irq_level;
    PVOID               irq_obj;
} USB_IRQ_BINDING;

/* Forward hooks implemented in HID / MSC headers */
static void usb_hid_on_device_attach(ULONG dev_idx);
static void usb_hid_on_device_detach(ULONG dev_idx);
static void usb_msc_on_device_attach(ULONG dev_idx);
static void usb_msc_on_device_detach(ULONG dev_idx);

/* Global USB8089 Driver State */
typedef struct {
    PVOID               driver_obj;
    PVOID               ctrl_dev_obj;     /* \Device\USB8089 */
    PVOID               kbd_port_dev;     /* \Device\KeyboardPortUSB0 */
    PVOID               mou_port_dev;     /* \Device\PointerPortUSB0 */
    PVOID               disk_devs[USB8089_MAX_SLOTS]; /* 0=S:, 1=U:, 2=V: */

    /* Input Class connections */
    PVOID               kbd_class_dev;
    PSERVICE_CALLBACK_ROUTINE kbd_class_cb;
    ULONG               kbd_enabled;
    USHORT              kbd_leds;
    KEYBOARD_TYPEMATIC_PARAMETERS kbd_typematic;

    PVOID               mou_class_dev;
    PSERVICE_CALLBACK_ROUTINE mou_class_cb;
    ULONG               mou_enabled;

    /* Host Controllers, IRQs, Devices */
    ULONG               bonito_dma_base;
    ULONG               force_ohci;
    ULONG               hc_count;
    USB_HC              hcs[USB8089_MAX_HCS];
    ULONG               irq_bind_count;
    USB_IRQ_BINDING     irq_binds[4];
    KDPC_BUF            isr_dpc;
    KTIMER_BUF          reap_timer;
    KDPC_BUF            reap_dpc;
    KSPIN_LOCK          async_lock;

    USB_DEV             devs[USB8089_MAX_DEVS];
    ULONG               gen_counter;

    /* Background Hub / Hotplug thread & Dynamic Volume Notifier */
    HANDLE              poll_thread;
    PVOID               poll_thread_obj;  /* Referenced KTHREAD for deterministic Unload wait */
    volatile ULONG      stop_thread;
    volatile ULONG      dpc_active_count; /* In-flight ISR DPC / Timer DPC / Async CBs */
    volatile ULONG      active_io_count;  /* In-flight IRPs / exported URB calls */
    KEVENT_BUF          rescan_event;
    KEVENT_BUF          enum_lock;
    KEVENT_BUF          vol_event;
    volatile ULONG      vol_seq;
    volatile ULONG      media_seq_gen;

    /* Telemetry Counters */
    volatile ULONG      poll_ticks;
    volatile ULONG      reap_ticks;
    volatile ULONG      hid_kbd_events;
    volatile ULONG      hid_mou_events;
    volatile ULONG      msc_read_sectors;
    volatile ULONG      msc_write_sectors;
    volatile ULONG      msc_sync_count;
    volatile ULONG      iaa_reclaim_count;
    volatile ULONG      iaa_fallback_count;
    volatile ULONG      periodic_reclaim_count;
    volatile ULONG      dpc_barrier_count;
    volatile ULONG      set_mode_quiesce_count;
    volatile ULONG      dma_pinned_count;
    volatile ULONG      unit_attn_abort_count;
#ifdef NT4_TEST_INJECT
    volatile ULONG      inject_mode;
    volatile ULONG      inject_param;
    volatile ULONG      inject_armed;
#endif
} USB8089_GLOBAL;

static USB8089_GLOBAL g_usb;

/* Register I/O helpers */
static inline ULONG hc_read32(volatile UCHAR *base, ULONG off)
{
    return *(const volatile ULONG *)(base + off);
}

static inline void hc_write32(volatile UCHAR *base, ULONG off, ULONG val)
{
    *(volatile ULONG *)(base + off) = val;
    __asm__ volatile("sync" ::: "memory");
}

static void usb_lock_wait(KEVENT_BUF *ev)
{
    KeWaitForSingleObject(ev, 0u, 0, FALSE, 0);
}

static void usb_lock_release(KEVENT_BUF *ev)
{
    KeSetEvent(ev, IO_NO_INCREMENT, FALSE);
}

static void usb_flush_kseg0_range(ULONG phys, ULONG bytes)
{
    for (ULONG off = 0u; off < bytes; off += 32u) {
        ULONG ka = (0x80000000u | phys) + off;
        __asm__ volatile("cache 0x15,0(%0)\n\tcache 0x17,0(%0)" :: "r"(ka) : "memory");
    }
    __asm__ volatile("sync" ::: "memory");
}

/* ============================================================================
 * OHCI 1.0 Engine
 * ============================================================================ */
static BOOLEAN usb_ohci_init_hw(USB_HC *hc)
{
    volatile UCHAR *r = hc->mmio;
    ULONG rev = hc_read32(r, OHCI_REVISION);
    if (rev == 0xffffffffu || (rev & 0xffu) != 0x10u)
        return FALSE;

    hc_write32(r, OHCI_INTRDISABLE, 0x8000007fu);
    if (hc_read32(r, OHCI_CONTROL) & OHCI_CTRL_IR) {
        hc_write32(r, OHCI_CMDSTATUS, OHCI_CMD_OCR);
        for (ULONG i = 0u; i < 100u; ++i) {
            if (!(hc_read32(r, OHCI_CONTROL) & OHCI_CTRL_IR))
                break;
            KeStallExecutionProcessor(500u);
        }
    }

    ULONG fminterval = hc_read32(r, OHCI_FMINTERVAL);
    if ((fminterval & 0x3fffu) == 0u || fminterval == 0xffffffffu)
        fminterval = 0x27782edfu;
    else
        fminterval = ((fminterval ^ 0x80000000u) & 0x80000000u) | 0x27782edfu;

    hc_write32(r, OHCI_CONTROL, OHCI_CTRL_HCFS_RESET);
    KeStallExecutionProcessor(1000u);
    hc_write32(r, OHCI_CMDSTATUS, OHCI_CMD_HCR);
    for (ULONG i = 0u; i < 100u; ++i) {
        if (!(hc_read32(r, OHCI_CMDSTATUS) & OHCI_CMD_HCR))
            break;
        KeStallExecutionProcessor(100u);
    }

    usb_mem_zero(hc->dma_kseg1, HC_DMA_BYTES);
    OHCI_HCCA *hcca = (OHCI_HCCA *)(hc->dma_kseg1 + 0x0000u);
    OHCI_ED   *anchor = (OHCI_ED *)(hc->dma_kseg1 + 0x0100u);
    ULONG      anchor_bus = hc->dma_bus + 0x0100u;
    anchor->info   = OHCI_ED_SKIP;
    anchor->tailp  = 0u;
    anchor->headp  = 0u;
    anchor->nexted = 0u;
    for (ULONG i = 0u; i < 32u; ++i)
        hcca->intr_table[i] = anchor_bus;
    __asm__ volatile("sync" ::: "memory");

    hc_write32(r, OHCI_HCCA_REG, hc->dma_bus + 0x0000u);
    hc_write32(r, OHCI_CTRLHEADED, 0u);
    hc_write32(r, OHCI_CTRLCURRENTED, 0u);
    hc_write32(r, OHCI_BULKHEADED, 0u);
    hc_write32(r, OHCI_BULKCURRENTED, 0u);
    hc_write32(r, OHCI_INTRSTATUS, 0x7fu);
    hc_write32(r, OHCI_FMINTERVAL, fminterval);
    hc_write32(r, OHCI_PERIODICSTART, 0x00002a2fu);
    hc_write32(r, OHCI_LSTHRESH, 0x00000628u);
    hc_write32(r, OHCI_CONTROL, OHCI_CTRL_HCFS_OPER | OHCI_CTRL_PLE);
    /* Re-affirm FmInterval & PeriodicStart after entering UsbOperational (NEC/CS5536 quirk) */
    hc_write32(r, OHCI_FMINTERVAL, fminterval);
    hc_write32(r, OHCI_PERIODICSTART, 0x00002a2fu);

    ULONG rh_a = hc_read32(r, OHCI_RHDESCA);
    hc->num_ports = rh_a & 0x0fu;
    if (hc->num_ports == 0u || hc->num_ports > 6u)
        hc->num_ports = 2u;

    hc_write32(r, OHCI_RHSTATUS, OHCI_RHS_LPSC);
    for (ULONG p = 0u; p < hc->num_ports; ++p)
        hc_write32(r, OHCI_RHPORTSTATUS(p), OHCI_RH_PPS);
    KeStallExecutionProcessor(5000u);

    /* Keep OHCI_INTRENABLE masked until AFTER IoConnectInterrupt registers the ISR! */
    hc_write32(r, OHCI_INTRDISABLE, 0x8000007fu);
    hc_write32(r, OHCI_INTRSTATUS, 0x7fu);
    hc->async_reclaim_gen   = 0u;
    hc->async_iaa_acked_gen = 0u;
    hc->iaa_target_gen      = 0u;
    hc->iaa_armed           = 0u;
    hc->iaa_arm_tick        = 0u;
    hc->ohci_ple_stop_tick  = 0u;
    hc->sync_qh_dirty       = 0u;
    hc->operational         = 1u;
    return TRUE;
}

/* Synchronous OHCI Control or Bulk transfer (caller holds hc->xfer_lock) */
static NTSTATUS usb_ohci_sync_xfer(USB_HC *hc, USB_DEV *dev, UCHAR ep_num, UCHAR is_ctrl,
                                   UCHAR is_in, const USB_SETUP_PKT *setup,
                                   PVOID data_buf, ULONG data_len, ULONG *actual_out,
                                   ULONG timeout_ms)
{
    if (!hc->operational || data_len > HC_SYNC_BUF_BYTES)
        return STATUS_INVALID_PARAMETER;

    volatile UCHAR *r = hc->mmio;
    OHCI_ED *ed = (OHCI_ED *)(hc->dma_kseg1 + 0x0200u);
    ULONG ed_bus = hc->dma_bus + 0x0200u;
    OHCI_TD *tds = (OHCI_TD *)(hc->dma_kseg1 + 0x0240u);
    ULONG tds_bus = hc->dma_bus + 0x0240u;
    UCHAR *setup_k1 = hc->dma_kseg1 + 0x0f00u;
    ULONG setup_bus = hc->dma_bus + 0x0f00u;
    UCHAR *bounce_k1 = hc->dma_kseg1 + HC_SYNC_BUF_OFF;
    ULONG bounce_bus = hc->dma_bus + HC_SYNC_BUF_OFF;

    USHORT mps = is_ctrl ? dev->ep0_mps : 64u;
    if (!is_ctrl) {
        for (ULONG i = 0u; i < dev->num_ifcs; ++i) {
            if (is_in && (dev->ifcs[i].ep_in & 0x0fu) == ep_num && dev->ifcs[i].ep_in_mps)
                mps = dev->ifcs[i].ep_in_mps;
            if (!is_in && (dev->ifcs[i].ep_out & 0x0fu) == ep_num && dev->ifcs[i].ep_out_mps)
                mps = dev->ifcs[i].ep_out_mps;
        }
    }
    if (mps < 8u) mps = 8u;

    if (!is_in && data_len > 0u && data_buf)
        usb_mem_copy(bounce_k1, data_buf, data_len);

    ULONG td_cnt = 0u;
    if (is_ctrl) {
        usb_mem_copy(setup_k1, setup, 8u);
        tds[td_cnt].info = OHCI_TD_CC_NOTACC | OHCI_TD_T_DATA0 | OHCI_TD_DI_NONE | OHCI_TD_DP_SETUP;
        tds[td_cnt].cbp  = setup_bus;
        tds[td_cnt].be   = setup_bus + 7u;
        tds[td_cnt].nexttd = tds_bus + (td_cnt + 1u) * sizeof(OHCI_TD);
        td_cnt++;

        ULONG rem = data_len, off = 0u;
        UCHAR tog = 1u;
        while (rem > 0u && td_cnt < 20u) {
            ULONG chunk = (rem > 4096u) ? 4096u : rem;
            tds[td_cnt].info = OHCI_TD_CC_NOTACC |
                               (tog ? OHCI_TD_T_DATA1 : OHCI_TD_T_DATA0) |
                               OHCI_TD_DI_NONE |
                               (is_in ? (OHCI_TD_DP_IN | OHCI_TD_R) : OHCI_TD_DP_OUT);
            tds[td_cnt].cbp  = bounce_bus + off;
            tds[td_cnt].be   = bounce_bus + off + chunk - 1u;
            tds[td_cnt].nexttd = tds_bus + (td_cnt + 1u) * sizeof(OHCI_TD);
            td_cnt++;
            off += chunk;
            rem -= chunk;
            if (((chunk / mps) & 1u) != 0u)
                tog ^= 1u;
        }

        /* Status stage: opposite direction of Data (or IN if no Data), always DATA1 */
        ULONG stat_dp = (data_len == 0u || !is_in) ? OHCI_TD_DP_IN : OHCI_TD_DP_OUT;
        tds[td_cnt].info = OHCI_TD_CC_NOTACC | OHCI_TD_T_DATA1 | stat_dp; /* DI=0 triggers WDH IRQ */
        tds[td_cnt].cbp  = 0u;
        tds[td_cnt].be   = 0u;
        tds[td_cnt].nexttd = tds_bus + (td_cnt + 1u) * sizeof(OHCI_TD);
        td_cnt++;
    } else {
        ULONG rem = data_len, off = 0u;
        if (rem == 0u) {
            tds[td_cnt].info = OHCI_TD_CC_NOTACC | OHCI_TD_T_AUTO |
                               (is_in ? (OHCI_TD_DP_IN | OHCI_TD_R) : OHCI_TD_DP_OUT);
            tds[td_cnt].cbp  = 0u;
            tds[td_cnt].be   = 0u;
            tds[td_cnt].nexttd = tds_bus + (td_cnt + 1u) * sizeof(OHCI_TD);
            td_cnt++;
        } else {
            while (rem > 0u && td_cnt < 22u) {
                ULONG chunk = (rem > 4096u) ? 4096u : rem;
                ULONG last = (rem == chunk);
                tds[td_cnt].info = OHCI_TD_CC_NOTACC | OHCI_TD_T_AUTO |
                                   (last ? 0u : OHCI_TD_DI_NONE) |
                                   (is_in ? (OHCI_TD_DP_IN | OHCI_TD_R) : OHCI_TD_DP_OUT);
                tds[td_cnt].cbp  = bounce_bus + off;
                tds[td_cnt].be   = bounce_bus + off + chunk - 1u;
                tds[td_cnt].nexttd = tds_bus + (td_cnt + 1u) * sizeof(OHCI_TD);
                td_cnt++;
                off += chunk;
                rem -= chunk;
            }
        }
    }

    /* Dummy tail TD */
    usb_mem_zero(&tds[td_cnt], sizeof(OHCI_TD));
    ULONG tail_bus = tds_bus + td_cnt * sizeof(OHCI_TD);

    UCHAR init_tog = 0u;
    if (!is_ctrl)
        init_tog = is_in ? dev->toggle_in[ep_num & 15u] : dev->toggle_out[ep_num & 15u];

    ed->info = ((ULONG)dev->usb_addr & 0x7fu) |
               (((ULONG)ep_num & 0x0fu) << 7) |
               ((dev->speed == USB_SPEED_LOW) ? OHCI_ED_LOWSPEED : 0u) |
               (((ULONG)mps & 0x7ffu) << 16);
    ed->tailp  = tail_bus;
    ed->headp  = tds_bus | (init_tog ? 2u : 0u);
    ed->nexted = 0u;
    __asm__ volatile("sync" ::: "memory");

    KeClearEvent(&hc->done_event);
    ULONG ctrl = hc_read32(r, OHCI_CONTROL);
    if (is_ctrl) {
        hc_write32(r, OHCI_CONTROL, ctrl & ~OHCI_CTRL_CLE);
        hc_write32(r, OHCI_CTRLCURRENTED, 0u);
        hc_write32(r, OHCI_CTRLHEADED, ed_bus);
        hc_write32(r, OHCI_CONTROL, ctrl | OHCI_CTRL_CLE);
        hc_write32(r, OHCI_CMDSTATUS, OHCI_CMD_CLF);
    } else {
        hc_write32(r, OHCI_CONTROL, ctrl & ~OHCI_CTRL_BLE);
        hc_write32(r, OHCI_BULKCURRENTED, 0u);
        hc_write32(r, OHCI_BULKHEADED, ed_bus);
        hc_write32(r, OHCI_CONTROL, ctrl | OHCI_CTRL_BLE);
        hc_write32(r, OHCI_CMDSTATUS, OHCI_CMD_BLF);
    }

    /* Brief spin up to 250 us first, then 2 ms event-woken sleep slices up to timeout_ms */
    ULONG completed = 0u;
    for (ULONG sp = 0u; sp < 25u; ++sp) {
        ULONG hp = ed->headp;
        if ((hp & 1u) || (hp & ~0xfu) == tail_bus) {
            completed = 1u;
            break;
        }
        KeStallExecutionProcessor(10u);
    }
    if (!completed) {
        ULONG waited = 0u;
        while (waited < timeout_ms && !g_usb.stop_thread) {
            LARGE_INTEGER li = { 0xFFFFB1E0u /* -20,000 (2 ms) */, -1 };
            KeWaitForSingleObject(&hc->done_event, 0u, 0, FALSE, &li);
            KeClearEvent(&hc->done_event);
            ULONG hp = ed->headp;
            if ((hp & 1u) || (hp & ~0xfu) == tail_bus) {
                completed = 1u;
                break;
            }
            if (is_ctrl) hc_write32(r, OHCI_CMDSTATUS, OHCI_CMD_CLF);
            else         hc_write32(r, OHCI_CMDSTATUS, OHCI_CMD_BLF);
            waited += 2u;
        }
    }

    /* Detach ED safely */
    ed->info |= OHCI_ED_SKIP;
    __asm__ volatile("sync" ::: "memory");
    if (is_ctrl) {
        hc_write32(r, OHCI_CONTROL, hc_read32(r, OHCI_CONTROL) & ~OHCI_CTRL_CLE);
        hc_write32(r, OHCI_CTRLHEADED, 0u);
        hc_write32(r, OHCI_CTRLCURRENTED, 0u);
    } else {
        hc_write32(r, OHCI_CONTROL, hc_read32(r, OHCI_CONTROL) & ~OHCI_CTRL_BLE);
        hc_write32(r, OHCI_BULKHEADED, 0u);
        hc_write32(r, OHCI_BULKCURRENTED, 0u);
    }
    KeStallExecutionProcessor(25u);

    if (!is_ctrl) {
        UCHAR new_tog = (ed->headp & 2u) ? 1u : 0u;
        if (is_in) dev->toggle_in[ep_num & 15u] = new_tog;
        else       dev->toggle_out[ep_num & 15u] = new_tog;
    }

    if (!completed)
        return STATUS_IO_TIMEOUT;

    /* Check TD completion codes & calculate actual bytes transferred */
    ULONG xfer_bytes = data_len;
    ULONG first_data = is_ctrl ? 1u : 0u;
    ULONG end_data   = is_ctrl ? (td_cnt - 1u) : td_cnt;
    for (ULONG i = 0u; i < td_cnt; ++i) {
        ULONG cc = tds[i].info >> 28;
        if (cc != 0u && cc != 9u && cc != 0xfu) { /* 9 = DATA_UNDERRUN (normal short packet) */
            return STATUS_IO_DEVICE_ERROR;
        }
    }
    for (ULONG i = first_data; i < end_data; ++i) {
        if (tds[i].cbp != 0u && tds[i].be >= tds[i].cbp) {
            ULONG rem_td = (tds[i].be - tds[i].cbp) + 1u;
            /* Any subsequent data TDs were skipped by hardware on short packet */
            ULONG unreached = rem_td;
            for (ULONG j = i + 1u; j < end_data; ++j) {
                if (tds[j].be >= tds[j].cbp && tds[j].cbp != 0u)
                    unreached += (tds[j].be - tds[j].cbp) + 1u;
            }
            xfer_bytes = (data_len > unreached) ? (data_len - unreached) : 0u;
            break;
        }
    }

    if (is_in && xfer_bytes > 0u && data_buf)
        usb_mem_copy(data_buf, bounce_k1, xfer_bytes);
    if (actual_out)
        *actual_out = xfer_bytes;
    return STATUS_SUCCESS;
}

/* ============================================================================
 * EHCI 1.0 Engine
 * ============================================================================ */
static void usb_ehci_bios_handoff(USB_HC *hc)
{
    ULONG hcc = hc_read32(hc->mmio, EHCI_HCCPARAMS);
    ULONG eecp = (hcc >> 8) & 0xffu;
    for (ULONG hop = 0u; eecp >= 0x40u && hop < 8u; ++hop) {
        ULONG leg = 0u;
        if (HalGetBusDataByOffset(4u, 0u, hc->pci_slot, &leg, eecp, 4u) != 4u)
            break;
        if ((leg & 0xffu) == 1u) {
            if (leg & (1u << 16)) {
                ULONG claim = leg | (1u << 24);
                HalSetBusDataByOffset(4u, 0u, hc->pci_slot, &claim, eecp, 4u);
                for (ULONG w = 0u; w < 200u; ++w) {
                    HalGetBusDataByOffset(4u, 0u, hc->pci_slot, &leg, eecp, 4u);
                    if (!(leg & (1u << 16)))
                        break;
                    KeStallExecutionProcessor(500u);
                }
            }
            ULONG zero = 0u;
            HalSetBusDataByOffset(4u, 0u, hc->pci_slot, &zero, eecp + 4u, 4u);
            break;
        }
        eecp = (leg >> 8) & 0xffu;
    }
}

static BOOLEAN usb_ehci_init_hw(USB_HC *hc)
{
    ULONG cap_hciver = hc_read32(hc->mmio, EHCI_CAPLENGTH);
    if (cap_hciver == 0xffffffffu)
        return FALSE;
    UCHAR cap_len = (UCHAR)(cap_hciver & 0xffu);
    if (cap_len < 0x10u || cap_len > 0x80u)
        return FALSE;
    hc->op_base = hc->mmio + cap_len;
    volatile UCHAR *op = hc->op_base;

    usb_ehci_bios_handoff(hc);

    hc_write32(op, EHCI_USBINTR, 0u);
    hc_write32(op, EHCI_USBCMD, hc_read32(op, EHCI_USBCMD) & ~(EHCI_CMD_RS | EHCI_CMD_ASE | EHCI_CMD_PSE));
    for (ULONG i = 0u; i < 100u; ++i) {
        if (hc_read32(op, EHCI_USBSTS) & EHCI_STS_HALT)
            break;
        KeStallExecutionProcessor(100u);
    }

    hc_write32(op, EHCI_USBCMD, EHCI_CMD_HCRESET);
    for (ULONG i = 0u; i < 200u; ++i) {
        if (!(hc_read32(op, EHCI_USBCMD) & EHCI_CMD_HCRESET))
            break;
        KeStallExecutionProcessor(200u);
    }

    usb_mem_zero(hc->dma_kseg1, HC_DMA_BYTES);
    /* Async circular head QH (H=1) at +0x0000 */
    EHCI_QH *ahead = (EHCI_QH *)(hc->dma_kseg1 + 0x0000u);
    ULONG ahead_bus = hc->dma_bus + 0x0000u;
    ahead->horiz_link   = ahead_bus | EHCI_LP_TYPE_QH;
    ahead->ep_char      = (1u << 15); /* H = Head of Reclamation List */
    ahead->ep_caps      = 0u;
    ahead->next_qtd     = EHCI_LP_TERMINATE;
    ahead->alt_next_qtd = EHCI_LP_TERMINATE;
    ahead->token        = EHCI_QTD_HALTED;

    /* Periodic anchor QH at +0x0100, Frame List (1024 entries) at +0x1000 */
    EHCI_QH *phead = (EHCI_QH *)(hc->dma_kseg1 + 0x0100u);
    ULONG phead_bus = hc->dma_bus + 0x0100u;
    phead->horiz_link   = EHCI_LP_TERMINATE;
    phead->ep_char      = 0u;
    phead->next_qtd     = EHCI_LP_TERMINATE;
    phead->alt_next_qtd = EHCI_LP_TERMINATE;
    phead->token        = EHCI_QTD_HALTED;

    volatile ULONG *flist = (volatile ULONG *)(hc->dma_kseg1 + 0x1000u);
    for (ULONG i = 0u; i < 1024u; ++i)
        flist[i] = phead_bus | EHCI_LP_TYPE_QH;

    /* Pre-initialize async QHs with valid horiz_link so lockless unlink/reuse never hits 0 */
    for (ULONG s = 0u; s < HC_MAX_ASYNC_PIPES; ++s) {
        EHCI_QH *sqh = (EHCI_QH *)(hc->dma_kseg1 + 0x2000u + s * 128u);
        sqh->horiz_link   = ahead_bus | EHCI_LP_TYPE_QH;
        sqh->next_qtd     = EHCI_LP_TERMINATE;
        sqh->alt_next_qtd = EHCI_LP_TERMINATE;
        sqh->token        = EHCI_QTD_HALTED;
    }
    __asm__ volatile("sync" ::: "memory");

    ULONG hcs = hc_read32(hc->mmio, EHCI_HCSPARAMS);
    hc->num_ports = hcs & 0x0fu;
    if (hc->num_ports == 0u || hc->num_ports > 6u)
        hc->num_ports = 4u;

    hc_write32(op, EHCI_CTRLDSSEGMENT, 0u);
    hc_write32(op, EHCI_PERIODICLISTBASE, hc->dma_bus + 0x1000u);
    hc_write32(op, EHCI_ASYNCLISTADDR, ahead_bus);
    hc_write32(op, EHCI_USBSTS, EHCI_STS_ACK_MASK);

    if (g_usb.force_ohci) {
        /* Compatibility mode: keep CONFIGFLAG=0 so all ports route to Companion OHCI */
        hc_write32(op, EHCI_CONFIGFLAG, 0u);
        hc->operational = 0u;
        return TRUE;
    }

    hc_write32(op, EHCI_USBCMD, EHCI_CMD_ITC_1MF | EHCI_CMD_ASE | EHCI_CMD_PSE | EHCI_CMD_RS);
    hc_write32(op, EHCI_CONFIGFLAG, 1u);
    for (ULONG p = 0u; p < hc->num_ports; ++p) {
        ULONG psc = hc_read32(op, EHCI_PORTSC(p)) & ~EHCI_PORT_RWC;
        hc_write32(op, EHCI_PORTSC(p), psc | EHCI_PORT_PP);
    }
    KeStallExecutionProcessor(10000u);
    /* Keep EHCI_USBINTR=0 until AFTER IoConnectInterrupt registers the ISR! */
    hc_write32(op, EHCI_USBINTR, 0u);
    hc_write32(op, EHCI_USBSTS, EHCI_STS_ACK_MASK);
    hc->async_reclaim_gen   = 0u;
    hc->async_iaa_acked_gen = 0u;
    hc->iaa_target_gen      = 0u;
    hc->iaa_armed           = 0u;
    hc->iaa_arm_tick        = 0u;
    hc->ohci_ple_stop_tick  = 0u;
    hc->sync_qh_dirty       = 0u;
    hc->operational         = 1u;
    return TRUE;
}

/* PASSIVE_LEVEL controller quiesce helper: masks IRQs, halts all DMA schedules, optionally
 * clears PCI Bus Master, and returns TRUE ONLY when hardware halt is positively verified. */
static BOOLEAN usb_hc_quiesce_hw(USB_HC *hc, BOOLEAN cut_busmaster)
{
    if (!hc || !hc->present || !hc->mmio)
        return TRUE;

    BOOLEAN halted = FALSE;
    if (hc->type == HC_TYPE_OHCI) {
        volatile UCHAR *r = hc->mmio;
        hc_write32(r, OHCI_INTRDISABLE, 0x8000007fu);
        ULONG ctrl = hc_read32(r, OHCI_CONTROL);
        hc_write32(r, OHCI_CONTROL, ctrl & ~(OHCI_CTRL_PLE | OHCI_CTRL_CLE | OHCI_CTRL_BLE));
        /* Wait > 1 full 1ms USB frame so any in-flight periodic/control/bulk packet finishes */
        usb_delay_ms(2u);
        hc_write32(r, OHCI_CONTROL, OHCI_CTRL_HCFS_RESET);
        hc_write32(r, OHCI_CMDSTATUS, OHCI_CMD_HCR);
        /* OHCI 1.0a 7.1.2/6.2: after HostControllerReset completes the HC enters UsbSuspend;
         * schedule lists are ONLY processed in UsbOperational, so any non-Operational HCFS with
         * HCR cleared and all list-enable bits clear proves DMA has stopped. */
        for (ULONG k = 0u; k < 200u; ++k) {
            ULONG cs = hc_read32(r, OHCI_CMDSTATUS);
            ULONG ct = hc_read32(r, OHCI_CONTROL);
            if (cs != 0xffffffffu && ct != 0xffffffffu && !(cs & OHCI_CMD_HCR) &&
                (ct & (OHCI_CTRL_PLE | OHCI_CTRL_CLE | OHCI_CTRL_BLE)) == 0u &&
                (ct & OHCI_CTRL_HCFS_MASK) != OHCI_CTRL_HCFS_OPER) {
                halted = TRUE;
                break;
            }
            KeStallExecutionProcessor(100u);
        }
    } else if (hc->op_base) {
        volatile UCHAR *op = hc->op_base;
        hc_write32(op, EHCI_USBINTR, 0u);
        ULONG cmd = hc_read32(op, EHCI_USBCMD);
        hc_write32(op, EHCI_USBCMD,
                   cmd & ~(EHCI_CMD_RS | EHCI_CMD_ASE | EHCI_CMD_PSE | EHCI_CMD_IAAD));
        /* EHCI 1.0 2.3.2: HCHalted=1 (with Run/Stop=0) is the controller's own proof that it
         * finished all pending transactions and stopped schedule DMA (same handshake as Linux
         * ehci_halt). Spec bound is 16 microframes; allow 50 ms before declaring failure. */
        for (ULONG k = 0u; k < 200u; ++k) {
            ULONG sts = hc_read32(op, EHCI_USBSTS);
            if (sts != 0xffffffffu && (sts & EHCI_STS_HALT) &&
                !(hc_read32(op, EHCI_USBCMD) & EHCI_CMD_RS)) {
                halted = TRUE;
                break;
            }
            KeStallExecutionProcessor(100u);
        }
        if (!halted) {
            for (ULONG w = 0u; w < 15u; ++w) {
                usb_delay_ms(2u);
                ULONG sts = hc_read32(op, EHCI_USBSTS);
                if (sts != 0xffffffffu && (sts & EHCI_STS_HALT) &&
                    !(hc_read32(op, EHCI_USBCMD) & EHCI_CMD_RS)) {
                    halted = TRUE;
                    break;
                }
            }
        }
    }

#ifdef NT4_TEST_INJECT
    if (g_usb.inject_armed > 0u && g_usb.inject_mode == 7u && hc->index == (g_usb.inject_param & 0x7u)) {
        g_usb.inject_armed--;
        halted = FALSE;
    }
    if (!halted) {
        /* Test-only quiesce failure log at 0xa02ff320: [0]=count, [1]=hc index, [2]=status, [3]=cmd/ctrl */
        volatile ULONG *ql = (volatile ULONG *)(uintptr_t)0xa02ff320u;
        ql[0] = ql[0] + 1u;
        ql[1] = hc->index;
        if (hc->type == HC_TYPE_OHCI) {
            ql[2] = hc_read32(hc->mmio, OHCI_CMDSTATUS);
            ql[3] = hc_read32(hc->mmio, OHCI_CONTROL);
        } else if (hc->op_base) {
            ql[2] = hc_read32(hc->op_base, EHCI_USBSTS);
            ql[3] = hc_read32(hc->op_base, EHCI_USBCMD);
        }
    }
#endif

    if (cut_busmaster && (hc->pci_slot & 0x1fu) != 14u) {
        USHORT pci_cmd = 0u;
        if (HalGetBusDataByOffset(4u, 0u, hc->pci_slot, &pci_cmd, 0x04u, 2u) == 2u &&
            pci_cmd != 0xffffu) {
            pci_cmd &= (USHORT)~0x0004u; /* Clear PCI Bus Master */
            HalSetBusDataByOffset(4u, 0u, hc->pci_slot, &pci_cmd, 0x04u, 2u);
        }
    }
    return halted;
}

static void Usb8089DrainBarrierDpc(PVOID dpc, PVOID ctx, PVOID arg1, PVOID arg2)
{
    (void)dpc; (void)ctx; (void)arg2;
    if (arg1)
        KeSetEvent(arg1, IO_NO_INCREMENT, FALSE);
}

/* Deterministic FIFO queued-DPC barrier (NT 4.0 replacement for KeFlushQueuedDpcs) */
static void usb_flush_queued_dpcs(void)
{
    for (CHAR cpu = 0; cpu < 1; ++cpu) {
        KEVENT_BUF done_ev;
        KDPC_BUF   drain_dpc;
        usb_mem_zero(&done_ev, sizeof(done_ev));
        usb_mem_zero(&drain_dpc, sizeof(drain_dpc));
        KeInitializeEvent(&done_ev, 0u /* NotificationEvent */, FALSE);
        KeInitializeDpc(&drain_dpc, (PVOID)Usb8089DrainBarrierDpc, 0);
        KeSetTargetProcessorDpc(&drain_dpc, cpu);
        if (KeInsertQueueDpc(&drain_dpc, &done_ev, 0)) {
            KeWaitForSingleObject(&done_ev, 0u, 0, FALSE, 0);
            g_usb.dpc_barrier_count++;
        }
    }
}

static void usb_hc_enable_irqs(USB_HC *hc)
{
    if (!hc->present || !hc->operational)
        return;
    if (hc->type == HC_TYPE_OHCI) {
        hc_write32(hc->mmio, OHCI_INTRSTATUS, 0x7fu);
        hc_write32(hc->mmio, OHCI_INTRENABLE, OHCI_INTR_MIE | OHCI_INTR_WDH | OHCI_INTR_RHSC);
    } else if (hc->op_base) {
        hc_write32(hc->op_base, EHCI_USBSTS, EHCI_STS_ACK_MASK);
        /* Do NOT enable EHCI_STS_IAA in USBINTR: IAAD doorbell is polled synchronously in
         * usb_ehci_sync_xfer; enabling IAA IRQ caused Usb8089Isr to clear STS_IAA first and
         * force a 2 ms busy-spin timeout on every synchronous EHCI transfer! */
        hc_write32(hc->op_base, EHCI_USBINTR, EHCI_STS_INT | EHCI_STS_ERRINT | EHCI_STS_PCD);
    }
}

static void usb_ehci_fill_qtd(EHCI_QTD *q, ULONG next_bus, ULONG alt_bus,
                              ULONG token, ULONG buf_bus, ULONG len)
{
    usb_mem_zero(q, sizeof(*q));
    q->next_qtd     = next_bus;
    q->alt_next_qtd = alt_bus;
    q->token        = token | ((len & 0x7fffu) << 16);
    if (len > 0u) {
        q->buf[0] = buf_bus;
        ULONG page = (buf_bus & ~0xfffu) + 0x1000u;
        for (ULONG i = 1u; i < 5u; ++i, page += 0x1000u)
            q->buf[i] = page;
    }
}

/* Arm EHCI Async Advance Doorbell for generations up to hc->async_reclaim_gen (caller holds async_lock) */
static void usb_ehci_arm_iaa_locked(USB_HC *hc)
{
    volatile UCHAR *op = hc->op_base;
    if (!op || hc->iaa_armed)
        return;
    hc_write32(op, EHCI_USBSTS, EHCI_STS_IAA);
    hc_write32(op, EHCI_USBCMD, hc_read32(op, EHCI_USBCMD) | EHCI_CMD_IAAD);
    hc->iaa_armed      = 1u;
    hc->iaa_target_gen = hc->async_reclaim_gen;
    hc->iaa_arm_tick   = g_usb.reap_ticks;
}

/* Reclaim PIPE_RECLAIMING descriptors once hardware release is proven (caller holds g_usb.async_lock) */
static void usb_reclaim_pending_pipes_locked(USB_HC *hc)
{
    if (!hc->present || !hc->operational)
        return;

    if (hc->type == HC_TYPE_OHCI) {
        USHORT cur_fn = ((OHCI_HCCA *)hc->dma_kseg1)->frame_no;
        ULONG ctrl = hc_read32(hc->mmio, OHCI_CONTROL);
        ULONG freeze_fn = 0u;
        ULONG stuck_ple = 0u;
#ifdef NT4_TEST_INJECT
        if (g_usb.inject_armed > 0u && g_usb.inject_mode == 5u)
            freeze_fn = 1u;
        if (g_usb.inject_armed > 0u && g_usb.inject_mode == 6u) {
            freeze_fn = 1u;
            stuck_ple = 1u;
        }
#endif
        ULONG any_reclaimed = 0u;
        ULONG any_waiting = 0u;
        for (ULONG s = 0u; s < HC_MAX_ASYNC_PIPES; ++s) {
            USB_ASYNC_PIPE *p = &hc->async_pipes[s];
            if (p->in_use != USB_PIPE_RECLAIMING)
                continue;
            ULONG ple_is_off = (!stuck_ple && !(ctrl & OHCI_CTRL_PLE)) ? 1u : 0u;
            ULONG fn_advanced = (!freeze_fn && (USHORT)(cur_fn - (USHORT)p->reclaim_stamp) >= 2u) ? 1u : 0u;
            if (fn_advanced ||
                (ple_is_off && (hc->ohci_ple_stop_tick == 0u ||
                                (ULONG)(g_usb.reap_ticks - hc->ohci_ple_stop_tick) >= 1u))) {
                p->in_use = USB_PIPE_FREE;
                g_usb.periodic_reclaim_count++;
                any_reclaimed = 1u;
            } else {
                any_waiting = 1u;
                if (hc->ohci_ple_stop_tick == 0u &&
                    (ULONG)(g_usb.reap_ticks - p->reclaim_tick) >= 3u) {
                    /* Frame counter stalled >= 30 ms: stop OHCI_CTRL_PLE and wait >= 1 full reaper tick */
                    hc_write32(hc->mmio, OHCI_CONTROL, ctrl & ~OHCI_CTRL_PLE);
                    hc->ohci_ple_stop_tick = g_usb.reap_ticks ? g_usb.reap_ticks : 1u;
                }
            }
        }
        if (any_reclaimed && !any_waiting && hc->ohci_ple_stop_tick != 0u) {
#ifdef NT4_TEST_INJECT
            if (g_usb.inject_armed > 0u && g_usb.inject_mode == 5u)
                g_usb.inject_armed--;
#endif
            hc->ohci_ple_stop_tick = 0u;
            ULONG any_act = 0u;
            for (ULONG s = 0u; s < HC_MAX_ASYNC_PIPES; ++s) {
                if (hc->async_pipes[s].in_use == USB_PIPE_ACTIVE) {
                    any_act = 1u;
                    break;
                }
            }
            if (any_act)
                hc_write32(hc->mmio, OHCI_CONTROL, hc_read32(hc->mmio, OHCI_CONTROL) | OHCI_CTRL_PLE);
        }
        return;
    }

    /* EHCI Async schedule: advance async_iaa_acked_gen ONLY up to iaa_target_gen on IAA */
    volatile UCHAR *op = hc->op_base;
    if (hc->iaa_armed) {
        ULONG sts = hc_read32(op, EHCI_USBSTS);
        ULONG cmd = hc_read32(op, EHCI_USBCMD);
        ULONG suppress_iaa = 0u;
#ifdef NT4_TEST_INJECT
        if (g_usb.inject_armed > 0u &&
            (g_usb.inject_mode == 2u || g_usb.inject_mode == 3u || g_usb.inject_mode == 4u))
            suppress_iaa = 1u;
#endif
        if (!suppress_iaa && !(sts & EHCI_STS_ASS) && !(cmd & EHCI_CMD_ASE)) {
            if (sts & EHCI_STS_IAA)
                hc_write32(op, EHCI_USBSTS, EHCI_STS_IAA);
            hc->iaa_armed = 0u;
            hc->async_iaa_acked_gen = hc->async_reclaim_gen;
            g_usb.iaa_reclaim_count++;
        } else if (!suppress_iaa && ((sts & EHCI_STS_IAA) || !(cmd & EHCI_CMD_IAAD))) {
            if (sts & EHCI_STS_IAA)
                hc_write32(op, EHCI_USBSTS, EHCI_STS_IAA);
            hc->iaa_armed = 0u;
            hc->async_iaa_acked_gen = hc->iaa_target_gen;
            g_usb.iaa_reclaim_count++;
            if ((LONG)(hc->async_reclaim_gen - hc->async_iaa_acked_gen) > 0)
                usb_ehci_arm_iaa_locked(hc);
        } else if (
#ifdef NT4_TEST_INJECT
            !(g_usb.inject_armed > 0u && g_usb.inject_mode == 4u) &&
#endif
            (ULONG)(g_usb.reap_ticks - hc->iaa_arm_tick) >= 3u) {
            /* Doorbell timed out (>= 30 ms): stop Async Schedule and verify STS_ASS == 0 */
            hc_write32(op, EHCI_USBCMD, cmd & ~(EHCI_CMD_ASE | EHCI_CMD_IAAD));
            ULONG stopped = 0u;
            for (ULONG k = 0u; k < 200u; ++k) {
                if (!(hc_read32(op, EHCI_USBSTS) & EHCI_STS_ASS)) {
                    stopped = 1u;
                    break;
                }
                KeStallExecutionProcessor(5u);
            }
#ifdef NT4_TEST_INJECT
            if (g_usb.inject_armed > 0u && g_usb.inject_mode == 3u)
                stopped = 0u;
#endif
            if (stopped) {
#ifdef NT4_TEST_INJECT
                if (g_usb.inject_armed > 0u && g_usb.inject_mode == 2u)
                    g_usb.inject_armed--;
#endif
                hc_write32(op, EHCI_USBSTS, EHCI_STS_IAA);
                hc_write32(op, EHCI_ASYNCLISTADDR, hc->dma_bus + 0x0000u);
                hc->iaa_armed = 0u;
                hc->sync_qh_dirty = 0u;
                hc->async_iaa_acked_gen = hc->async_reclaim_gen;
                g_usb.iaa_fallback_count++;
                ULONG any_async = 0u;
                for (ULONG s = 0u; s < HC_MAX_ASYNC_PIPES; ++s) {
                    if (hc->async_pipes[s].in_use == USB_PIPE_ACTIVE && !hc->async_pipes[s].is_periodic) {
                        any_async = 1u;
                        break;
                    }
                }
                if (any_async)
                    hc_write32(op, EHCI_USBCMD, hc_read32(op, EHCI_USBCMD) | EHCI_CMD_ASE);
            }
        }
    }

    /* EHCI Async & Periodic PIPE_RECLAIMING -> PIPE_FREE */
    ULONG sts_now = hc_read32(op, EHCI_USBSTS);
    ULONG fr_now  = (hc_read32(op, EHCI_FRINDEX) >> 3) & 0x3ffu;
    for (ULONG s = 0u; s < HC_MAX_ASYNC_PIPES; ++s) {
        USB_ASYNC_PIPE *p = &hc->async_pipes[s];
        if (p->in_use != USB_PIPE_RECLAIMING)
            continue;
        if (!p->is_periodic) {
            if ((LONG)(hc->async_iaa_acked_gen - p->reclaim_stamp) >= 0)
                p->in_use = USB_PIPE_FREE;
        } else {
            /* Periodic schedule NEVER uses Async Doorbell: require PSS==0 or >= 2 full 1ms frames */
            if (!(sts_now & EHCI_STS_PSS) || ((fr_now - p->reclaim_stamp) & 0x3ffu) >= 2u) {
                p->in_use = USB_PIPE_FREE;
                g_usb.periodic_reclaim_count++;
            } else if ((ULONG)(g_usb.reap_ticks - p->reclaim_tick) >= 3u) {
                ULONG cmd_p = hc_read32(op, EHCI_USBCMD);
                hc_write32(op, EHCI_USBCMD, cmd_p & ~EHCI_CMD_PSE);
                ULONG p_stopped = 0u;
                for (ULONG k = 0u; k < 200u; ++k) {
                    if (!(hc_read32(op, EHCI_USBSTS) & EHCI_STS_PSS)) {
                        p_stopped = 1u;
                        break;
                    }
                    KeStallExecutionProcessor(5u);
                }
                if (p_stopped) {
                    p->in_use = USB_PIPE_FREE;
                    g_usb.periodic_reclaim_count++;
                    ULONG any_per = 0u;
                    for (ULONG j = 0u; j < HC_MAX_ASYNC_PIPES; ++j) {
                        if (hc->async_pipes[j].in_use == USB_PIPE_ACTIVE && hc->async_pipes[j].is_periodic) {
                            any_per = 1u;
                            break;
                        }
                    }
                    if (any_per)
                        hc_write32(op, EHCI_USBCMD, hc_read32(op, EHCI_USBCMD) | EHCI_CMD_PSE);
                }
            }
        }
    }
}

/* PASSIVE_LEVEL helper (caller holds hc->xfer_lock): waits for EHCI Async Advance Doorbell
 * covering `target_gen` (which may require 2 sequential IAAs if an older Doorbell was already
 * in flight!) or executes controlled ASE=0 -> !STS_ASS stop/recovery. */
static BOOLEAN usb_ehci_wait_iaa_or_recover(USB_HC *hc)
{
    volatile UCHAR *op = hc->op_base;
    UCHAR old_irql = 0u;
    ULONG target_gen = 0u;
    ULONG already_stopped = 0u;

    KeAcquireSpinLock(&g_usb.async_lock, &old_irql);
    target_gen = ++hc->async_reclaim_gen;
    {
        ULONG sts0 = hc_read32(op, EHCI_USBSTS);
        ULONG cmd0 = hc_read32(op, EHCI_USBCMD);
        if (!(sts0 & EHCI_STS_ASS) && !(cmd0 & EHCI_CMD_ASE)) {
            hc->iaa_armed = 0u;
            hc->sync_qh_dirty = 0u;
            hc->async_iaa_acked_gen = hc->async_reclaim_gen;
            usb_reclaim_pending_pipes_locked(hc);
            already_stopped = 1u;
        } else if (!hc->iaa_armed) {
            usb_ehci_arm_iaa_locked(hc);
        }
    }
    KeReleaseSpinLock(&g_usb.async_lock, old_irql);

    if (already_stopped)
        return TRUE;

    ULONG delay_iaa = 0u;
    ULONG block_iaa = 0u;
#ifdef NT4_TEST_INJECT
    if (g_usb.inject_armed > 0u && g_usb.inject_mode == 1u)
        delay_iaa = 1u;
    if (g_usb.inject_armed > 0u && (g_usb.inject_mode == 2u || g_usb.inject_mode == 3u))
        block_iaa = 1u;
#endif

    /* Fast poll up to 2 ms (400 * 5 us = 16 microframes) */
    ULONG acked = 0u;
    if (!delay_iaa && !block_iaa) {
        for (ULONG i = 0u; i < 400u; ++i) {
            KeAcquireSpinLock(&g_usb.async_lock, &old_irql);
            usb_reclaim_pending_pipes_locked(hc);
            if ((LONG)(hc->async_iaa_acked_gen - target_gen) >= 0) {
                acked = 1u;
            } else if (!hc->iaa_armed) {
                usb_ehci_arm_iaa_locked(hc);
            }
            KeReleaseSpinLock(&g_usb.async_lock, old_irql);
            if (acked) {
                hc->sync_qh_dirty = 0u;
                return TRUE;
            }
            KeStallExecutionProcessor(5u);
        }
    }

    /* Slow-controller / two-phase IAA wait up to 24 ms */
    for (ULONG w = 0u; w < 12u && !g_usb.stop_thread; ++w) {
        usb_delay_ms(2u);
        if (delay_iaa && w < 2u)
            continue;
        if (delay_iaa && w == 2u) {
#ifdef NT4_TEST_INJECT
            if (g_usb.inject_armed > 0u) g_usb.inject_armed--;
#endif
            delay_iaa = 0u;
        }
        if (block_iaa)
            break;
        KeAcquireSpinLock(&g_usb.async_lock, &old_irql);
        usb_reclaim_pending_pipes_locked(hc);
        if ((LONG)(hc->async_iaa_acked_gen - target_gen) >= 0) {
            acked = 1u;
        } else if (!hc->iaa_armed) {
            usb_ehci_arm_iaa_locked(hc);
        }
        KeReleaseSpinLock(&g_usb.async_lock, old_irql);
        if (acked) {
            hc->sync_qh_dirty = 0u;
            return TRUE;
        }
    }

    /* Controlled fallback: stop Asynchronous Schedule (ASE=0) and wait for STS_ASS==0 */
    KeAcquireSpinLock(&g_usb.async_lock, &old_irql);
    hc_write32(op, EHCI_USBCMD, hc_read32(op, EHCI_USBCMD) & ~(EHCI_CMD_ASE | EHCI_CMD_IAAD));
    KeReleaseSpinLock(&g_usb.async_lock, old_irql);

    ULONG ass_cleared = 0u;
    for (ULONG k = 0u; k < 200u; ++k) {
        if (!(hc_read32(op, EHCI_USBSTS) & EHCI_STS_ASS)) {
            ass_cleared = 1u;
            break;
        }
        KeStallExecutionProcessor(10u);
    }
    if (!ass_cleared && !g_usb.stop_thread) {
        for (ULONG w = 0u; w < 10u; ++w) {
            usb_delay_ms(2u);
            if (!(hc_read32(op, EHCI_USBSTS) & EHCI_STS_ASS)) {
                ass_cleared = 1u;
                break;
            }
        }
    }

#ifdef NT4_TEST_INJECT
    if (g_usb.inject_armed > 0u && g_usb.inject_mode == 3u) {
        g_usb.inject_armed--;
        KeAcquireSpinLock(&g_usb.async_lock, &old_irql);
        hc_write32(op, EHCI_ASYNCLISTADDR, hc->dma_bus + 0x0000u);
        hc_write32(op, EHCI_USBCMD, hc_read32(op, EHCI_USBCMD) | EHCI_CMD_ASE);
        hc->sync_qh_dirty = 1u;
        KeReleaseSpinLock(&g_usb.async_lock, old_irql);
        return FALSE;
    }
#endif

    if (!ass_cleared) {
        hc->sync_qh_dirty = 1u;
        return FALSE;
    }

#ifdef NT4_TEST_INJECT
    if (g_usb.inject_armed > 0u && g_usb.inject_mode == 2u)
        g_usb.inject_armed--;
#endif

    KeAcquireSpinLock(&g_usb.async_lock, &old_irql);
    hc_write32(op, EHCI_USBSTS, EHCI_STS_IAA);
    hc_write32(op, EHCI_ASYNCLISTADDR, hc->dma_bus + 0x0000u);
    hc->iaa_armed = 0u;
    hc->sync_qh_dirty = 0u;
    hc->async_iaa_acked_gen = hc->async_reclaim_gen;
    g_usb.iaa_fallback_count++;
    usb_reclaim_pending_pipes_locked(hc);
    hc_write32(op, EHCI_USBCMD, hc_read32(op, EHCI_USBCMD) | EHCI_CMD_ASE);
    KeReleaseSpinLock(&g_usb.async_lock, old_irql);
    return TRUE;
}

/* Synchronous EHCI Control or Bulk transfer (caller holds hc->xfer_lock) */
static NTSTATUS usb_ehci_sync_xfer(USB_HC *hc, USB_DEV *dev, UCHAR ep_num, UCHAR is_ctrl,
                                   UCHAR is_in, const USB_SETUP_PKT *setup,
                                   PVOID data_buf, ULONG data_len, ULONG *actual_out,
                                   ULONG timeout_ms)
{
    if (g_usb.stop_thread)
        return STATUS_DELETE_PENDING;
    if (!hc->operational || data_len > HC_SYNC_BUF_BYTES)
        return STATUS_INVALID_PARAMETER;

    /* Never overwrite sync QH/qTDs if previous unlink was not hardware-confirmed! */
    if (hc->sync_qh_dirty) {
        if (!usb_ehci_wait_iaa_or_recover(hc))
            return STATUS_IO_DEVICE_ERROR;
    }

    volatile UCHAR *op = hc->op_base;
    EHCI_QH  *ahead = (EHCI_QH *)(hc->dma_kseg1 + 0x0000u);
    EHCI_QH  *qh    = (EHCI_QH *)(hc->dma_kseg1 + 0x0200u);
    ULONG     qh_bus = hc->dma_bus + 0x0200u;
    EHCI_QTD *qtds  = (EHCI_QTD *)(hc->dma_kseg1 + 0x0280u);
    ULONG     qtds_bus = hc->dma_bus + 0x0280u;
    UCHAR    *setup_k1 = hc->dma_kseg1 + 0x0f00u;
    ULONG     setup_bus = hc->dma_bus + 0x0f00u;
    UCHAR    *bounce_k1 = hc->dma_kseg1 + HC_SYNC_BUF_OFF;
    ULONG     bounce_bus = hc->dma_bus + HC_SYNC_BUF_OFF;

    USHORT mps = is_ctrl ? dev->ep0_mps : 512u;
    if (!is_ctrl) {
        for (ULONG i = 0u; i < dev->num_ifcs; ++i) {
            if (is_in && (dev->ifcs[i].ep_in & 0x0fu) == ep_num && dev->ifcs[i].ep_in_mps)
                mps = dev->ifcs[i].ep_in_mps;
            if (!is_in && (dev->ifcs[i].ep_out & 0x0fu) == ep_num && dev->ifcs[i].ep_out_mps)
                mps = dev->ifcs[i].ep_out_mps;
        }
    }
    if (mps < 8u) mps = 8u;

    if (!is_in && data_len > 0u && data_buf)
        usb_mem_copy(bounce_k1, data_buf, data_len);

    ULONG q_cnt = 0u;
    /* Dummy inactive qTD placed at end so short IN transfers jump cleanly past remaining data qTDs */
    ULONG dummy_idx = 6u;
    EHCI_QTD *dummy_q = &qtds[dummy_idx];
    ULONG dummy_bus = qtds_bus + dummy_idx * sizeof(EHCI_QTD);
    usb_mem_zero(dummy_q, sizeof(*dummy_q));
    dummy_q->next_qtd = EHCI_LP_TERMINATE;
    dummy_q->alt_next_qtd = EHCI_LP_TERMINATE;
    dummy_q->token = 0u; /* Inactive */

    if (is_ctrl) {
        usb_mem_copy(setup_k1, setup, 8u);
        ULONG status_idx = (data_len > 0u) ? 2u : 1u;
        if (data_len > 16384u) status_idx = 3u;
        ULONG status_bus = qtds_bus + status_idx * sizeof(EHCI_QTD);

        usb_ehci_fill_qtd(&qtds[0], qtds_bus + sizeof(EHCI_QTD), EHCI_LP_TERMINATE,
                          EHCI_QTD_ACTIVE | EHCI_QTD_CERR_3 | EHCI_QTD_PID_SETUP,
                          setup_bus, 8u);
        q_cnt = 1u;

        if (data_len > 0u) {
            ULONG chunk1 = (data_len > 16384u) ? 16384u : data_len;
            ULONG next1  = (data_len > 16384u) ? (qtds_bus + 2u * sizeof(EHCI_QTD)) : status_bus;
            usb_ehci_fill_qtd(&qtds[1], next1, status_bus,
                              EHCI_QTD_ACTIVE | EHCI_QTD_CERR_3 | EHCI_QTD_TOGGLE |
                              (is_in ? EHCI_QTD_PID_IN : EHCI_QTD_PID_OUT),
                              bounce_bus, chunk1);
            q_cnt++;
            if (data_len > 16384u) {
                /* 16384 is an exact even multiple of 8/64/512, so toggle stays DATA1! */
                usb_ehci_fill_qtd(&qtds[2], status_bus, status_bus,
                                  EHCI_QTD_ACTIVE | EHCI_QTD_CERR_3 | EHCI_QTD_TOGGLE |
                                  (is_in ? EHCI_QTD_PID_IN : EHCI_QTD_PID_OUT),
                                  bounce_bus + 16384u, data_len - 16384u);
                q_cnt++;
            }
        }

        ULONG stat_pid = (data_len == 0u || !is_in) ? EHCI_QTD_PID_IN : EHCI_QTD_PID_OUT;
        usb_ehci_fill_qtd(&qtds[status_idx], dummy_bus, EHCI_LP_TERMINATE,
                          EHCI_QTD_ACTIVE | EHCI_QTD_CERR_3 | EHCI_QTD_TOGGLE | EHCI_QTD_IOC | stat_pid,
                          0u, 0u);
        q_cnt = status_idx + 1u;
    } else {
        /* Bulk transfer: up to 32 KiB split into <= 16 KiB qTDs; QH maintains hardware toggle (DTC=0) */
        if (data_len == 0u) {
            usb_ehci_fill_qtd(&qtds[0], dummy_bus, dummy_bus,
                              EHCI_QTD_ACTIVE | EHCI_QTD_CERR_3 | EHCI_QTD_IOC |
                              (is_in ? EHCI_QTD_PID_IN : EHCI_QTD_PID_OUT),
                              0u, 0u);
            q_cnt = 1u;
        } else {
            ULONG rem = data_len, off = 0u;
            while (rem > 0u && q_cnt < 4u) {
                ULONG chunk = (rem > 16384u) ? 16384u : rem;
                ULONG last = (rem == chunk);
                ULONG next_b = last ? dummy_bus : (qtds_bus + (q_cnt + 1u) * sizeof(EHCI_QTD));
                usb_ehci_fill_qtd(&qtds[q_cnt], next_b, dummy_bus,
                                  EHCI_QTD_ACTIVE | EHCI_QTD_CERR_3 |
                                  (last ? EHCI_QTD_IOC : 0u) |
                                  (is_in ? EHCI_QTD_PID_IN : EHCI_QTD_PID_OUT),
                                  bounce_bus + off, chunk);
                q_cnt++;
                off += chunk;
                rem -= chunk;
            }
        }
    }

    ULONG eps = (dev->speed == USB_SPEED_HIGH) ? 2u :
                ((dev->speed == USB_SPEED_LOW) ? 1u : 0u);
    ULONG ep_char = ((ULONG)dev->usb_addr & 0x7fu) |
                    (((ULONG)ep_num & 0x0fu) << 8) |
                    (eps << 12) |
                    (is_ctrl ? (1u << 14) : 0u) | /* DTC=1 for Control, DTC=0 for Bulk */
                    (((ULONG)mps & 0x7ffu) << 16) |
                    ((is_ctrl && eps != 2u) ? (1u << 27) : 0u) | /* C=1 split control */
                    (4u << 28); /* RL=4 */

    ULONG ep_caps = (1u << 30); /* Mult = 1 */
    if (eps != 2u && dev->parent_dev > 0u) {
        USB_DEV *hub = &g_usb.devs[dev->parent_dev - 1u];
        ep_caps |= ((ULONG)hub->usb_addr << 16) | ((ULONG)dev->hub_port << 23);
    }

    UCHAR init_tog = 0u;
    if (!is_ctrl)
        init_tog = is_in ? dev->toggle_in[ep_num & 15u] : dev->toggle_out[ep_num & 15u];

    usb_mem_zero(qh, sizeof(*qh));
    qh->ep_char      = ep_char;
    qh->ep_caps      = ep_caps;
    qh->cur_qtd      = 0u;
    qh->next_qtd     = qtds_bus;
    qh->alt_next_qtd = EHCI_LP_TERMINATE;
    qh->token        = init_tog ? EHCI_QTD_TOGGLE : 0u;

    KeClearEvent(&hc->done_event);
    {
        UCHAR old_irql = 0u;
        KeAcquireSpinLock(&g_usb.async_lock, &old_irql);
        qh->horiz_link = ahead->horiz_link;
        __asm__ volatile("sync" ::: "memory");
        ahead->horiz_link = qh_bus | EHCI_LP_TYPE_QH;
        __asm__ volatile("sync" ::: "memory");
        KeReleaseSpinLock(&g_usb.async_lock, old_irql);
    }

    ULONG cmd = hc_read32(op, EHCI_USBCMD);
    if (!(cmd & EHCI_CMD_ASE))
        hc_write32(op, EHCI_USBCMD, cmd | EHCI_CMD_ASE);

    ULONG completed = 0u;
    for (ULONG sp = 0u; sp < 30u; ++sp) {
        ULONG any_act = 0u, halted = 0u;
        if (qh->token & EHCI_QTD_HALTED)
            halted = 1u;
        for (ULONG i = 0u; i < q_cnt; ++i) {
            ULONG tk = qtds[i].token;
            if (tk & EHCI_QTD_HALTED) { halted = 1u; break; }
            if (tk & EHCI_QTD_ACTIVE) { any_act = 1u; }
        }
        if (halted || !any_act || qh->cur_qtd == dummy_bus || qh->next_qtd == EHCI_LP_TERMINATE) {
            if (!any_act || halted || (!is_ctrl && qh->cur_qtd == dummy_bus)) {
                completed = 1u;
                break;
            }
        }
        KeStallExecutionProcessor(5u);
    }

    if (!completed) {
        ULONG waited = 0u;
        while (waited < timeout_ms && !g_usb.stop_thread) {
            LARGE_INTEGER li = { 0xFFFFB1E0u /* -20,000 */, -1 };
            KeWaitForSingleObject(&hc->done_event, 0u, 0, FALSE, &li);
            KeClearEvent(&hc->done_event);
            ULONG any_act = 0u, halted = 0u;
            if (qh->token & EHCI_QTD_HALTED) halted = 1u;
            for (ULONG i = 0u; i < q_cnt; ++i) {
                ULONG tk = qtds[i].token;
                if (tk & EHCI_QTD_HALTED) { halted = 1u; break; }
                if (tk & EHCI_QTD_ACTIVE) { any_act = 1u; }
            }
            if (halted || !any_act || (!is_ctrl && qh->cur_qtd == dummy_bus)) {
                completed = 1u;
                break;
            }
            waited += 2u;
        }
    }

    UCHAR saved_tog = (qh->token & EHCI_QTD_TOGGLE) ? 1u : 0u;
    ULONG saved_qh_err = qh->token & EHCI_QTD_ERR_MASK;

    /* Unlink QH safely alongside any active async bulk QHs, halt overlay, and confirm hardware IAA */
    {
        UCHAR old_irql = 0u;
        KeAcquireSpinLock(&g_usb.async_lock, &old_irql);
        qh->next_qtd     = EHCI_LP_TERMINATE;
        qh->alt_next_qtd = EHCI_LP_TERMINATE;
        qh->token        = (qh->token & ~EHCI_QTD_ACTIVE) | EHCI_QTD_HALTED;
        __asm__ volatile("sync" ::: "memory");
        EHCI_QH *prev = ahead;
        for (ULONG k = 0u; k < HC_MAX_ASYNC_PIPES + 4u; ++k) {
            ULONG nxt = prev->horiz_link;
            if ((nxt & ~0x1fu) == qh_bus) {
                prev->horiz_link = qh->horiz_link;
                break;
            }
            if ((nxt & EHCI_LP_TERMINATE) || (nxt & ~0x1fu) == (hc->dma_bus + 0x0000u))
                break;
            ULONG off = (nxt & ~0x1fu) - hc->dma_bus;
            if (off >= HC_DMA_BYTES) break;
            prev = (EHCI_QH *)(hc->dma_kseg1 + off);
        }
        __asm__ volatile("sync" ::: "memory");
        KeReleaseSpinLock(&g_usb.async_lock, old_irql);
    }

    BOOLEAN iaa_ok = usb_ehci_wait_iaa_or_recover(hc);

    if (!is_ctrl) {
        if (is_in) dev->toggle_in[ep_num & 15u] = saved_tog;
        else       dev->toggle_out[ep_num & 15u] = saved_tog;
    }

    if (!iaa_ok)
        return STATUS_IO_DEVICE_ERROR;
    if (!completed)
        return g_usb.stop_thread ? STATUS_DELETE_PENDING : STATUS_IO_TIMEOUT;
    if (saved_qh_err)
        return STATUS_IO_DEVICE_ERROR;
    for (ULONG i = 0u; i < q_cnt; ++i) {
        if (qtds[i].token & EHCI_QTD_ERR_MASK)
            return STATUS_IO_DEVICE_ERROR;
    }

    ULONG rem_total = 0u;
    ULONG d_start = is_ctrl ? 1u : 0u;
    ULONG d_end   = is_ctrl ? (q_cnt - 1u) : q_cnt;
    for (ULONG i = d_start; i < d_end; ++i)
        rem_total += (qtds[i].token >> 16) & 0x7fffu;

    ULONG xfer_bytes = (data_len > rem_total) ? (data_len - rem_total) : 0u;
    if (is_in && xfer_bytes > 0u && data_buf)
        usb_mem_copy(data_buf, bounce_k1, xfer_bytes);
    if (actual_out)
        *actual_out = xfer_bytes;
    return STATUS_SUCCESS;
}

/* ============================================================================
 * Unified Transfer Wrappers & M4.3 Exported URB Primitives
 * ============================================================================ */
static NTSTATUS usb_hc_control_msg(USB_DEV *dev, UCHAR bmReqType, UCHAR bReq,
                                   USHORT wVal, USHORT wIdx, PVOID buf, ULONG len,
                                   ULONG *actual_out)
{
    if (!dev || dev->hc_idx >= g_usb.hc_count)
        return STATUS_INVALID_PARAMETER;
    USB_HC *hc = &g_usb.hcs[dev->hc_idx];
    USB_SETUP_PKT sp = { bmReqType, bReq, wVal, wIdx, (USHORT)len };
    UCHAR is_in = (bmReqType & 0x80u) ? 1u : 0u;

    usb_lock_wait(&hc->xfer_lock);
    usb_diag_stage(0x4354524Cu /* 'CTRL' */, ((ULONG)hc->index << 24) | ((ULONG)dev->usb_addr << 16) | ((ULONG)bReq << 8) | (len & 0xffu));
    NTSTATUS st = (hc->type == HC_TYPE_EHCI)
        ? usb_ehci_sync_xfer(hc, dev, 0u, 1u, is_in, &sp, buf, len, actual_out, 500u)
        : usb_ohci_sync_xfer(hc, dev, 0u, 1u, is_in, &sp, buf, len, actual_out, 500u);
    if (st != STATUS_SUCCESS) usb_diag_err(st);
    usb_diag_stage(0x49444C45u /* 'IDLE' */, st);
    usb_lock_release(&hc->xfer_lock);
    return st;
}

static NTSTATUS usb_hc_bulk_msg(USB_DEV *dev, UCHAR ep_addr, PVOID buf, ULONG len,
                                ULONG *actual_out, ULONG timeout_ms)
{
    if (!dev || !dev->active || dev->hc_idx >= g_usb.hc_count)
        return STATUS_DEVICE_NOT_CONNECTED;
    USB_HC *hc = &g_usb.hcs[dev->hc_idx];
    UCHAR is_in = (ep_addr & 0x80u) ? 1u : 0u;
    UCHAR ep_num = ep_addr & 0x0fu;

    usb_lock_wait(&hc->xfer_lock);
    usb_diag_stage(0x42554C4Bu /* 'BULK' */, ((ULONG)hc->index << 24) | ((ULONG)dev->usb_addr << 16) | ((ULONG)ep_addr << 8) | ((len >> 9) & 0xffu));
    NTSTATUS st = (hc->type == HC_TYPE_EHCI)
        ? usb_ehci_sync_xfer(hc, dev, ep_num, 0u, is_in, 0, buf, len, actual_out, timeout_ms)
        : usb_ohci_sync_xfer(hc, dev, ep_num, 0u, is_in, 0, buf, len, actual_out, timeout_ms);
    if (st != STATUS_SUCCESS) usb_diag_err(st);
    usb_diag_stage(0x49444C45u /* 'IDLE' */, st);
    usb_lock_release(&hc->xfer_lock);
    return st;
}

/* Arm or re-arm an async Interrupt IN (HID) or Async Bulk (M4.3 Wi-Fi) pipe */
static NTSTATUS usb_async_pipe_start(USB_DEV *dev, UCHAR ep_addr, USHORT mps,
                                     ULONG is_periodic, PVOID user_buf, ULONG len,
                                     USB8089_ASYNC_CB cb, PVOID cb_ctx)
{
    if (g_usb.stop_thread)
        return STATUS_DELETE_PENDING;
    if (!dev || !dev->active || dev->hc_idx >= g_usb.hc_count || len > HC_ASYNC_BUF_MAX)
        return STATUS_INVALID_PARAMETER;
    USB_HC *hc = &g_usb.hcs[dev->hc_idx];
    UCHAR is_in = (ep_addr & 0x80u) ? 1u : 0u;
    UCHAR ep_num = ep_addr & 0x0fu;
    if (mps < 4u) mps = 8u;

    UCHAR old_irql = 0u;
    KeAcquireSpinLock(&g_usb.async_lock, &old_irql);
    usb_reclaim_pending_pipes_locked(hc);

    ULONG slot = HC_MAX_ASYNC_PIPES;
    for (ULONG i = 0u; i < HC_MAX_ASYNC_PIPES; ++i) {
        if (hc->async_pipes[i].in_use == USB_PIPE_FREE) {
            slot = i;
            break;
        }
    }
    if (slot == HC_MAX_ASYNC_PIPES) {
        KeReleaseSpinLock(&g_usb.async_lock, old_irql);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    USB_ASYNC_PIPE *p = &hc->async_pipes[slot];
    usb_mem_zero(p, sizeof(*p));
    p->in_use      = USB_PIPE_ACTIVE;
    p->is_periodic = is_periodic;
    p->dev_idx     = (ULONG)(dev - &g_usb.devs[0]);
    p->ep_addr     = ep_addr;
    p->ep_num      = ep_num;
    p->max_pkt     = mps;
    p->req_len     = len;
    p->user_buf    = user_buf;
    p->cb          = cb;
    p->cb_ctx      = cb_ctx;

    if (hc->type == HC_TYPE_OHCI) {
        /* Async descriptors at +0x2000 (128B/slot), 4 KiB page-aligned buffer at +0x4000 */
        ULONG desc_off = 0x2000u + slot * 128u;
        ULONG buf_off  = 0x4000u + slot * HC_ASYNC_BUF_MAX;
        p->kseg1_buf     = hc->dma_kseg1 + buf_off;
        p->bus_buf       = hc->dma_bus   + buf_off;
        p->ohci_ed       = (OHCI_ED *)(hc->dma_kseg1 + desc_off);
        p->ohci_ed_bus   = hc->dma_bus + desc_off;
        p->ohci_td       = (OHCI_TD *)(hc->dma_kseg1 + desc_off + 32u);
        p->ohci_td_bus   = hc->dma_bus + desc_off + 32u;
        p->ohci_dummy    = (OHCI_TD *)(hc->dma_kseg1 + desc_off + 64u);
        p->ohci_dummy_bus= hc->dma_bus + desc_off + 64u;

        if (!is_in && user_buf && len > 0u)
            usb_mem_copy(p->kseg1_buf, user_buf, len);

        usb_mem_zero(p->ohci_dummy, sizeof(OHCI_TD));
        p->ohci_td->info   = OHCI_TD_CC_NOTACC | OHCI_TD_T_AUTO |
                             (is_in ? (OHCI_TD_DP_IN | OHCI_TD_R) : OHCI_TD_DP_OUT);
        p->ohci_td->cbp    = (len > 0u) ? p->bus_buf : 0u;
        p->ohci_td->be     = (len > 0u) ? (p->bus_buf + len - 1u) : 0u;
        p->ohci_td->nexttd = p->ohci_dummy_bus;

        UCHAR tog = is_in ? dev->toggle_in[ep_num] : dev->toggle_out[ep_num];
        p->ohci_ed->info   = ((ULONG)dev->usb_addr & 0x7fu) |
                             ((ULONG)ep_num << 7) |
                             ((dev->speed == USB_SPEED_LOW) ? OHCI_ED_LOWSPEED : 0u) |
                             ((ULONG)mps << 16);
        p->ohci_ed->tailp  = p->ohci_dummy_bus;
        p->ohci_ed->headp  = p->ohci_td_bus | (tog ? 2u : 0u);

        /* Link behind Periodic Anchor ED (+0x0100) for ~8ms polling or fast async */
        OHCI_ED *anchor = (OHCI_ED *)(hc->dma_kseg1 + 0x0100u);
        p->ohci_ed->nexted = anchor->nexted;
        __asm__ volatile("sync" ::: "memory");
        anchor->nexted = p->ohci_ed_bus;
        __asm__ volatile("sync" ::: "memory");
    } else {
        /* EHCI Async / Split-Periodic slots at +0x2000 (128B/slot), 4 KiB buf at +0x4000 */
        ULONG desc_off = 0x2000u + slot * 128u;
        ULONG buf_off  = 0x4000u + slot * HC_ASYNC_BUF_MAX;
        p->kseg1_buf   = hc->dma_kseg1 + buf_off;
        p->bus_buf     = hc->dma_bus   + buf_off;
        p->ehci_qh     = (EHCI_QH *)(hc->dma_kseg1 + desc_off);
        p->ehci_qh_bus = hc->dma_bus + desc_off;
        p->ehci_qtd    = (EHCI_QTD *)(hc->dma_kseg1 + desc_off + 64u);
        p->ehci_qtd_bus= hc->dma_bus + desc_off + 64u;

        if (!is_in && user_buf && len > 0u)
            usb_mem_copy(p->kseg1_buf, user_buf, len);

        usb_ehci_fill_qtd(p->ehci_qtd, EHCI_LP_TERMINATE, EHCI_LP_TERMINATE,
                          EHCI_QTD_ACTIVE | EHCI_QTD_CERR_3 | EHCI_QTD_IOC |
                          (is_in ? EHCI_QTD_PID_IN : EHCI_QTD_PID_OUT),
                          p->bus_buf, len);

        ULONG eps = (dev->speed == USB_SPEED_HIGH) ? 2u :
                    ((dev->speed == USB_SPEED_LOW) ? 1u : 0u);
        ULONG ep_caps = (1u << 30) | (is_periodic ? 0x01u : 0u); /* S-mask=0x01 if periodic */
        if (eps != 2u && dev->parent_dev > 0u) {
            USB_DEV *hub = &g_usb.devs[dev->parent_dev - 1u];
            ep_caps |= 0x1c00u | ((ULONG)hub->usb_addr << 16) | ((ULONG)dev->hub_port << 23);
        }
        UCHAR tog = is_in ? dev->toggle_in[ep_num] : dev->toggle_out[ep_num];

        /* Update QH fields safely without zeroing horiz_link in live DMA memory */
        p->ehci_qh->token        = EHCI_QTD_HALTED;
        p->ehci_qh->next_qtd     = EHCI_LP_TERMINATE;
        p->ehci_qh->alt_next_qtd = EHCI_LP_TERMINATE;
        __asm__ volatile("sync" ::: "memory");
        p->ehci_qh->ep_char      = ((ULONG)dev->usb_addr & 0x7fu) |
                                   ((ULONG)ep_num << 8) |
                                   (eps << 12) |
                                   ((ULONG)mps << 16) |
                                   (is_periodic ? 0u : (4u << 28));
        p->ehci_qh->ep_caps      = ep_caps;
        p->ehci_qh->cur_qtd      = 0u;
        for (ULONG b = 0u; b < 5u; ++b)
            p->ehci_qh->buf[b] = 0u;

        if (is_periodic) {
            EHCI_QH *phead = (EHCI_QH *)(hc->dma_kseg1 + 0x0100u);
            p->ehci_qh->horiz_link = phead->horiz_link;
            p->ehci_qh->next_qtd   = p->ehci_qtd_bus;
            p->ehci_qh->token      = tog ? EHCI_QTD_TOGGLE : 0u;
            __asm__ volatile("sync" ::: "memory");
            phead->horiz_link = p->ehci_qh_bus | EHCI_LP_TYPE_QH;
        } else {
            EHCI_QH *ahead = (EHCI_QH *)(hc->dma_kseg1 + 0x0000u);
            p->ehci_qh->horiz_link = ahead->horiz_link;
            p->ehci_qh->next_qtd   = p->ehci_qtd_bus;
            p->ehci_qh->token      = tog ? EHCI_QTD_TOGGLE : 0u;
            __asm__ volatile("sync" ::: "memory");
            ahead->horiz_link = p->ehci_qh_bus | EHCI_LP_TYPE_QH;
        }
        __asm__ volatile("sync" ::: "memory");
    }

    KeReleaseSpinLock(&g_usb.async_lock, old_irql);
    return STATUS_SUCCESS;
}

static void usb_async_reap_all(void)
{
    UCHAR old_irql = 0u;
    KeAcquireSpinLock(&g_usb.async_lock, &old_irql);

    for (ULONG h = 0u; h < g_usb.hc_count; ++h) {
        USB_HC *hc = &g_usb.hcs[h];
        if (!hc->present)
            continue;
        usb_reclaim_pending_pipes_locked(hc);
        if (!hc->operational)
            continue;

        for (ULONG s = 0u; s < HC_MAX_ASYNC_PIPES; ++s) {
            USB_ASYNC_PIPE *p = &hc->async_pipes[s];
            if (p->in_use != USB_PIPE_ACTIVE)
                continue;
            USB_DEV *dev = &g_usb.devs[p->dev_idx];
            UCHAR is_in = (p->ep_addr & 0x80u) ? 1u : 0u;

            if (hc->type == HC_TYPE_OHCI) {
                ULONG hp = p->ohci_ed->headp;
                if (!(hp & 1u) && (hp & ~0xfu) != p->ohci_dummy_bus)
                    continue;

                ULONG cc = p->ohci_td->info >> 28;
                NTSTATUS st = (cc == 0u || cc == 9u) ? STATUS_SUCCESS : STATUS_IO_DEVICE_ERROR;
                ULONG xfer = p->req_len;
                if (p->ohci_td->cbp != 0u && p->ohci_td->be >= p->ohci_td->cbp) {
                    ULONG rem = (p->ohci_td->be - p->ohci_td->cbp) + 1u;
                    xfer = (p->req_len > rem) ? (p->req_len - rem) : 0u;
                }
                UCHAR new_tog = (hp & 2u) ? 1u : 0u;
                if (is_in) dev->toggle_in[p->ep_num] = new_tog;
                else       dev->toggle_out[p->ep_num] = new_tog;

                if (p->is_periodic && dev->active && !g_usb.stop_thread) {
                    if (st == STATUS_SUCCESS && p->user_buf && xfer > 0u)
                        usb_mem_copy(p->user_buf, p->kseg1_buf, xfer);

                    /* Re-arm periodic TD in place */
                    p->ohci_td->info   = OHCI_TD_CC_NOTACC | OHCI_TD_T_AUTO |
                                         (OHCI_TD_DP_IN | OHCI_TD_R);
                    p->ohci_td->cbp    = p->bus_buf;
                    p->ohci_td->be     = p->bus_buf + p->req_len - 1u;
                    p->ohci_td->nexttd = p->ohci_dummy_bus;
                    p->ohci_ed->headp  = p->ohci_td_bus | (new_tog ? 2u : 0u);
                    __asm__ volatile("sync" ::: "memory");

                    if (st == STATUS_SUCCESS && p->cb) {
                        USB8089_ASYNC_CB cb = p->cb;
                        PVOID ctx = p->cb_ctx;
                        g_usb.dpc_active_count++;
                        KeReleaseSpinLock(&g_usb.async_lock, old_irql);
                        cb(ctx, STATUS_SUCCESS, xfer);
                        KeAcquireSpinLock(&g_usb.async_lock, &old_irql);
                        g_usb.dpc_active_count--;
                    }
                } else {
                    /* Unlink one-shot async ED and hold in PIPE_RECLAIMING for >= 2 USB frames */
                    p->ohci_ed->info |= OHCI_ED_SKIP;
                    OHCI_ED *prev = (OHCI_ED *)(hc->dma_kseg1 + 0x0100u);
                    for (ULONG k = 0u; k < HC_MAX_ASYNC_PIPES + 2u && prev->nexted; ++k) {
                        if (prev->nexted == p->ohci_ed_bus) {
                            prev->nexted = p->ohci_ed->nexted;
                            break;
                        }
                        ULONG off = prev->nexted - hc->dma_bus;
                        if (off >= HC_DMA_BYTES) break;
                        prev = (OHCI_ED *)(hc->dma_kseg1 + off);
                    }
                    __asm__ volatile("sync" ::: "memory");
                    if (is_in && st == STATUS_SUCCESS && p->user_buf && xfer > 0u)
                        usb_mem_copy(p->user_buf, p->kseg1_buf, xfer);
                    USB8089_ASYNC_CB cb = p->cb;
                    PVOID ctx = p->cb_ctx;
                    p->reclaim_stamp = ((OHCI_HCCA *)hc->dma_kseg1)->frame_no;
                    p->reclaim_tick  = g_usb.reap_ticks;
                    p->in_use        = USB_PIPE_RECLAIMING;
                    if (cb) {
                        g_usb.dpc_active_count++;
                        KeReleaseSpinLock(&g_usb.async_lock, old_irql);
                        cb(ctx, st, xfer);
                        KeAcquireSpinLock(&g_usb.async_lock, &old_irql);
                        g_usb.dpc_active_count--;
                    }
                }
            } else {
                ULONG tk = p->ehci_qtd->token;
                if (tk & EHCI_QTD_ACTIVE)
                    continue;
                NTSTATUS st = (tk & EHCI_QTD_ERR_MASK) ? STATUS_IO_DEVICE_ERROR : STATUS_SUCCESS;
                ULONG rem = (tk >> 16) & 0x7fffu;
                ULONG xfer = (p->req_len > rem) ? (p->req_len - rem) : 0u;
                UCHAR new_tog = (p->ehci_qh->token & EHCI_QTD_TOGGLE) ? 1u : 0u;
                if (is_in) dev->toggle_in[p->ep_num] = new_tog;
                else       dev->toggle_out[p->ep_num] = new_tog;

                if (p->is_periodic && dev->active && !g_usb.stop_thread) {
                    if (st == STATUS_SUCCESS && p->user_buf && xfer > 0u)
                        usb_mem_copy(p->user_buf, p->kseg1_buf, xfer);
                    usb_ehci_fill_qtd(p->ehci_qtd, EHCI_LP_TERMINATE, EHCI_LP_TERMINATE,
                                      EHCI_QTD_ACTIVE | EHCI_QTD_CERR_3 | EHCI_QTD_IOC | EHCI_QTD_PID_IN,
                                      p->bus_buf, p->req_len);
                    p->ehci_qh->next_qtd = p->ehci_qtd_bus;
                    p->ehci_qh->token    = new_tog ? EHCI_QTD_TOGGLE : 0u;
                    __asm__ volatile("sync" ::: "memory");
                    if (st == STATUS_SUCCESS && p->cb) {
                        USB8089_ASYNC_CB cb = p->cb;
                        PVOID ctx = p->cb_ctx;
                        g_usb.dpc_active_count++;
                        KeReleaseSpinLock(&g_usb.async_lock, old_irql);
                        cb(ctx, STATUS_SUCCESS, xfer);
                        KeAcquireSpinLock(&g_usb.async_lock, &old_irql);
                        g_usb.dpc_active_count--;
                    }
                } else {
                    p->ehci_qh->next_qtd     = EHCI_LP_TERMINATE;
                    p->ehci_qh->alt_next_qtd = EHCI_LP_TERMINATE;
                    p->ehci_qh->token        = EHCI_QTD_HALTED;
                    __asm__ volatile("sync" ::: "memory");
                    EHCI_QH *head = (EHCI_QH *)(hc->dma_kseg1 + (p->is_periodic ? 0x0100u : 0x0000u));
                    EHCI_QH *prev = head;
                    for (ULONG k = 0u; k < HC_MAX_ASYNC_PIPES + 2u; ++k) {
                        ULONG nxt = prev->horiz_link;
                        if ((nxt & EHCI_LP_TERMINATE) || (nxt & ~0x1fu) == (hc->dma_bus + 0x0000u)) {
                            if ((nxt & ~0x1fu) == p->ehci_qh_bus)
                                prev->horiz_link = p->ehci_qh->horiz_link;
                            break;
                        }
                        if ((nxt & ~0x1fu) == p->ehci_qh_bus) {
                            prev->horiz_link = p->ehci_qh->horiz_link;
                            break;
                        }
                        ULONG off = (nxt & ~0x1fu) - hc->dma_bus;
                        if (off >= HC_DMA_BYTES) break;
                        prev = (EHCI_QH *)(hc->dma_kseg1 + off);
                    }
                    __asm__ volatile("sync" ::: "memory");
                    if (is_in && st == STATUS_SUCCESS && p->user_buf && xfer > 0u)
                        usb_mem_copy(p->user_buf, p->kseg1_buf, xfer);
                    USB8089_ASYNC_CB cb = p->cb;
                    PVOID ctx = p->cb_ctx;
                    p->reclaim_tick = g_usb.reap_ticks;
                    if (p->is_periodic) {
                        p->reclaim_stamp = (hc_read32(hc->op_base, EHCI_FRINDEX) >> 3) & 0x3ffu;
                    } else {
                        p->reclaim_stamp = ++hc->async_reclaim_gen;
                        usb_ehci_arm_iaa_locked(hc);
                    }
                    p->in_use = USB_PIPE_RECLAIMING;
                    if (cb) {
                        g_usb.dpc_active_count++;
                        KeReleaseSpinLock(&g_usb.async_lock, old_irql);
                        cb(ctx, st, xfer);
                        KeAcquireSpinLock(&g_usb.async_lock, &old_irql);
                        g_usb.dpc_active_count--;
                    }
                }
            }
        }
    }

    KeReleaseSpinLock(&g_usb.async_lock, old_irql);
}

static void usb_cancel_dev_pipes(ULONG dev_idx, UCHAR ep_match)
{
    UCHAR old_irql = 0u;
    ULONG unlinked_any = 0u;
    KeAcquireSpinLock(&g_usb.async_lock, &old_irql);

    for (ULONG h = 0u; h < g_usb.hc_count; ++h) {
        USB_HC *hc = &g_usb.hcs[h];
        if (!hc->present) continue;
        for (ULONG s = 0u; s < HC_MAX_ASYNC_PIPES; ++s) {
            USB_ASYNC_PIPE *p = &hc->async_pipes[s];
            if (p->in_use != USB_PIPE_ACTIVE || p->dev_idx != dev_idx)
                continue;
            if (ep_match != 0xffu && p->ep_addr != ep_match)
                continue;
            p->cb = 0;
            if (hc->type == HC_TYPE_OHCI) {
                p->ohci_ed->info |= OHCI_ED_SKIP;
                OHCI_ED *prev = (OHCI_ED *)(hc->dma_kseg1 + 0x0100u);
                for (ULONG k = 0u; k < HC_MAX_ASYNC_PIPES + 2u && prev->nexted; ++k) {
                    if (prev->nexted == p->ohci_ed_bus) {
                        prev->nexted = p->ohci_ed->nexted;
                        break;
                    }
                    ULONG off = prev->nexted - hc->dma_bus;
                    if (off >= HC_DMA_BYTES) break;
                    prev = (OHCI_ED *)(hc->dma_kseg1 + off);
                }
                __asm__ volatile("sync" ::: "memory");
                p->reclaim_stamp = ((OHCI_HCCA *)hc->dma_kseg1)->frame_no;
                p->reclaim_tick  = g_usb.reap_ticks;
            } else {
                p->ehci_qh->next_qtd     = EHCI_LP_TERMINATE;
                p->ehci_qh->alt_next_qtd = EHCI_LP_TERMINATE;
                p->ehci_qh->token        = EHCI_QTD_HALTED;
                __asm__ volatile("sync" ::: "memory");
                EHCI_QH *prev = (EHCI_QH *)(hc->dma_kseg1 + (p->is_periodic ? 0x0100u : 0x0000u));
                for (ULONG k = 0u; k < HC_MAX_ASYNC_PIPES + 2u; ++k) {
                    ULONG nxt = prev->horiz_link;
                    if ((nxt & ~0x1fu) == p->ehci_qh_bus) {
                        prev->horiz_link = p->ehci_qh->horiz_link;
                        break;
                    }
                    if ((nxt & EHCI_LP_TERMINATE) || (nxt & ~0x1fu) == hc->dma_bus)
                        break;
                    ULONG off = (nxt & ~0x1fu) - hc->dma_bus;
                    if (off >= HC_DMA_BYTES) break;
                    prev = (EHCI_QH *)(hc->dma_kseg1 + off);
                }
                __asm__ volatile("sync" ::: "memory");
                p->reclaim_tick = g_usb.reap_ticks;
                if (hc->operational) {
                    if (p->is_periodic) {
                        p->reclaim_stamp = (hc_read32(hc->op_base, EHCI_FRINDEX) >> 3) & 0x3ffu;
                    } else {
                        p->reclaim_stamp = ++hc->async_reclaim_gen;
                        usb_ehci_arm_iaa_locked(hc);
                    }
                }
            }
            p->in_use = hc->operational ? USB_PIPE_RECLAIMING : USB_PIPE_FREE;
            unlinked_any = 1u;
        }
        usb_reclaim_pending_pipes_locked(hc);
    }

    KeReleaseSpinLock(&g_usb.async_lock, old_irql);

    /* If called at PASSIVE_LEVEL, wait up to 24 ms until hardware reclamation completes
     * so callers (e.g. Rtl8187Halt / detach) know DMA into cancelled buffers has ceased. */
    if (unlinked_any && old_irql == 0u) {
        for (ULONG w = 0u; w < 12u; ++w) {
            ULONG still_pend = 0u;
            KeAcquireSpinLock(&g_usb.async_lock, &old_irql);
            for (ULONG h = 0u; h < g_usb.hc_count; ++h) {
                USB_HC *hc = &g_usb.hcs[h];
                if (!hc->present) continue;
                usb_reclaim_pending_pipes_locked(hc);
                for (ULONG s = 0u; s < HC_MAX_ASYNC_PIPES; ++s) {
                    USB_ASYNC_PIPE *p = &hc->async_pipes[s];
                    if (p->in_use == USB_PIPE_RECLAIMING && p->dev_idx == dev_idx &&
                        (ep_match == 0xffu || p->ep_addr == ep_match)) {
                        still_pend = 1u;
                    }
                }
            }
            KeReleaseSpinLock(&g_usb.async_lock, old_irql);
            if (!still_pend)
                break;
            usb_delay_ms(2u);
        }
    }
}

/* ============================================================================
 * Exported Kernel APIs for M4.3 RTL8187B (0bda:8189) USB Wi-Fi Driver
 * ============================================================================ */
ULONG Usb8089FindDevice(USHORT vid, USHORT pid, ULONG instance)
{
    ULONG seen = 0u;
    for (ULONG i = 0u; i < USB8089_MAX_DEVS; ++i) {
        USB_DEV *d = &g_usb.devs[i];
        if (d->active && d->vid == vid && d->pid == pid) {
            if (seen == instance)
                return ((d->generation & 0x7fffu) << 16) | (i + 1u);
            seen++;
        }
    }
    /* QEMU testbench fallback: if probing 0bda:8189 and a YL8187SIM virtual pipe (role=5) is attached */
    if (vid == 0x0bdau && pid == 0x8189u && instance == 0u) {
        for (ULONG i = 0u; i < USB8089_MAX_DEVS; ++i) {
            USB_DEV *d = &g_usb.devs[i];
            if (d->active && d->driver_role == 5u && d->vid == 0x0403u && d->pid == 0x6001u)
                return 0x80000000u | ((d->generation & 0x7fffu) << 16) | (i + 1u);
        }
    }
    return 0u;
}

static USB_DEV *usb_resolve_handle(ULONG handle)
{
    ULONG idx1 = handle & 0xffffu;
    ULONG gen  = (handle >> 16) & 0x7fffu;
    if (idx1 == 0u || idx1 > USB8089_MAX_DEVS)
        return 0;
    USB_DEV *d = &g_usb.devs[idx1 - 1u];
    if (!d->active || (d->generation & 0x7fffu) != gen)
        return 0;
    return d;
}

static void usb_io_enter(void)
{
    UCHAR oirql = 0u;
    KeAcquireSpinLock(&g_usb.async_lock, &oirql);
    g_usb.active_io_count++;
    KeReleaseSpinLock(&g_usb.async_lock, oirql);
}

static void usb_io_leave(void)
{
    UCHAR oirql = 0u;
    KeAcquireSpinLock(&g_usb.async_lock, &oirql);
    if (g_usb.active_io_count > 0u)
        g_usb.active_io_count--;
    KeReleaseSpinLock(&g_usb.async_lock, oirql);
}

NTSTATUS Usb8089ControlTransfer(ULONG dev_handle, UCHAR bmReqType, UCHAR bReq,
                                USHORT wValue, USHORT wIndex, PVOID buf, ULONG len,
                                ULONG *actual_len)
{
    if (g_usb.stop_thread) return STATUS_DELETE_PENDING;
    usb_io_enter();
    USB_DEV *d = usb_resolve_handle(dev_handle);
    NTSTATUS st = d ? usb_hc_control_msg(d, bmReqType, bReq, wValue, wIndex, buf, len, actual_len)
                    : STATUS_DEVICE_NOT_CONNECTED;
    usb_io_leave();
    return st;
}

NTSTATUS Usb8089BulkTransfer(ULONG dev_handle, UCHAR ep_addr, PVOID buf, ULONG len,
                             ULONG *actual_len, ULONG timeout_ms)
{
    if (g_usb.stop_thread) return STATUS_DELETE_PENDING;
    usb_io_enter();
    USB_DEV *d = usb_resolve_handle(dev_handle);
    NTSTATUS st = d ? usb_hc_bulk_msg(d, ep_addr, buf, len, actual_len, timeout_ms)
                    : STATUS_DEVICE_NOT_CONNECTED;
    usb_io_leave();
    return st;
}

NTSTATUS Usb8089SubmitAsyncBulk(ULONG dev_handle, UCHAR ep_addr, PVOID buf, ULONG len,
                                USB8089_ASYNC_CB cb, PVOID ctx)
{
    if (g_usb.stop_thread) return STATUS_DELETE_PENDING;
    usb_io_enter();
    USB_DEV *d = usb_resolve_handle(dev_handle);
    NTSTATUS st = STATUS_DEVICE_NOT_CONNECTED;
    if (d) {
        USHORT mps = (d->speed == USB_SPEED_HIGH) ? 512u : 64u;
        st = usb_async_pipe_start(d, ep_addr, mps, 0u, buf, len, cb, ctx);
    }
    usb_io_leave();
    return st;
}

void Usb8089CancelEndpoint(ULONG dev_handle, UCHAR ep_addr)
{
    usb_io_enter();
    USB_DEV *d = usb_resolve_handle(dev_handle);
    if (d)
        usb_cancel_dev_pipes((ULONG)(d - &g_usb.devs[0]), ep_addr);
    usb_io_leave();
}

/* ============================================================================
 * ISR & DPC
 * ============================================================================ */
static BOOLEAN Usb8089Isr(PVOID irq_obj, PVOID ctx)
{
    (void)irq_obj;
    ULONG irq_lvl = (ULONG)(uintptr_t)ctx;
    BOOLEAN claimed = FALSE;

    for (ULONG i = 0u; i < g_usb.hc_count; ++i) {
        USB_HC *hc = &g_usb.hcs[i];
        if (!hc->present || !hc->operational || hc->irq_level != irq_lvl)
            continue;
        if (hc->type == HC_TYPE_OHCI) {
            ULONG st = hc_read32(hc->mmio, OHCI_INTRSTATUS);
            ULONG en = hc_read32(hc->mmio, OHCI_INTRENABLE);
            if ((en & OHCI_INTR_MIE) && (st & (en & 0x7fu))) {
                OHCI_HCCA *hcca = (OHCI_HCCA *)hc->dma_kseg1;
                hcca->done_head = 0u;
                __asm__ volatile("sync" ::: "memory");
                hc_write32(hc->mmio, OHCI_INTRSTATUS, st & 0x7fu);
                hc->irq_count++;
                claimed = TRUE;
            }
        } else {
            ULONG st = hc_read32(hc->op_base, EHCI_USBSTS);
            ULONG en = hc_read32(hc->op_base, EHCI_USBINTR);
            if (st & en) {
                hc_write32(hc->op_base, EHCI_USBSTS, st & EHCI_STS_ACK_MASK);
                hc->irq_count++;
                claimed = TRUE;
            }
        }
    }

    if (claimed && !g_usb.stop_thread)
        KeInsertQueueDpc(&g_usb.isr_dpc, 0, 0);
    return claimed;
}

static void Usb8089Dpc(PVOID dpc, PVOID ctx, PVOID arg1, PVOID arg2)
{
    (void)dpc; (void)ctx; (void)arg1; (void)arg2;
    UCHAR oirql = 0u;
    KeAcquireSpinLock(&g_usb.async_lock, &oirql);
    if (g_usb.stop_thread) {
        KeReleaseSpinLock(&g_usb.async_lock, oirql);
        return;
    }
    g_usb.dpc_active_count++;
    KeReleaseSpinLock(&g_usb.async_lock, oirql);

    for (ULONG i = 0u; i < g_usb.hc_count; ++i) {
        if (g_usb.hcs[i].present && g_usb.hcs[i].operational)
            KeSetEvent(&g_usb.hcs[i].done_event, IO_NO_INCREMENT, FALSE);
    }
    usb_async_reap_all();

    KeAcquireSpinLock(&g_usb.async_lock, &oirql);
    g_usb.dpc_active_count--;
    KeReleaseSpinLock(&g_usb.async_lock, oirql);
}

/* Dedicated 10 ms (100 Hz) DISPATCH_LEVEL timer DPC for low-latency HID & async reaping */
static void Usb8089ReapTimerDpc(PVOID dpc, PVOID ctx, PVOID arg1, PVOID arg2)
{
    (void)dpc; (void)ctx; (void)arg1; (void)arg2;
    UCHAR oirql = 0u;
    KeAcquireSpinLock(&g_usb.async_lock, &oirql);
    if (g_usb.stop_thread) {
        KeReleaseSpinLock(&g_usb.async_lock, oirql);
        return;
    }
    g_usb.dpc_active_count++;
    KeReleaseSpinLock(&g_usb.async_lock, oirql);

    g_usb.reap_ticks++;
    usb_async_reap_all();

    KeAcquireSpinLock(&g_usb.async_lock, &oirql);
    g_usb.dpc_active_count--;
    ULONG stopping = g_usb.stop_thread;
    KeReleaseSpinLock(&g_usb.async_lock, oirql);

    if (!stopping) {
        LARGE_INTEGER due = { 0xFFFE7960u /* -100,000 (10 ms) */, -1 };
        KeSetTimer(&g_usb.reap_timer, due, &g_usb.reap_dpc);
    }
}

/* ============================================================================
 * USB Device Enumeration, Hub Management & Hotplug
 * ============================================================================ */
static void usb_fetch_string_ascii(USB_DEV *dev, UCHAR str_idx, char *out, ULONG max_chars)
{
    if (!str_idx || max_chars < 2u) return;
    UCHAR sbuf[64];
    ULONG act = 0u;
    usb_mem_zero(sbuf, sizeof(sbuf));
    if (usb_hc_control_msg(dev, 0x80u, USB_REQ_GET_DESCRIPTOR,
                           (USHORT)((USB_DT_STRING << 8) | str_idx), 0x0409u,
                           sbuf, sizeof(sbuf), &act) != STATUS_SUCCESS || act < 4u)
        return;
    ULONG bLen = sbuf[0];
    if (bLen > act) bLen = act;
    ULONG pos = 0u;
    for (ULONG i = 2u; i + 1u < bLen && pos + 1u < max_chars; i += 2u) {
        UCHAR ch = sbuf[i];
        UCHAR hi = sbuf[i + 1u];
        if (hi == 0u && ch >= 32u && ch < 127u)
            out[pos++] = (char)ch;
    }
    while (pos > 0u && out[pos - 1u] == ' ')
        pos--;
    out[pos] = 0;
}

static void usb_detach_device(ULONG dev_idx)
{
    if (dev_idx >= USB8089_MAX_DEVS)
        return;
    USB_DEV *d = &g_usb.devs[dev_idx];
    if (!d->active)
        return;

    /* Recursively detach children if external hub */
    if (d->driver_role == 1u) {
        for (ULONG p = 0u; p < 8u; ++p) {
            if (d->hub_child_dev[p]) {
                usb_detach_device(d->hub_child_dev[p] - 1u);
                d->hub_child_dev[p] = 0u;
            }
        }
    }

    d->active = 0u;
    usb_cancel_dev_pipes(dev_idx, 0xffu);
    usb_hid_on_device_detach(dev_idx);
    usb_msc_on_device_detach(dev_idx);
}

static ULONG usb_enumerate_port_device(USB_HC *hc, ULONG root_port, ULONG parent_dev,
                                       ULONG hub_port, UCHAR speed)
{
    ULONG free_idx = USB8089_MAX_DEVS;
    for (ULONG i = 0u; i < USB8089_MAX_DEVS; ++i) {
        if (!g_usb.devs[i].active) {
            free_idx = i;
            break;
        }
    }
    if (free_idx == USB8089_MAX_DEVS)
        return 0u;

    USB_DEV *d = &g_usb.devs[free_idx];
    usb_mem_zero(d, sizeof(*d));
    d->active     = 1u;
    d->generation = (++g_usb.gen_counter == 0u) ? ++g_usb.gen_counter : g_usb.gen_counter;
    d->hc_idx     = hc->index;
    d->root_port  = root_port;
    d->parent_dev = parent_dev;
    d->hub_port   = hub_port;
    d->usb_addr   = 0u;
    d->speed      = speed;
    d->ep0_mps    = (speed == USB_SPEED_HIGH) ? 64u : 8u;
    d->msc_slot   = 0xffu;

    /* 1. Read first 8 bytes of Device Descriptor at address 0 */
    UCHAR dd[18];
    ULONG act = 0u;
    usb_mem_zero(dd, sizeof(dd));
    NTSTATUS st = STATUS_UNSUCCESSFUL;
    for (ULONG retry = 0u; retry < 3u; ++retry) {
        st = usb_hc_control_msg(d, 0x80u, USB_REQ_GET_DESCRIPTOR,
                                (USHORT)(USB_DT_DEVICE << 8), 0u, dd, 8u, &act);
        if (st == STATUS_SUCCESS && act >= 8u && dd[1] == USB_DT_DEVICE)
            break;
        usb_delay_ms(20u);
    }
    if (st != STATUS_SUCCESS || dd[1] != USB_DT_DEVICE) {
        d->active = 0u;
        return 0u;
    }
    if (dd[7] >= 8u && dd[7] <= 64u)
        d->ep0_mps = dd[7];

    /* 2. Assign unique USB address (1..63) */
    UCHAR new_addr = 1u;
    for (ULONG try_a = 0u; try_a < 63u; ++try_a) {
        hc->next_addr = (hc->next_addr % 63u) + 1u;
        UCHAR cand = (UCHAR)hc->next_addr;
        ULONG clash = 0u;
        for (ULONG i = 0u; i < USB8089_MAX_DEVS; ++i) {
            if (i != free_idx && g_usb.devs[i].active &&
                g_usb.devs[i].hc_idx == hc->index && g_usb.devs[i].usb_addr == cand) {
                clash = 1u;
                break;
            }
        }
        if (!clash) { new_addr = cand; break; }
    }

    if (usb_hc_control_msg(d, 0x00u, USB_REQ_SET_ADDRESS, new_addr, 0u, 0, 0u, 0) != STATUS_SUCCESS) {
        d->active = 0u;
        return 0u;
    }
    usb_delay_ms(10u);
    d->usb_addr = new_addr;

    /* 3. Read full 18-byte Device Descriptor */
    if (usb_hc_control_msg(d, 0x80u, USB_REQ_GET_DESCRIPTOR,
                           (USHORT)(USB_DT_DEVICE << 8), 0u, dd, 18u, &act) != STATUS_SUCCESS || act < 18u) {
        d->active = 0u;
        return 0u;
    }
    d->dev_class = dd[4];
    d->vid = (USHORT)(dd[8] | ((USHORT)dd[9] << 8));
    d->pid = (USHORT)(dd[10] | ((USHORT)dd[11] << 8));
    usb_fetch_string_ascii(d, dd[15], d->product, sizeof(d->product));

    /* 4. Read Configuration Descriptor (up to 512 bytes for multi-interface 2.4GHz dongles) */
    UCHAR cfg[512];
    usb_mem_zero(cfg, sizeof(cfg));
    if (usb_hc_control_msg(d, 0x80u, USB_REQ_GET_DESCRIPTOR,
                           (USHORT)(USB_DT_CONFIG << 8), 0u, cfg, 9u, &act) == STATUS_SUCCESS && act >= 9u) {
        ULONG tot_len = (ULONG)(cfg[2] | ((ULONG)cfg[3] << 8));
        if (tot_len > sizeof(cfg)) tot_len = sizeof(cfg);
        d->config_val = cfg[5];
        if (usb_hc_control_msg(d, 0x80u, USB_REQ_GET_DESCRIPTOR,
                               (USHORT)(USB_DT_CONFIG << 8), 0u, cfg, tot_len, &act) == STATUS_SUCCESS) {
            ULONG pos = 0u;
            USB_IFC_DESC_PARSED *cur_ifc = 0;
            while (pos + 2u <= act) {
                UCHAR dlen = cfg[pos];
                UCHAR dtype = cfg[pos + 1u];
                if (dlen < 2u || pos + dlen > act) break;
                if (dtype == USB_DT_INTERFACE && dlen >= 9u) {
                    UCHAR alt = cfg[pos + 3u];
                    if (alt == 0u && d->num_ifcs < USB_MAX_IFCS_PER_DEV) {
                        cur_ifc = &d->ifcs[d->num_ifcs++];
                        usb_mem_zero(cur_ifc, sizeof(*cur_ifc));
                        cur_ifc->ifc_num      = cfg[pos + 2u];
                        cur_ifc->ifc_class    = cfg[pos + 5u];
                        cur_ifc->ifc_subclass = cfg[pos + 6u];
                        cur_ifc->ifc_proto    = cfg[pos + 7u];
                    } else if (alt != 0u) {
                        cur_ifc = 0;
                    }
                } else if (dtype == USB_DT_HID && dlen >= 9u && cur_ifc) {
                    /* Extract exact HID Report Descriptor wDescriptorLength */
                    if (cfg[pos + 6u] == USB_DT_HID_REPORT)
                        cur_ifc->hid_desc_len = (USHORT)(cfg[pos + 7u] | ((USHORT)cfg[pos + 8u] << 8));
                } else if (dtype == USB_DT_ENDPOINT && dlen >= 7u && cur_ifc) {
                    UCHAR epa  = cfg[pos + 2u];
                    UCHAR attr = cfg[pos + 3u] & 3u;
                    USHORT emps = (USHORT)((cfg[pos + 4u] | ((USHORT)cfg[pos + 5u] << 8)) & 0x7ffu);
                    if (epa & 0x80u) {
                        if (!cur_ifc->ep_in || attr == 2u || attr == 3u) {
                            cur_ifc->ep_in = epa;
                            cur_ifc->ep_in_mps = emps;
                            cur_ifc->ep_in_attr = attr;
                            cur_ifc->ep_in_interval = cfg[pos + 6u];
                        }
                    } else {
                        if (!cur_ifc->ep_out || attr == 2u) {
                            cur_ifc->ep_out = epa;
                            cur_ifc->ep_out_mps = emps;
                        }
                    }
                }
                pos += dlen;
            }
        }
    }

    if (d->config_val) {
        usb_hc_control_msg(d, 0x00u, USB_REQ_SET_CONFIGURATION, d->config_val, 0u, 0, 0u, 0);
        usb_delay_ms(10u);
    }

    /* 5. Class binding */
    char ser[20];
    usb_mem_zero(ser, sizeof(ser));
    if (d->vid == 0x0403u && d->pid == 0x6001u && dd[16])
        usb_fetch_string_ascii(d, dd[16], ser, sizeof(ser));

    if (d->vid == 0x0bdau && d->pid == 0x8189u) {
        /* Reserve onboard Realtek RTL8187B Wi-Fi cleanly for M4.3 NDIS driver */
        d->driver_role = 5u;
        if (!d->product[0])
            usb_mem_copy(d->product, "Realtek RTL8187B WLAN (M4.3)", 29u);
    } else if (d->vid == 0x0403u && d->pid == 0x6001u &&
               ser[0] == 'Y' && ser[1] == 'L' && ser[2] == '8' && ser[3] == '1' &&
               ser[4] == '8' && ser[5] == '7' && ser[6] == 'S' && ser[7] == 'I' && ser[8] == 'M') {
        /* QEMU Virtual RTL8187B 802.11 AP bridge pipe (-device usb-serial,serial=YL8187SIM) */
        d->driver_role = 5u;
        usb_mem_copy(d->product, "QEMU Virtual RTL8187B WLAN", 27u);
    } else if (d->dev_class == 0x09u || (d->num_ifcs > 0u && d->ifcs[0].ifc_class == 0x09u)) {
        /* External 1-level USB Hub */
        UCHAR hd[12];
        usb_mem_zero(hd, sizeof(hd));
        if (usb_hc_control_msg(d, 0xA0u, USB_REQ_GET_DESCRIPTOR,
                               (USHORT)(USB_DT_HUB << 8), 0u, hd, 9u, &act) == STATUS_SUCCESS && act >= 3u) {
            d->driver_role = 1u;
            d->hub_nports = (hd[2] > 7u) ? 7u : hd[2];
            for (UCHAR p = 1u; p <= d->hub_nports; ++p)
                usb_hc_control_msg(d, 0x23u, USB_REQ_SET_FEATURE, 8u /* PORT_POWER */, p, 0, 0u, 0);
            usb_delay_ms(50u);
        }
        if (!d->product[0])
            usb_mem_copy(d->product, "USB Hub", 8u);
    } else {
        usb_hid_on_device_attach(free_idx);
        usb_msc_on_device_attach(free_idx);
    }

    return free_idx + 1u;
}

static void usb_poll_external_hub(ULONG hub_idx)
{
    USB_DEV *hub = &g_usb.devs[hub_idx];
    if (!hub->active || hub->driver_role != 1u || hub->parent_dev != 0u)
        return;
    USB_HC *hc = &g_usb.hcs[hub->hc_idx];

    for (UCHAR p = 1u; p <= hub->hub_nports; ++p) {
        UCHAR pst[4] = {0, 0, 0, 0};
        ULONG act = 0u;
        if (usb_hc_control_msg(hub, 0xA3u, USB_REQ_GET_STATUS, 0u, p, pst, 4u, &act) != STATUS_SUCCESS || act < 4u)
            continue;
        USHORT wSt = (USHORT)(pst[0] | ((USHORT)pst[1] << 8));
        USHORT wCh = (USHORT)(pst[2] | ((USHORT)pst[3] << 8));

        if (wCh & 0x0001u)
            usb_hc_control_msg(hub, 0x23u, USB_REQ_CLEAR_FEATURE, 16u /* C_PORT_CONNECTION */, p, 0, 0u, 0);
        if (wCh & 0x0002u)
            usb_hc_control_msg(hub, 0x23u, USB_REQ_CLEAR_FEATURE, 17u /* C_PORT_ENABLE */, p, 0, 0u, 0);

        if (!(wSt & 0x0001u)) {
            if (hub->hub_child_dev[p]) {
                usb_detach_device(hub->hub_child_dev[p] - 1u);
                hub->hub_child_dev[p] = 0u;
            }
            continue;
        }

        if (!hub->hub_child_dev[p]) {
            usb_delay_ms(40u);
            usb_hc_control_msg(hub, 0x23u, USB_REQ_SET_FEATURE, 4u /* PORT_RESET */, p, 0, 0u, 0);
            usb_delay_ms(55u);
            usb_hc_control_msg(hub, 0x23u, USB_REQ_CLEAR_FEATURE, 20u /* C_PORT_RESET */, p, 0, 0u, 0);
            if (usb_hc_control_msg(hub, 0xA3u, USB_REQ_GET_STATUS, 0u, p, pst, 4u, &act) == STATUS_SUCCESS) {
                wSt = (USHORT)(pst[0] | ((USHORT)pst[1] << 8));
                if (wSt & 0x0002u) {
                    UCHAR spd = (wSt & 0x0400u) ? USB_SPEED_HIGH :
                                ((wSt & 0x0200u) ? USB_SPEED_LOW : USB_SPEED_FULL);
                    hub->hub_child_dev[p] = usb_enumerate_port_device(hc, hub->root_port, hub_idx + 1u, p, spd);
                }
            }
        }
    }
}

static void usb_poll_root_hubs(void)
{
    usb_lock_wait(&g_usb.enum_lock);

    for (ULONG h = 0u; h < g_usb.hc_count; ++h) {
        USB_HC *hc = &g_usb.hcs[h];
        if (!hc->present || !hc->operational)
            continue;

        for (ULONG p = 0u; p < hc->num_ports; ++p) {
            if (hc->type == HC_TYPE_EHCI) {
                volatile UCHAR *op = hc->op_base;
                ULONG psc = hc_read32(op, EHCI_PORTSC(p));
                if (psc == 0xffffffffu) continue;
                if (psc & EHCI_PORT_RWC)
                    hc_write32(op, EHCI_PORTSC(p), (psc & ~EHCI_PORT_RWC) | (psc & EHCI_PORT_RWC));

                if (psc & EHCI_PORT_OWNER) {
                    if (!(psc & EHCI_PORT_CCS))
                        hc->port_handoff[p] = 0u;
                    continue;
                }

                if (!(psc & EHCI_PORT_CCS)) {
                    hc->port_handoff[p] = 0u;
                    if (hc->port_dev_idx[p]) {
                        usb_detach_device(hc->port_dev_idx[p] - 1u);
                        hc->port_dev_idx[p] = 0u;
                    }
                    continue;
                }

                if (!hc->port_dev_idx[p] && !hc->port_handoff[p]) {
                    /* Low-speed K-state? Hand off immediately to Companion OHCI */
                    if ((psc & EHCI_PORT_LS_MASK) == EHCI_PORT_LS_KSTATE) {
                        hc_write32(op, EHCI_PORTSC(p), (psc & ~EHCI_PORT_RWC) | EHCI_PORT_OWNER);
                        hc->port_handoff[p] = 1u;
                        continue;
                    }
                    /* Issue EHCI port reset (50 ms) */
                    usb_delay_ms(30u);
                    psc = hc_read32(op, EHCI_PORTSC(p)) & ~(EHCI_PORT_RWC | EHCI_PORT_PE);
                    hc_write32(op, EHCI_PORTSC(p), psc | EHCI_PORT_RESET);
                    usb_delay_ms(55u);
                    psc = hc_read32(op, EHCI_PORTSC(p)) & ~(EHCI_PORT_RWC | EHCI_PORT_RESET);
                    hc_write32(op, EHCI_PORTSC(p), psc);
                    usb_delay_ms(15u);

                    psc = hc_read32(op, EHCI_PORTSC(p));
                    if (psc & EHCI_PORT_RWC)
                        hc_write32(op, EHCI_PORTSC(p), (psc & ~EHCI_PORT_RWC) | (psc & EHCI_PORT_RWC));

                    if (!(psc & EHCI_PORT_CCS))
                        continue;
                    if (!(psc & EHCI_PORT_PE)) {
                        /* Full-speed USB 1.1 device: hand off to Companion OHCI */
                        hc_write32(op, EHCI_PORTSC(p), (psc & ~EHCI_PORT_RWC) | EHCI_PORT_OWNER);
                        hc->port_handoff[p] = 1u;
                        continue;
                    }
                    hc->port_dev_idx[p] = usb_enumerate_port_device(hc, p + 1u, 0u, 0u, USB_SPEED_HIGH);
                }
            } else {
                volatile UCHAR *r = hc->mmio;
                ULONG psc = hc_read32(r, OHCI_RHPORTSTATUS(p));
                if (psc == 0xffffffffu) continue;
                if (psc & (OHCI_RH_CSC | OHCI_RH_PESC | OHCI_RH_PRSC))
                    hc_write32(r, OHCI_RHPORTSTATUS(p), psc & (OHCI_RH_CSC | OHCI_RH_PESC | OHCI_RH_PRSC));

                if (!(psc & OHCI_RH_CCS)) {
                    if (hc->port_dev_idx[p]) {
                        usb_detach_device(hc->port_dev_idx[p] - 1u);
                        hc->port_dev_idx[p] = 0u;
                    }
                    continue;
                }

                if (!hc->port_dev_idx[p]) {
                    usb_delay_ms(30u);
                    hc_write32(r, OHCI_RHPORTSTATUS(p), OHCI_RH_PRS);
                    for (ULONG w = 0u; w < 30u; ++w) {
                        usb_delay_ms(5u);
                        psc = hc_read32(r, OHCI_RHPORTSTATUS(p));
                        if (!(psc & OHCI_RH_PRS))
                            break;
                    }
                    hc_write32(r, OHCI_RHPORTSTATUS(p), OHCI_RH_PRSC | OHCI_RH_PES);
                    usb_delay_ms(15u);
                    psc = hc_read32(r, OHCI_RHPORTSTATUS(p));
                    if ((psc & OHCI_RH_CCS) && (psc & OHCI_RH_PES)) {
                        UCHAR spd = (psc & OHCI_RH_LSDA) ? USB_SPEED_LOW : USB_SPEED_FULL;
                        hc->port_dev_idx[p] = usb_enumerate_port_device(hc, p + 1u, 0u, 0u, spd);
                    }
                }
            }
        }
    }

    for (ULONG i = 0u; i < USB8089_MAX_DEVS; ++i) {
        if (g_usb.devs[i].active && g_usb.devs[i].driver_role == 1u)
            usb_poll_external_hub(i);
    }

    usb_lock_release(&g_usb.enum_lock);
}

static ULONG usb_cfg_read_u32(ULONG dev_n, ULONG fn, ULONG slot, ULONG off)
{
    if (dev_n == 14u) {
        if ((fn == 4u || fn == 5u) && USB_M0_DIAG->magic == M0_DIAG_MAGIC_VAL &&
            USB_M0_DIAG->cs5536_valid[fn - 4u] && off + 4u <= 64u) {
            const UCHAR *p = &USB_M0_DIAG->cs5536_cfg[fn - 4u][off];
            return (ULONG)p[0] | ((ULONG)p[1] << 8) | ((ULONG)p[2] << 16) | ((ULONG)p[3] << 24);
        }
        return 0xffffffffu;
    }
    ULONG v = 0xffffffffu;
    if (HalGetBusDataByOffset(4u, 0u, slot, &v, off, 4u) != 4u)
        return 0xffffffffu;
    return v;
}

/* Discover & Initialize all PCI EHCI (first) and OHCI (second) controllers */
static void usb_hcd_discover_all(void)
{
    g_usb.bonito_dma_base = (*(const volatile ULONG *)(uintptr_t)0xbfe00010u) & 0xfffffff0u;
    ULONG fallback_mmio = 0x05100000u;

    /* Pass 0 = EHCI (0x0C0320), Pass 1 = OHCI (0x0C0310) */
    for (ULONG pass = 0u; pass < 2u; ++pass) {
        ULONG want_class = (pass == 0u) ? 0x000c0320u : 0x000c0310u;
        ULONG hc_type    = (pass == 0u) ? HC_TYPE_EHCI : HC_TYPE_OHCI;

        for (ULONG dev_n = 0u; dev_n <= 20u && g_usb.hc_count < USB8089_MAX_HCS; ++dev_n) {
            for (ULONG fn = 0u; fn < 8u && g_usb.hc_count < USB8089_MAX_HCS; ++fn) {
                if (dev_n == 14u && fn != 4u && fn != 5u)
                    continue;
                ULONG slot = dev_n | (fn << 5);
                ULONG vid_did = usb_cfg_read_u32(dev_n, fn, slot, 0x00u);
                if ((vid_did & 0xffffu) == 0xffffu || vid_did == 0u) {
                    if (fn == 0u && dev_n != 14u)
                        break;
                    continue;
                }

                ULONG class_rev = usb_cfg_read_u32(dev_n, fn, slot, 0x08u);
                if ((class_rev >> 8) == want_class) {
                    ULONG bar0 = usb_cfg_read_u32(dev_n, fn, slot, 0x10u);
                    if (!(bar0 & 1u)) {
                        if ((bar0 & ~0xfffu) == 0u && dev_n != 14u) {
                            bar0 = fallback_mmio;
                            fallback_mmio += 0x10000u;
                            HalSetBusDataByOffset(4u, 0u, slot, &bar0, 0x10u, 4u);
                            bar0 = usb_cfg_read_u32(dev_n, fn, slot, 0x10u);
                        }
                        ULONG mem_addr = bar0 & ~0xfffu;
                        if (mem_addr != 0u) {
                            if (dev_n != 14u) {
                                USHORT cmd = 0u;
                                HalGetBusDataByOffset(4u, 0u, slot, &cmd, 0x04u, 2u);
                                cmd |= 0x0006u; /* Memory + Bus Master */
                                HalSetBusDataByOffset(4u, 0u, slot, &cmd, 0x04u, 2u);
                            }

                            PHYSICAL_ADDRESS bus_a = { mem_addr, 0 };
                            PHYSICAL_ADDRESS phys_a = { 0, 0 };
                            ULONG space = 0u;
                            if (HalTranslateBusAddress(5u, 0u, bus_a, &space, &phys_a)) {
                                volatile UCHAR *mmio = (volatile UCHAR *)MmMapIoSpace(phys_a, 0x1000u, 0u);
                                PHYSICAL_ADDRESS max_dma = { 0x0fffffffu, 0 };
                                PVOID dma_va = mmio ? MmAllocateContiguousMemory(HC_DMA_BYTES, max_dma) : 0;
                                if (mmio && dma_va) {
                                    USB_HC *hc = &g_usb.hcs[g_usb.hc_count];
                                    usb_mem_zero(hc, sizeof(*hc));
                                    hc->index      = g_usb.hc_count;
                                    hc->type       = hc_type;
                                    hc->pci_slot   = slot;
                                    hc->vendor_dev = vid_did;
                                    hc->bar0_raw   = mem_addr;
                                    hc->mmio       = mmio;
                                    hc->mmio_size  = 0x1000u;
                                    hc->dma_va     = dma_va;
                                    PHYSICAL_ADDRESS dp = MmGetPhysicalAddress(dma_va);
                                    usb_flush_kseg0_range(dp.LowPart, HC_DMA_BYTES);
                                    hc->dma_kseg1  = (UCHAR *)(uintptr_t)(0xa0000000u | dp.LowPart);
                                    hc->dma_bus    = dp.LowPart | g_usb.bonito_dma_base;

                                    /* Determine IRQ level: CS5536=11, Slot 9 (NEC/QEMU)=bonito_irq 39 */
                                    UCHAR iline = (UCHAR)(usb_cfg_read_u32(dev_n, fn, slot, 0x3cu) & 0xffu);
                                    if (dev_n == 14u)
                                        hc->irq_level = 11u;
                                    else if (dev_n == 9u)
                                        hc->irq_level = 39u;
                                    else if (iline != 0u && iline != 0xffu)
                                        hc->irq_level = iline;
                                    else if (dev_n >= 6u && dev_n <= 10u)
                                        hc->irq_level = 32u + (dev_n - 2u);

                                    KeInitializeEvent(&hc->xfer_lock, 1u /* SynchronizationEvent */, TRUE);
                                    KeInitializeEvent(&hc->done_event, 0u /* NotificationEvent */, FALSE);

                                    BOOLEAN ok = (hc_type == HC_TYPE_EHCI)
                                        ? usb_ehci_init_hw(hc)
                                        : usb_ohci_init_hw(hc);
                                    if (ok) {
                                        hc->present = 1u;
                                        g_usb.hc_count++;
                                    } else {
                                        MmFreeContiguousMemory(dma_va);
                                        MmUnmapIoSpace((PVOID)mmio, 0x1000u);
                                    }
                                } else {
                                    if (dma_va) MmFreeContiguousMemory(dma_va);
                                    if (mmio)   MmUnmapIoSpace((PVOID)mmio, 0x1000u);
                                }
                            }
                        }
                    }
                }

                if (fn == 0u && dev_n != 14u) {
                    UCHAR hdr_type = (UCHAR)((usb_cfg_read_u32(dev_n, fn, slot, 0x0cu) >> 16) & 0xffu);
                    if (!(hdr_type & 0x80u))
                        break;
                }
            }
        }
    }

    /* Register shared interrupts FIRST while all HCs still have USBINTR/INTRENABLE masked! */
    for (ULONG i = 0u; i < g_usb.hc_count; ++i) {
        ULONG lvl = g_usb.hcs[i].irq_level;
        if (!lvl) continue;
        ULONG already = 0u;
        for (ULONG b = 0u; b < g_usb.irq_bind_count; ++b) {
            if (g_usb.irq_binds[b].irq_level == lvl) { already = 1u; break; }
        }
        if (already || g_usb.irq_bind_count >= 4u)
            continue;

        UCHAR irql = 0u;
        ULONG aff = 0u;
        ULONG iface = (lvl < 16u) ? 1u : 5u;
        ULONG vec = HalGetInterruptVector(iface, 0u, lvl, lvl, &irql, &aff);
        if (vec) {
            PVOID iobj = 0;
            if (IoConnectInterrupt(&iobj, (PVOID)Usb8089Isr, (PVOID)(uintptr_t)lvl,
                                   0, vec, irql, irql, 0u /* LevelSensitive */,
                                   TRUE /* ShareVector */, aff, FALSE) == STATUS_SUCCESS) {
                g_usb.irq_binds[g_usb.irq_bind_count].irq_level = lvl;
                g_usb.irq_binds[g_usb.irq_bind_count].irq_obj   = iobj;
                g_usb.irq_bind_count++;
            }
        }
    }

    /* Now unmask HC interrupts cleanly after Bonito/8259 vectors are connected */
    for (ULONG i = 0u; i < g_usb.hc_count; ++i)
        usb_hc_enable_irqs(&g_usb.hcs[i]);
}

/* Live toggle between Auto (EHCI+OHCI) and Force-OHCI compatibility mode */
static void usb_hcd_set_mode(ULONG force_ohci)
{
    usb_lock_wait(&g_usb.enum_lock);
    if (g_usb.force_ohci != force_ohci) {
        g_usb.force_ohci = force_ohci;
        /* 1. Detach devices & cancel async/HID pipes while HCs are still operational */
        for (ULONG i = 0u; i < USB8089_MAX_DEVS; ++i)
            usb_detach_device(i);

        /* 2. Acquire every present HC's xfer_lock in index order to drain synchronous I/O */
        for (ULONG h = 0u; h < g_usb.hc_count; ++h) {
            if (g_usb.hcs[h].present)
                usb_lock_wait(&g_usb.hcs[h].xfer_lock);
        }

        /* 3. Quiesce hardware DMA first; ONLY reset descriptors/re-init if halt is proven */
        BOOLEAN hc_halted[USB8089_MAX_HCS];
        for (ULONG h = 0u; h < g_usb.hc_count; ++h) {
            USB_HC *hc = &g_usb.hcs[h];
            hc_halted[h] = FALSE;
            if (!hc->present) continue;

            UCHAR oirql = 0u;
            KeAcquireSpinLock(&g_usb.async_lock, &oirql);
            hc->operational = 0u;
            KeReleaseSpinLock(&g_usb.async_lock, oirql);

            hc_halted[h] = usb_hc_quiesce_hw(hc, FALSE);
            if (hc_halted[h]) {
                g_usb.set_mode_quiesce_count++;
                KeAcquireSpinLock(&g_usb.async_lock, &oirql);
                for (ULONG s = 0u; s < HC_MAX_ASYNC_PIPES; ++s)
                    hc->async_pipes[s].in_use = USB_PIPE_FREE;
                hc->iaa_armed = 0u;
                hc->async_iaa_acked_gen = hc->async_reclaim_gen;
                KeReleaseSpinLock(&g_usb.async_lock, oirql);
                for (ULONG p = 0u; p < 8u; ++p) {
                    hc->port_dev_idx[p] = 0u;
                    hc->port_handoff[p] = 0u;
                }
            } else {
                hc->dma_pinned = 1u;
                g_usb.dma_pinned_count++;
            }
        }

        for (ULONG h = 0u; h < g_usb.hc_count; ++h) {
            USB_HC *hc = &g_usb.hcs[h];
            if (hc->present && hc_halted[h] && hc->type == HC_TYPE_EHCI)
                usb_ehci_init_hw(hc);
        }
        for (ULONG h = 0u; h < g_usb.hc_count; ++h) {
            USB_HC *hc = &g_usb.hcs[h];
            if (hc->present && hc_halted[h] && hc->type == HC_TYPE_OHCI)
                usb_ohci_init_hw(hc);
        }
        for (ULONG h = 0u; h < g_usb.hc_count; ++h) {
            if (hc_halted[h])
                usb_hc_enable_irqs(&g_usb.hcs[h]);
        }

        for (ULONG h = g_usb.hc_count; h > 0u; --h) {
            if (g_usb.hcs[h - 1u].present)
                usb_lock_release(&g_usb.hcs[h - 1u].xfer_lock);
        }
    }
    usb_lock_release(&g_usb.enum_lock);
    KeSetEvent(&g_usb.rescan_event, IO_NO_INCREMENT, FALSE);
}

#endif /* USB8089_HCD_H */

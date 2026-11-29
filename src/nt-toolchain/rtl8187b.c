/* RTL8187B.SYS — Native NDIS 3.0 + IEEE 802.11b/g + WPA2-PSK (AES-CCMP) / WEP Driver
 * Target: Lemote Yeeloong 8089B Onboard Realtek RTL8187B (USB 0bda:8189 + KB3310B EC 0xF4FA)
 *         and QEMU Testbench (usb-serial YL8187SIM Virtual 802.11i AP Pipe).
 *
 * Architecture:
 *   - Presents a standard NDIS 3.0 802.3 Ethernet Miniport to NT 3.51 TCPIP.SYS / NetBT.
 *   - Coexists side-by-side with wired RTL8139.SYS and exposes \\.\RTL8187B to WIFICTL.EXE.
 *   - Zero crypto or synchronous USB transfers at DISPATCH_LEVEL: all 802.11 scanning,
 *     Auth/Assoc, 4-Way EAPOL Handshake, AES-128-CCMP/WEP/TKIP, and USB EP0/TX run on
 *     Rtl8187WorkerThread at PASSIVE_LEVEL; NDIS RX indications run inside NdisSetTimer DPC.
 */
#include "rtl8187b_hw.h"

/* ============================================================================
 * NT / NDIS 3.0 Kernel ABI Declarations
 * ============================================================================ */
#define NDIS_STATUS_SUCCESS             0x00000000u
#define NDIS_STATUS_FAILURE             0xC0000001u
#define NDIS_STATUS_INVALID_LENGTH      0xC0010014u
#define NDIS_STATUS_BUFFER_TOO_SHORT    0xC0010016u
#define NDIS_STATUS_INVALID_OID         0xC0010017u
#define NDIS_STATUS_UNSUPPORTED_MEDIA   0xC0010019u
#define NDIS_STATUS_RESOURCES           0xC000009Au

#define NdisMedium802_3                 0u
#define NdisInterfacePci                5u

#define FILE_DEVICE_UNKNOWN             0x00000022u
#define DO_BUFFERED_IO                  0x00000004u
#define IO_NO_INCREMENT                 0
#define IRP_MJ_CREATE                   0u
#define IRP_MJ_CLOSE                    2u
#define IRP_MJ_DEVICE_CONTROL           14u

#define RTL_REGISTRY_ABSOLUTE           0u
#define REG_BINARY                      3u
#define REG_DWORD                       4u

typedef struct {
    USHORT Length;
    USHORT MaximumLength;
    WCHAR *Buffer;
} UNICODE_STRING;

typedef struct {
    ULONG           Length;
    HANDLE          RootDirectory;
    UNICODE_STRING *ObjectName;
    ULONG           Attributes;
    PVOID           SecurityDescriptor;
    PVOID           SecurityQualityOfService;
} OBJECT_ATTRIBUTES;

typedef struct { ULONG Opaque[4]; } KEVENT;
typedef struct { ULONG Reserved[24]; } NDIS_MINIPORT_TIMER;

typedef struct {
    UCHAR  MajorNdisVersion;
    UCHAR  MinorNdisVersion;
    USHORT Reserved;
    UINT   Reserved2;
    PVOID  CheckForHangHandler;
    PVOID  DisableInterruptHandler;
    PVOID  EnableInterruptHandler;
    PVOID  HaltHandler;
    PVOID  HandleInterruptHandler;
    PVOID  InitializeHandler;
    PVOID  ISRHandler;
    PVOID  QueryInformationHandler;
    PVOID  ReconfigureHandler;
    PVOID  ResetHandler;
    PVOID  SendHandler;
    PVOID  SetInformationHandler;
    PVOID  TransferDataHandler;
} NDIS30_MINIPORT_CHARACTERISTICS;

typedef struct _NDIS_BUFFER {
    struct _NDIS_BUFFER *Next;
    USHORT Size;
    USHORT MdlFlags;
    PVOID  Process;
    PVOID  MappedSystemVa;
    PVOID  StartVa;
    ULONG  ByteCount;
    ULONG  ByteOffset;
} NDIS_BUFFER;

typedef struct {
    UINT         PhysicalCount;
    UINT         TotalLength;
    NDIS_BUFFER *Head;
    NDIS_BUFFER *Tail;
} NDIS_PACKET;

typedef NTSTATUS (*DRIVER_DISPATCH_FN)(PVOID dev_obj, PVOID irp);

extern void NdisInitializeWrapper(NDIS_HANDLE *WrapperHandle, PVOID SystemSpecific1,
                                  PVOID SystemSpecific2, PVOID SystemSpecific3);
extern void NdisTerminateWrapper(NDIS_HANDLE WrapperHandle, PVOID SystemSpecific);
extern NDIS_STATUS NdisMRegisterMiniport(NDIS_HANDLE WrapperHandle,
                                         NDIS30_MINIPORT_CHARACTERISTICS *Chars, UINT Length);
extern void NdisMSetAttributes(NDIS_HANDLE MiniportAdapterHandle, NDIS_HANDLE MiniportAdapterContext,
                               BOOLEAN BusMaster, UINT AdapterType);
extern void NdisMInitializeTimer(NDIS_MINIPORT_TIMER *Timer, NDIS_HANDLE MiniportAdapterHandle,
                                 PVOID TimerFunction, PVOID FunctionContext);
extern void NdisSetTimer(NDIS_MINIPORT_TIMER *Timer, UINT MillisecondsToDelay);
extern void NdisMCancelTimer(NDIS_MINIPORT_TIMER *Timer, BOOLEAN *TimerCancelled);
extern void NdisQueryBuffer(NDIS_BUFFER *Buffer, PVOID *VirtualAddress, UINT *Length);
extern void EthFilterDprIndicateReceive(PVOID Filter, NDIS_HANDLE MacReceiveContext,
                                        PVOID Address, PVOID HeaderBuffer, UINT HeaderBufferSize,
                                        PVOID LookaheadBuffer, UINT LookaheadBufferSize,
                                        UINT PacketSize);
extern void EthFilterDprIndicateReceiveComplete(PVOID Filter);

extern NTSTATUS IoCreateDevice(PVOID DriverObject, ULONG DeviceExtensionSize,
                               UNICODE_STRING *DeviceName, ULONG DeviceType,
                               ULONG DeviceCharacteristics, BOOLEAN Exclusive,
                               PVOID *DeviceObject);
extern void     IoDeleteDevice(PVOID DeviceObject);
extern NTSTATUS IoCreateSymbolicLink(UNICODE_STRING *SymLink, UNICODE_STRING *DeviceName);
extern NTSTATUS IoDeleteSymbolicLink(UNICODE_STRING *SymLink);
extern void     IofCompleteRequest(PVOID Irp, char PriorityBoost);

extern void     KeInitializeSpinLock(KSPIN_LOCK *SpinLock);
extern void     KeAcquireSpinLock(KSPIN_LOCK *SpinLock, UCHAR *OldIrql);
extern void     KeReleaseSpinLock(KSPIN_LOCK *SpinLock, UCHAR NewIrql);
extern void     KeInitializeEvent(KEVENT *Event, ULONG Type, BOOLEAN State);
extern LONG     KeSetEvent(KEVENT *Event, LONG Increment, BOOLEAN Wait);
extern void     KeClearEvent(KEVENT *Event);
extern NTSTATUS KeWaitForSingleObject(PVOID Object, ULONG WaitReason, char WaitMode,
                                      BOOLEAN Alertable, LARGE_INTEGER *Timeout);
extern void     KeQuerySystemTime(LARGE_INTEGER *CurrentTime);
extern void     KeQueryTickCount(LARGE_INTEGER *TickCount);

extern NTSTATUS PsCreateSystemThread(HANDLE *ThreadHandle, ULONG DesiredAccess,
                                     PVOID ObjectAttributes, HANDLE ProcessHandle,
                                     PVOID ClientId, PVOID StartRoutine, PVOID StartContext);
extern NTSTATUS PsTerminateSystemThread(NTSTATUS ExitStatus);
extern NTSTATUS ObReferenceObjectByHandle(HANDLE Handle, ULONG DesiredAccess, PVOID ObjectType,
                                          char AccessMode, PVOID *Object, PVOID HandleInformation);
extern void     ObDereferenceObject(PVOID Object);

extern NTSTATUS ZwOpenKey(HANDLE *KeyHandle, ULONG DesiredAccess, OBJECT_ATTRIBUTES *ObjectAttributes);
extern NTSTATUS ZwQueryValueKey(HANDLE KeyHandle, UNICODE_STRING *ValueName,
                                ULONG KeyValueInformationClass, PVOID KeyValueInformation,
                                ULONG Length, ULONG *ResultLength);
extern NTSTATUS ZwClose(HANDLE Handle);
extern NTSTATUS RtlCreateRegistryKey(ULONG RelativeTo, const WCHAR *Path);
extern NTSTATUS RtlWriteRegistryValue(ULONG RelativeTo, const WCHAR *Path, const WCHAR *ValueName,
                                      ULONG ValueType, PVOID ValueData, ULONG ValueLength);

/* ============================================================================
 * Shared WIFICTL.EXE Control ABI (\\.\RTL8187B)
 * ============================================================================ */
#define IOCTL_WIFI_GET_STATUS           0x80002500u
#define IOCTL_WIFI_SCAN                 0x80002504u
#define IOCTL_WIFI_CONNECT              0x80002508u
#define IOCTL_WIFI_DISCONNECT           0x8000250Cu
#define IOCTL_WIFI_RF_CTRL              0x80002510u
#define IOCTL_WIFI_PROFILE              0x80002514u

#define WIFI_STATE_DISCONNECTED         0u
#define WIFI_STATE_SCANNING             1u
#define WIFI_STATE_AUTHENTICATING       2u
#define WIFI_STATE_ASSOCIATING          3u
#define WIFI_STATE_4WAY_HS              4u
#define WIFI_STATE_CONNECTED            5u

#define WIFI_SEC_OPEN                   0u
#define WIFI_SEC_WEP                    1u
#define WIFI_SEC_WPA2_PSK               2u
#define WIFI_SEC_AUTO                   0xffu

#define WIFI_CIPHER_NONE                0u
#define WIFI_CIPHER_WEP                 1u
#define WIFI_CIPHER_TKIP                2u
#define WIFI_CIPHER_CCMP                4u

#define WIFI_MAX_BSS                    24u

typedef struct {
    ULONG   version;
    ULONG   usb_present;
    ULONG   is_sim;
    ULONG   ec_present;
    ULONG   rf_on;
    ULONG   state;
    ULONG   sec_mode;
    ULONG   group_cipher;
    ULONG   cur_channel;
    LONG    rssi_dbm;
    ULONG   eapol_step;
    ULONG   last_reason;
    ULONG   saved_valid;
    UCHAR   mac[6];
    UCHAR   bssid[6];
    char    ssid[36];
    ULONG   tx_pkts;
    ULONG   rx_pkts;
    ULONG   tx_err;
    ULONG   rx_err;
    ULONG   rx_beacons;
    ULONG   rx_decrypt_err;
} WIFI_STATUS_OUT;

typedef struct {
    ULONG   valid;
    ULONG   channel;
    ULONG   sec_mode;
    ULONG   group_cipher;
    LONG    rssi_dbm;
    USHORT  capab;
    UCHAR   has_erp;
    UCHAR   pad0;
    UCHAR   bssid[6];
    UCHAR   pad1[2];
    char    ssid[36];
} WIFI_BSS_INFO;

typedef struct {
    char    ssid[36];
    UCHAR   bssid_hint[6];
    UCHAR   sec_mode;      /* WIFI_SEC_AUTO(0xff), OPEN(0), WEP(1), WPA2_PSK(2) */
    UCHAR   wep_key_idx;   /* 0..3 */
    ULONG   key_len;       /* 0=Open, 5/13=WEP, 32=WPA2 PMK */
    UCHAR   key[32];
} WIFI_CONNECT_REQ;

typedef struct {
    ULONG   magic;         /* 0x57465031 ('WFP1') */
    ULONG   auto_connect;
    UCHAR   sec_mode;
    UCHAR   wep_key_idx;
    USHORT  pad0;
    ULONG   key_len;
    char    ssid[36];
    UCHAR   key[32];
} WIFI_SAVED_PROFILE;

#define WIFI_PROFILE_MAGIC              0x57465031u

/* ============================================================================
 * Internal Ring Buffers & Driver State
 * ============================================================================ */
#define RX_RAW_SLOTS                    12u
#define RX_RAW_MAX                      2560u
#define RX_ETH_SLOTS                    16u
#define TX_ETH_SLOTS                    16u
#define ETH_FRAME_MAX                   1520u

typedef struct {
    ULONG len;
    UCHAR data[RX_RAW_MAX];
} RX_RAW_ITEM;

typedef struct {
    ULONG len;
    UCHAR data[ETH_FRAME_MAX];
} ETH_FRAME_ITEM;

typedef struct {
    u8  valid;
    u16 hi;
    u32 lo;
} WIFI_RX_PN;

typedef struct {
    NDIS_HANDLE         miniport_handle;
    PVOID               driver_obj;
    PVOID               ctl_dev_obj;
    DRIVER_DISPATCH_FN  orig_create;
    DRIVER_DISPATCH_FN  orig_close;
    DRIVER_DISPATCH_FN  orig_ioctl;

    volatile UCHAR     *ec_io;
    PVOID               worker_thread_obj;
    u8                  ec_present;
    u8                  rf_on;
    u8                  hw_started;
    u8                  stop_worker;

    R8187_HW            hw;

    KSPIN_LOCK          ring_lock;
    KEVENT              work_event;
    KEVENT              scan_done_event;
    NDIS_MINIPORT_TIMER rx_timer;
    u8                  rx_timer_armed;
    u8                  rx_urb_armed;
    u8                  st_urb_armed;
    u8                  scan_req_pending;
    u8                  disc_req_pending;
    u8                  conn_req_pending;
    WIFI_CONNECT_REQ    pending_conn;

    /* Active / Target Connection & Crypto State */
    u32                 state;
    u32                 state_ticks;
    u32                 state_retries;
    u32                 last_reason;
    u32                 eapol_step;
    LONG                rssi_dbm;
    WIFI_CONNECT_REQ    active_prof;
    u8                  has_active_prof;
    u8                  saved_valid;
    u8                  target_chan;
    u8                  target_sec;
    u8                  target_grp_cipher;
    u8                  target_has_erp;
    u8                  bssid[6];
    u8                  anonce[32];
    u8                  snonce[32];
    u8                  ptk[64];            /* Installed PTK: KCK[16] | KEK[16] | TK[16] | MIC[16] */
    u8                  tentative_anonce[32];
    u8                  tentative_snonce[32];
    u8                  tentative_ptk[64];  /* R11: Unconfirmed PTK from Msg 1/4 until Msg 3/4 MIC passes */
    u8                  has_tentative_ptk;
    u8                  eapol_replay_valid;
    u8                  eapol_last_replay[8];
    u8                  gtk[4][32];         /* Indexed by 2-bit 802.11 KeyID (0..3) */
    u8                  gtk_len[4];         /* Installed GTK byte length per slot */
    u8                  has_gtk_slot[4];
    u8                  gtk_idx;
    u8                  has_ptk;
    u8                  has_gtk;
    WIFI_RX_PN          rx_ucast_pn[17];    /* R10: 0..15 = QoS TID, 16 = non-QoS unicast PN */
    WIFI_RX_PN          rx_mcast_pn[4];     /* R10: 0..3 = Group KeyID CCMP PN / TKIP TSC */
    u16                 tx_seq;
    u16                 tx_pn_hi;
    u32                 tx_pn_lo;
    u32                 wep_iv;
    u32                 rng_state;

    /* Discovered BSS Table */
    WIFI_BSS_INFO       bss[WIFI_MAX_BSS];

    /* NDIS Statistics & State */
    ULONG               packet_filter;
    ULONG               lookahead;
    ULONG               tx_pkts;
    ULONG               rx_pkts;
    ULONG               tx_err;
    ULONG               rx_err;
    ULONG               rx_beacons;
    ULONG               rx_decrypt_err;
    UCHAR              *cur_rx_frame;
    ULONG               cur_rx_len;

    /* USB Async Buffers & QEMU YL8187SIM Stream Reassembly */
    UCHAR               rx_urb_buf[RX_RAW_MAX];
    UCHAR               st_urb_buf[16];
    UCHAR               sim_stream[4096];
    ULONG               sim_stream_len;
    UCHAR               tx_urb_buf[4096];

    /* Lock-protected SPSC/MPSC Rings */
    ULONG               rx_raw_head, rx_raw_tail;
    RX_RAW_ITEM         rx_raw_ring[RX_RAW_SLOTS];

    ULONG               rx_eth_head, rx_eth_tail;
    ETH_FRAME_ITEM      rx_eth_ring[RX_ETH_SLOTS];

    ULONG               tx_eth_head, tx_eth_tail;
    ETH_FRAME_ITEM      tx_eth_ring[TX_ETH_SLOTS];
} WIFI_ADAPTER;

static WIFI_ADAPTER g_w;

static const WCHAR g_ctl_dev_w[] = {
    '\\','D','e','v','i','c','e','\\','R','T','L','8','1','8','7','B',0
};
static const WCHAR g_ctl_sym_w[] = {
    '\\','D','o','s','D','e','v','i','c','e','s','\\','R','T','L','8','1','8','7','B',0
};
static const WCHAR g_reg_svc_abs_w[] = {
    '\\','R','e','g','i','s','t','r','y','\\','M','a','c','h','i','n','e','\\','S','y','s','t','e','m',
    '\\','C','u','r','r','e','n','t','C','o','n','t','r','o','l','S','e','t','\\','S','e','r','v','i','c','e','s',
    '\\','R','t','l','8','1','8','7','b','\\','P','a','r','a','m','e','t','e','r','s',0
};
static const WCHAR g_val_prof_w[] = { 'S','a','v','e','d','P','r','o','f','i','l','e',0 };
static const WCHAR g_val_rf_w[]   = { 'R','f','E','n','a','b','l','e',0 };

static void make_ustr(UNICODE_STRING *u, const WCHAR *w)
{
    USHORT n = 0u;
    while (w[n]) n++;
    u->Length        = (USHORT)(n * 2u);
    u->MaximumLength = (USHORT)((n + 1u) * 2u);
    u->Buffer        = (WCHAR *)w;
}

static u32 wifi_strlen(const char *s)
{
    u32 n = 0u;
    while (s[n] && n < 35u) n++;
    return n;
}

static int wifi_streq(const char *a, const char *b)
{
    for (u32 i = 0u; i < 36u; ++i) {
        if (a[i] != b[i]) return 0;
        if (a[i] == 0) return 1;
    }
    return 1;
}

static void wifi_generate_nonce(u8 out32[32])
{
    LARGE_INTEGER st = {0, 0}, tc = {0, 0};
    KeQuerySystemTime(&st);
    KeQueryTickCount(&tc);
    g_w.rng_state = g_w.rng_state * 1664525u + 1013904223u + st.LowPart + tc.LowPart;

    u8 seed[32];
    c_mem_copy(seed + 0u,  &st, 8u);
    c_mem_copy(seed + 8u,  &tc, 8u);
    c_mem_copy(seed + 16u, g_w.hw.mac, 6u);
    c_mem_copy(seed + 22u, g_w.bssid, 6u);
    c_mem_copy(seed + 28u, &g_w.rng_state, 4u);

    SHA1_CTX c;
    u8 d1[20], d2[20];
    sha1_init(&c); sha1_update(&c, seed, 32u); sha1_final(&c, d1);
    g_w.rng_state ^= 0x9e3779b9u;
    c_mem_copy(seed + 28u, &g_w.rng_state, 4u);
    sha1_init(&c); sha1_update(&c, d1, 20u); sha1_update(&c, seed, 32u); sha1_final(&c, d2);
    c_mem_copy(out32, d1, 20u);
    c_mem_copy(out32 + 20u, d2, 12u);
}

/* ============================================================================
 * Persistent Profile Load/Save in Services\Rtl8187b\Parameters
 * ============================================================================ */
static void wifi_load_registry_settings(void)
{
    UNICODE_STRING uk, uv;
    OBJECT_ATTRIBUTES oa;
    HANDLE hk = 0;

    make_ustr(&uk, g_reg_svc_abs_w);
    c_mem_zero(&oa, sizeof(oa));
    oa.Length     = sizeof(oa);
    oa.ObjectName = &uk;
    oa.Attributes = 0x40u; /* OBJ_CASE_INSENSITIVE */

    if (ZwOpenKey(&hk, 0x20019u /* KEY_READ */, &oa) != STATUS_SUCCESS || !hk)
        return;

    UCHAR kvbuf[16u + sizeof(WIFI_SAVED_PROFILE) + 16u];
    ULONG rlen = 0u;

    /* 1. RfEnable (KeyValuePartialInformation = 2: TitleIndex, Type, DataLength, Data[]) */
    make_ustr(&uv, g_val_rf_w);
    if (ZwQueryValueKey(hk, &uv, 2u, kvbuf, sizeof(kvbuf), &rlen) == STATUS_SUCCESS && rlen >= 16u) {
        ULONG type = *(ULONG *)(kvbuf + 4u);
        ULONG dlen = *(ULONG *)(kvbuf + 8u);
        if (type == REG_DWORD && dlen >= 4u)
            g_w.rf_on = (*(ULONG *)(kvbuf + 12u)) ? 1u : 0u;
    }

    /* 2. SavedProfile */
    make_ustr(&uv, g_val_prof_w);
    if (ZwQueryValueKey(hk, &uv, 2u, kvbuf, sizeof(kvbuf), &rlen) == STATUS_SUCCESS &&
        rlen >= 12u + sizeof(WIFI_SAVED_PROFILE)) {
        ULONG dlen = *(ULONG *)(kvbuf + 8u);
        if (dlen >= sizeof(WIFI_SAVED_PROFILE)) {
            WIFI_SAVED_PROFILE sp;
            c_mem_copy(&sp, kvbuf + 12u, sizeof(sp));
            if (sp.magic == WIFI_PROFILE_MAGIC && sp.auto_connect && sp.ssid[0]) {
                c_mem_zero(&g_w.pending_conn, sizeof(g_w.pending_conn));
                c_mem_copy(g_w.pending_conn.ssid, sp.ssid, 36u);
                g_w.pending_conn.sec_mode    = sp.sec_mode;
                g_w.pending_conn.wep_key_idx = sp.wep_key_idx;
                g_w.pending_conn.key_len     = sp.key_len;
                c_mem_copy(g_w.pending_conn.key, sp.key, 32u);
                g_w.saved_valid      = 1u;
                g_w.conn_req_pending = 1u;
            }
        }
    }

    ZwClose(hk);
}

static NTSTATUS wifi_save_profile_to_registry(u8 save_enable)
{
    RtlCreateRegistryKey(RTL_REGISTRY_ABSOLUTE, g_reg_svc_abs_w);
    WIFI_SAVED_PROFILE sp;
    c_mem_zero(&sp, sizeof(sp));
    sp.magic = WIFI_PROFILE_MAGIC;
    if (save_enable && g_w.has_active_prof && g_w.active_prof.ssid[0]) {
        sp.auto_connect = 1u;
        sp.sec_mode     = g_w.active_prof.sec_mode;
        sp.wep_key_idx  = g_w.active_prof.wep_key_idx;
        sp.key_len      = g_w.active_prof.key_len;
        c_mem_copy(sp.ssid, g_w.active_prof.ssid, 36u);
        c_mem_copy(sp.key,  g_w.active_prof.key,  32u);
        g_w.saved_valid = 1u;
    } else {
        sp.auto_connect = 0u;
        g_w.saved_valid = 0u;
    }
    return RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, g_reg_svc_abs_w,
                                 g_val_prof_w, REG_BINARY, &sp, sizeof(sp));
}

/* ============================================================================
 * USB Async RX & Status Callbacks (DISPATCH_LEVEL — Minimal Copy Only!)
 * ============================================================================ */
static void wifi_enqueue_raw_rx_locked(const UCHAR *pkt, ULONG len)
{
    if (len < 14u || len > RX_RAW_MAX) return;
    ULONG nxt = (g_w.rx_raw_head + 1u) % RX_RAW_SLOTS;
    if (nxt != g_w.rx_raw_tail) {
        g_w.rx_raw_ring[g_w.rx_raw_head].len = len;
        c_mem_copy(g_w.rx_raw_ring[g_w.rx_raw_head].data, pkt, len);
        g_w.rx_raw_head = nxt;
    }
}

static void Rtl8187RxUrbCb(PVOID ctx, NTSTATUS status, ULONG actual_len);

static void wifi_arm_rx_urb(void)
{
    if (!g_w.hw_started || !g_w.hw.usb_handle || !g_w.rf_on || g_w.stop_worker)
        return;
    UCHAR oirql = 0u;
    KeAcquireSpinLock(&g_w.ring_lock, &oirql);
    if (g_w.rx_urb_armed) {
        KeReleaseSpinLock(&g_w.ring_lock, oirql);
        return;
    }
    g_w.rx_urb_armed = 1u;
    KeReleaseSpinLock(&g_w.ring_lock, oirql);

    UCHAR ep   = g_w.hw.is_sim ? SIM_EP_RX : R8187B_EP_RX;
    ULONG rlen = g_w.hw.is_sim ? 512u      : 2500u;
    if (Usb8089SubmitAsyncBulk(g_w.hw.usb_handle, ep, g_w.rx_urb_buf, rlen,
                               Rtl8187RxUrbCb, 0) != STATUS_SUCCESS) {
        KeAcquireSpinLock(&g_w.ring_lock, &oirql);
        g_w.rx_urb_armed = 0u;
        KeReleaseSpinLock(&g_w.ring_lock, oirql);
    }
}

static void Rtl8187StatusUrbCb(PVOID ctx, NTSTATUS status, ULONG actual_len)
{
    (void)ctx; (void)actual_len;
    g_w.st_urb_armed = 0u;
    if (status == STATUS_SUCCESS && g_w.hw_started && !g_w.hw.is_sim &&
        g_w.hw.usb_handle && g_w.rf_on && !g_w.stop_worker) {
        g_w.st_urb_armed = 1u;
        if (Usb8089SubmitAsyncBulk(g_w.hw.usb_handle, R8187B_EP_STATUS,
                                   g_w.st_urb_buf, 8u, Rtl8187StatusUrbCb, 0) != STATUS_SUCCESS) {
            g_w.st_urb_armed = 0u;
        }
    }
}

static void Rtl8187RxUrbCb(PVOID ctx, NTSTATUS status, ULONG actual_len)
{
    (void)ctx;
    UCHAR oirql = 0u;
    ULONG queued_any = 0u;
    ULONG had_payload = 0u;

    KeAcquireSpinLock(&g_w.ring_lock, &oirql);
    g_w.rx_urb_armed = 0u;

    if (status == STATUS_SUCCESS && actual_len > 0u) {
        if (!g_w.hw.is_sim) {
            had_payload = 1u;
            if (actual_len >= sizeof(RTL8187B_RX_HDR) + 14u && actual_len <= RX_RAW_MAX) {
                wifi_enqueue_raw_rx_locked(g_w.rx_urb_buf, actual_len);
                queued_any = 1u;
            }
        } else {
            /* QEMU FTDI usb-serial prepends 2 modem-status bytes per 64-byte USB packet */
            for (ULONG i = 0u; i < actual_len; ++i) {
                if ((i & 63u) < 2u) continue;
                had_payload = 1u;
                if (g_w.sim_stream_len < sizeof(g_w.sim_stream))
                    g_w.sim_stream[g_w.sim_stream_len++] = g_w.rx_urb_buf[i];
            }
            /* Reassemble [0xA5, 0x5A, len_lo, len_hi, <RTL8187B URB payload>] frames */
            while (g_w.sim_stream_len >= 4u) {
                if (g_w.sim_stream[0] != 0xA5u || g_w.sim_stream[1] != 0x5Au) {
                    ULONG drop = 1u;
                    while (drop < g_w.sim_stream_len && g_w.sim_stream[drop] != 0xA5u)
                        drop++;
                    g_w.sim_stream_len -= drop;
                    c_mem_copy(g_w.sim_stream, g_w.sim_stream + drop, g_w.sim_stream_len);
                    continue;
                }
                ULONG flen = (ULONG)g_w.sim_stream[2] | ((ULONG)g_w.sim_stream[3] << 8);
                if (flen < sizeof(RTL8187B_RX_HDR) + 14u || flen > RX_RAW_MAX) {
                    g_w.sim_stream_len -= 2u;
                    c_mem_copy(g_w.sim_stream, g_w.sim_stream + 2u, g_w.sim_stream_len);
                    continue;
                }
                if (g_w.sim_stream_len < 4u + flen)
                    break;
                wifi_enqueue_raw_rx_locked(g_w.sim_stream + 4u, flen);
                queued_any = 1u;
                ULONG rem = g_w.sim_stream_len - (4u + flen);
                if (rem > 0u)
                    c_mem_copy(g_w.sim_stream, g_w.sim_stream + 4u + flen, rem);
                g_w.sim_stream_len = rem;
            }
        }
    }
    KeReleaseSpinLock(&g_w.ring_lock, oirql);

    if (queued_any)
        KeSetEvent(&g_w.work_event, IO_NO_INCREMENT, FALSE);

    /* Real 0bda:8189 NAKs EP 0x83 until air RX arrives -> re-arm immediately.
     * QEMU FTDI returns 2-byte status when idle -> re-arm immediately on burst, else via 10ms timer. */
    if (status == STATUS_SUCCESS && (!g_w.hw.is_sim || had_payload))
        wifi_arm_rx_urb();
}

/* ============================================================================
 * 802.11 Frame Transmission Helpers (PASSIVE_LEVEL Only)
 * ============================================================================ */
static NTSTATUS wifi_tx_mpdu(const u8 *mpdu, u32 mpdu_len, u8 is_mgmt, u8 rate_hw)
{
    if (!g_w.hw_started || !g_w.hw.usb_handle || !g_w.rf_on || mpdu_len > 2350u)
        return STATUS_DEVICE_NOT_CONNECTED;

    u32 urb_len = (u32)sizeof(RTL8187B_TX_HDR) + mpdu_len;
    UCHAR *dst = g_w.hw.is_sim ? (g_w.tx_urb_buf + 4u) : g_w.tx_urb_buf;

    RTL8187B_TX_HDR *txh = (RTL8187B_TX_HDR *)dst;
    c_mem_zero(txh, sizeof(*txh));
    txh->flags        = mpdu_len | R818X_TX_DESC_FLAG_NO_ENC | ((u32)rate_hw << 24);
    txh->retry        = (7u << 8);
    txh->tx_duration  = (u16)(192u + ((mpdu_len + 4u) << 1));
    c_mem_copy(dst + sizeof(RTL8187B_TX_HDR), mpdu, mpdu_len);

    ULONG act = 0u;
    if (g_w.hw.is_sim) {
        g_w.tx_urb_buf[0] = 0xA5u;
        g_w.tx_urb_buf[1] = 0x5Au;
        g_w.tx_urb_buf[2] = (UCHAR)(urb_len & 0xffu);
        g_w.tx_urb_buf[3] = (UCHAR)((urb_len >> 8) & 0xffu);
        return Usb8089BulkTransfer(g_w.hw.usb_handle, SIM_EP_TX,
                                   g_w.tx_urb_buf, 4u + urb_len, &act, 250u);
    }

    UCHAR ep = is_mgmt ? R8187B_EP_TX_MGMT : R8187B_EP_TX_BE;
    NTSTATUS st = Usb8089BulkTransfer(g_w.hw.usb_handle, ep, g_w.tx_urb_buf, urb_len, &act, 250u);
    if (st == STATUS_SUCCESS && (urb_len & 63u) == 0u) {
        ULONG zact = 0u;
        (void)Usb8089BulkTransfer(g_w.hw.usb_handle, ep, 0, 0u, &zact, 50u);
    }
    return st;
}

static u16 wifi_next_seq_ctrl(void)
{
    g_w.tx_seq = (u16)((g_w.tx_seq + 1u) & 0x0fffu);
    return (u16)(g_w.tx_seq << 4);
}

static void wifi_put_mgmt_hdr(u8 *p, u16 fc, const u8 da[6], const u8 bssid[6])
{
    u16 sc = wifi_next_seq_ctrl();
    p[0] = (u8)(fc & 0xffu); p[1] = (u8)(fc >> 8);
    p[2] = 0x3Au; p[3] = 0x01u; /* Duration = 314 us */
    c_mem_copy(p + 4u,  da, 6u);
    c_mem_copy(p + 10u, g_w.hw.mac, 6u);
    c_mem_copy(p + 16u, bssid, 6u);
    p[22] = (u8)(sc & 0xffu); p[23] = (u8)(sc >> 8);
}

static void wifi_send_probe_req(const char *ssid)
{
    static const u8 bcast[6] = {0xff,0xff,0xff,0xff,0xff,0xff};
    static const u8 rates[8] = {0x82,0x84,0x8b,0x96,0x0c,0x12,0x18,0x24};
    static const u8 xrates[4]= {0x30,0x48,0x60,0x6c};
    u8 frm[128];
    wifi_put_mgmt_hdr(frm, 0x0040u /* Probe Req */, bcast, bcast);
    u32 n = 24u;
    u32 slen = ssid ? wifi_strlen(ssid) : 0u;
    frm[n++] = 0u; frm[n++] = (u8)slen;
    if (slen) { c_mem_copy(frm + n, ssid, slen); n += slen; }
    frm[n++] = 1u; frm[n++] = 8u; c_mem_copy(frm + n, rates, 8u); n += 8u;
    frm[n++] = 50u; frm[n++] = 4u; c_mem_copy(frm + n, xrates, 4u); n += 4u;
    (void)wifi_tx_mpdu(frm, n, 1u, 0u);
}

static void wifi_send_auth_seq1(void)
{
    u8 frm[32];
    wifi_put_mgmt_hdr(frm, 0x00B0u /* Auth */, g_w.bssid, g_w.bssid);
    /* Open System (alg=0, seq=1, status=0) */
    frm[24] = 0u; frm[25] = 0u;
    frm[26] = 1u; frm[27] = 0u;
    frm[28] = 0u; frm[29] = 0u;
    (void)wifi_tx_mpdu(frm, 30u, 1u, 0u);
}

static void wifi_build_rsn_ie(u8 ie[22], u8 grp_cipher)
{
    u8 gc = (grp_cipher == WIFI_CIPHER_TKIP) ? 0x02u : 0x04u;
    static const u8 tmpl[22] = {
        0x30u, 0x14u,             /* Element ID 48 (RSN), Length 20 */
        0x01u, 0x00u,             /* Version 1 */
        0x00u, 0x0Fu, 0xACu, 0x04u, /* Group Cipher Suite (patched at [7]) */
        0x01u, 0x00u,             /* Pairwise Cipher Count = 1 */
        0x00u, 0x0Fu, 0xACu, 0x04u, /* Pairwise: AES-CCMP */
        0x01u, 0x00u,             /* AKM Suite Count = 1 */
        0x00u, 0x0Fu, 0xACu, 0x02u, /* AKM: PSK */
        0x00u, 0x00u              /* RSN Capabilities */
    };
    c_mem_copy(ie, tmpl, 22u);
    ie[7] = gc;
}

static void wifi_send_assoc_req(void)
{
    static const u8 rates[8]  = {0x82,0x84,0x8b,0x96,0x0c,0x12,0x18,0x24};
    static const u8 xrates[4] = {0x30,0x48,0x60,0x6c};
    u8 frm[160];
    wifi_put_mgmt_hdr(frm, 0x0000u /* Assoc Req */, g_w.bssid, g_w.bssid);
    u32 n = 24u;
    u16 cap = 0x0421u; /* ESS | ShortPreamble | ShortSlot */
    if (g_w.target_sec != WIFI_SEC_OPEN)
        cap |= 0x0010u; /* Privacy */
    frm[n++] = (u8)(cap & 0xffu); frm[n++] = (u8)(cap >> 8);
    frm[n++] = 10u; frm[n++] = 0u; /* Listen Interval = 10 */

    u32 slen = wifi_strlen(g_w.active_prof.ssid);
    frm[n++] = 0u; frm[n++] = (u8)slen;
    c_mem_copy(frm + n, g_w.active_prof.ssid, slen); n += slen;

    frm[n++] = 1u; frm[n++] = 8u; c_mem_copy(frm + n, rates, 8u); n += 8u;
    frm[n++] = 50u; frm[n++] = 4u; c_mem_copy(frm + n, xrates, 4u); n += 4u;

    if (g_w.target_sec == WIFI_SEC_WPA2_PSK) {
        wifi_build_rsn_ie(frm + n, g_w.target_grp_cipher);
        n += 22u;
    }
    (void)wifi_tx_mpdu(frm, n, 1u, 0u);
}

static void wifi_send_deauth(void)
{
    if ((g_w.bssid[0] | g_w.bssid[1] | g_w.bssid[2]) == 0u)
        return;
    u8 frm[32];
    wifi_put_mgmt_hdr(frm, 0x00C0u /* Deauth */, g_w.bssid, g_w.bssid);
    frm[24] = 3u; frm[25] = 0u; /* Reason 3: Deauthenticated because STA is leaving */
    (void)wifi_tx_mpdu(frm, 26u, 1u, 0u);
}

static NTSTATUS wifi_send_data_llc(const u8 da[6], u16 ethertype_be, const u8 *payload,
                                   u32 plen, u8 encrypt_frame, u8 rate_hw)
{
    static u8 plain_llc[1600];
    static u8 mpdu_buf[1700];

    if (plen > 1500u) return STATUS_INVALID_PARAMETER;

    plain_llc[0] = 0xAAu; plain_llc[1] = 0xAAu; plain_llc[2] = 0x03u;
    plain_llc[3] = 0x00u; plain_llc[4] = 0x00u; plain_llc[5] = 0x00u;
    plain_llc[6] = (u8)(ethertype_be >> 8);
    plain_llc[7] = (u8)(ethertype_be & 0xffu);
    if (plen) c_mem_copy(plain_llc + 8u, payload, plen);
    u32 llc_len = 8u + plen;

    u16 fc = 0x0108u; /* Data, ToDS=1 */
    if (encrypt_frame) fc |= 0x4000u; /* Protected */
    u16 sc = wifi_next_seq_ctrl();

    mpdu_buf[0] = (u8)(fc & 0xffu); mpdu_buf[1] = (u8)(fc >> 8);
    mpdu_buf[2] = 0x2Cu; mpdu_buf[3] = 0x00u;
    c_mem_copy(mpdu_buf + 4u,  g_w.bssid, 6u);    /* A1 = BSSID */
    c_mem_copy(mpdu_buf + 10u, g_w.hw.mac, 6u);   /* A2 = STA MAC */
    c_mem_copy(mpdu_buf + 16u, da, 6u);           /* A3 = Ethernet DA */
    mpdu_buf[22] = (u8)(sc & 0xffu); mpdu_buf[23] = (u8)(sc >> 8);

    u32 body_len = 0u;
    if (!encrypt_frame) {
        c_mem_copy(mpdu_buf + 24u, plain_llc, llc_len);
        body_len = llc_len;
    } else if (g_w.target_sec == WIFI_SEC_WPA2_PSK && g_w.has_ptk) {
        g_w.tx_pn_lo++;
        if (g_w.tx_pn_lo == 0u) g_w.tx_pn_hi++;
        body_len = r8187_ccmp_encrypt(g_w.ptk + 32u /* TK */, mpdu_buf, 24u,
                                      g_w.tx_pn_lo, g_w.tx_pn_hi, 0u,
                                      plain_llc, llc_len, mpdu_buf + 24u);
    } else if (g_w.target_sec == WIFI_SEC_WEP) {
        g_w.wep_iv = (g_w.wep_iv + 1u) & 0x00ffffffu;
        body_len = r8187_wep_encrypt(g_w.active_prof.key, g_w.active_prof.key_len,
                                     g_w.active_prof.wep_key_idx, g_w.wep_iv,
                                     plain_llc, llc_len, mpdu_buf + 24u);
    } else {
        return STATUS_INVALID_PARAMETER;
    }

    if (body_len == 0u) return STATUS_INVALID_PARAMETER;
    return wifi_tx_mpdu(mpdu_buf, 24u + body_len, 0u, rate_hw);
}

/* ============================================================================
 * IEEE 802.11i WPA2-PSK 4-Way & Group Key EAPOL Engine (PASSIVE_LEVEL)
 * ============================================================================ */
static void wifi_compute_eapol_mic(u16 key_ver, const u8 kck[16], u8 *eapol, u32 eapol_len, u8 mic_out[16])
{
    c_mem_zero(eapol + 81u, 16u);
    if (key_ver == 1u) {
        hmac_md5(kck, 16u, eapol, eapol_len, mic_out);
    } else {
        u8 sha[20];
        hmac_sha1(kck, 16u, eapol, eapol_len, sha);
        c_mem_copy(mic_out, sha, 16u);
    }
}

static u8 eapol_rc_gt(const u8 a[8], const u8 b[8])
{
    for (u32 i = 0u; i < 8u; ++i) {
        if (a[i] > b[i]) return 1u;
        if (a[i] < b[i]) return 0u;
    }
    return 0u;
}

static u8 pn48_is_replay(const WIFI_RX_PN *slot, u16 pkt_hi, u32 pkt_lo)
{
    if (!slot->valid)
        return 0u;
    if (pkt_hi < slot->hi)
        return 1u;
    if (pkt_hi == slot->hi && pkt_lo <= slot->lo)
        return 1u;
    return 0u;
}

static void wifi_seed_gtk_rsc(u8 key_id, const u8 rsc[6])
{
    u32 lo = (u32)rsc[0] | ((u32)rsc[1] << 8) | ((u32)rsc[2] << 16) | ((u32)rsc[3] << 24);
    u16 hi = (u16)rsc[4] | ((u16)rsc[5] << 8);
    WIFI_RX_PN *slot = &g_w.rx_mcast_pn[key_id & 3u];
    if (hi == 0u && lo == 0u) {
        slot->valid = 0u;
        slot->hi    = 0u;
        slot->lo    = 0u;
    } else {
        slot->valid = 1u;
        slot->hi    = hi;
        slot->lo    = lo;
    }
}

/* RR10: Idempotent GTK installation keyed by actual GTK material across slots.
 * Re-installing an identical GTK (on Msg 3/4 retransmit, PTK rekey with unchanged GTK,
 * repeated Group Msg 1/2, or same key material under another KeyID) preserves the highest
 * receive PN/TSC watermark and never clears valid on RSC==0. */
static void wifi_install_gtk_slot(u8 kidx, const u8 *key_bytes, u32 gbytes, const u8 rsc[6])
{
    kidx &= 3u;
    u32 klen = (gbytes > 32u) ? 32u : gbytes;
    u8 new_gtk[32];
    c_mem_zero(new_gtk, 32u);
    c_mem_copy(new_gtk, key_bytes, klen);

    u32 rsc_lo = (u32)rsc[0] | ((u32)rsc[1] << 8) | ((u32)rsc[2] << 16) | ((u32)rsc[3] << 24);
    u16 rsc_hi = (u16)rsc[4] | ((u16)rsc[5] << 8);
    u8  rsc_nz = (rsc_hi != 0u || rsc_lo != 0u) ? 1u : 0u;

    u8  same_key_found = 0u;
    WIFI_RX_PN best_pn = { 0u, 0u, 0u };
    for (u8 s = 0u; s < 4u; ++s) {
        if (g_w.has_gtk_slot[s] && g_w.gtk_len[s] == (u8)klen &&
            c_mem_cmp(g_w.gtk[s], new_gtk, klen) == 0) {
            same_key_found = 1u;
            const WIFI_RX_PN *sp = &g_w.rx_mcast_pn[s];
            if (sp->valid) {
                if (!best_pn.valid || sp->hi > best_pn.hi ||
                    (sp->hi == best_pn.hi && sp->lo > best_pn.lo)) {
                    best_pn = *sp;
                }
            }
        }
    }

    c_mem_copy(g_w.gtk[kidx], new_gtk, 32u);
    g_w.gtk_len[kidx]      = (u8)klen;
    g_w.has_gtk_slot[kidx] = 1u;
    g_w.gtk_idx            = kidx;
    g_w.has_gtk            = 1u;

    if (same_key_found) {
        if (rsc_nz && (!best_pn.valid || rsc_hi > best_pn.hi ||
                       (rsc_hi == best_pn.hi && rsc_lo > best_pn.lo))) {
            best_pn.valid = 1u;
            best_pn.hi    = rsc_hi;
            best_pn.lo    = rsc_lo;
        }
        g_w.rx_mcast_pn[kidx] = best_pn;
    } else {
        wifi_seed_gtk_rsc(kidx, rsc);
    }
}

static u8 wifi_extract_gtk_kde(const u8 *plain, u32 plen, const u8 rsc[6])
{
    u32 min_gtk = (g_w.target_grp_cipher == WIFI_CIPHER_TKIP) ? 24u : 16u;
    u32 pos = 0u;
    u8 extracted = 0u;
    while (pos + 2u <= plen) {
        u8 id = plain[pos];
        if (id == 0x00u) { pos++; continue; }
        u8 elen = plain[pos + 1u];
        if (id == 0xDDu && elen == 0u) break; /* RSN KDE padding */
        if (pos + 2u + elen > plen) break;
        if (id == 0xDDu && elen >= 6u &&
            plain[pos + 2u] == 0x00u && plain[pos + 3u] == 0x0Fu &&
            plain[pos + 4u] == 0xACu && plain[pos + 5u] == 0x01u) {
            u32 gbytes = (u32)elen - 6u;
            if (gbytes >= min_gtk) {
                u8 kidx = plain[pos + 6u] & 0x03u;
                wifi_install_gtk_slot(kidx, plain + pos + 8u, gbytes, rsc);
                extracted = 1u;
            }
        }
        pos += 2u + elen;
    }
    return extracted;
}

static void wifi_handle_eapol(const u8 sa[6], const u8 *eapol, u32 len)
{
    /* R11: Enforce associated BSSID authenticity, connection state, and descriptor version */
    if (g_w.target_sec != WIFI_SEC_WPA2_PSK || g_w.active_prof.key_len != 32u)
        return;
    if (g_w.state != WIFI_STATE_4WAY_HS && g_w.state != WIFI_STATE_CONNECTED)
        return;
    if (c_mem_cmp(sa, g_w.bssid, 6u) != 0)
        return;
    if (len < 99u || eapol[1] != 0x03u /* EAPOL-Key */)
        return;
    if (eapol[4] != 0x02u && eapol[4] != 0xFEu)
        return;

    u16 body_len = ((u16)eapol[2] << 8) | eapol[3];
    if (4u + (u32)body_len > len || body_len < 95u)
        return;
    u32 pkt_len  = 4u + (u32)body_len;
    u16 key_info = ((u16)eapol[5] << 8) | eapol[6];
    u16 key_ver  = key_info & 0x0007u;
    if (key_ver != 1u && key_ver != 2u)
        return;
    u16 kd_len   = ((u16)eapol[97] << 8) | eapol[98];
    if (99u + (u32)kd_len > pkt_len)
        return;

    u8 is_pairwise = (key_info & 0x0008u) ? 1u : 0u;
    u8 has_ack     = (key_info & 0x0080u) ? 1u : 0u;
    u8 has_mic     = (key_info & 0x0100u) ? 1u : 0u;
    u8 is_enc      = (key_info & 0x1000u) ? 1u : 0u;
    if (!has_ack) return;

    const u8 *rc = eapol + 9u;
    if (g_w.eapol_replay_valid && !eapol_rc_gt(rc, g_w.eapol_last_replay))
        return; /* Strictly reject stale or replayed EAPOL-Key frames */

    static u8 reply[256];
    static u8 verify_buf[512];
    static u8 unwrapped[384];

    if (is_pairwise && !has_mic && !is_enc) {
        /* ==================== Message 1/4 ====================
         * R11: Derive into tentative_ptk ONLY (never clobber installed ptk or advance
         * eapol_last_replay on an unauthenticated Msg 1/4!). */
        if (!g_w.has_tentative_ptk || c_mem_cmp(g_w.tentative_anonce, eapol + 17u, 32u) != 0) {
            c_mem_copy(g_w.tentative_anonce, eapol + 17u, 32u);
            wifi_generate_nonce(g_w.tentative_snonce);
            r8187_derive_ptk(g_w.active_prof.key, g_w.bssid, g_w.hw.mac,
                             g_w.tentative_anonce, g_w.tentative_snonce, g_w.tentative_ptk);
            g_w.has_tentative_ptk = 1u;
        }

        u8 was_connected = (g_w.state == WIFI_STATE_CONNECTED && g_w.has_ptk) ? 1u : 0u;
        c_mem_zero(reply, 128u);
        u16 r_ki = (u16)(key_ver | 0x0008u | 0x0100u); /* Pairwise | MIC */
        reply[0] = 0x01u;
        reply[1] = 0x03u;
        reply[2] = 0x00u; reply[3] = (u8)(95u + 22u);
        reply[4] = eapol[4];
        reply[5] = (u8)(r_ki >> 8); reply[6] = (u8)(r_ki & 0xffu);
        reply[7] = eapol[7]; reply[8] = eapol[8];
        c_mem_copy(reply + 9u,  rc, 8u); /* Echo Replay Counter */
        c_mem_copy(reply + 17u, g_w.tentative_snonce, 32u);
        reply[97] = 0x00u; reply[98] = 22u;
        wifi_build_rsn_ie(reply + 99u, g_w.target_grp_cipher);

        wifi_compute_eapol_mic(key_ver, g_w.tentative_ptk /* KCK */, reply, 99u + 22u, reply + 81u);
        (void)wifi_send_data_llc(sa, 0x888Eu, reply, 99u + 22u, was_connected, 0u);
        if (g_w.state == WIFI_STATE_4WAY_HS) {
            g_w.eapol_step  = 2u;
            g_w.state_ticks = 0u;
        }
    } else if (is_pairwise && has_mic) {
        /* ==================== Message 3/4 ==================== */
        if (pkt_len > sizeof(verify_buf)) return;

        u8 is_new_ptk = 0u;
        const u8 *active_kck = 0;
        if (g_w.has_tentative_ptk && c_mem_cmp(eapol + 17u, g_w.tentative_anonce, 32u) == 0) {
            is_new_ptk = 1u;
            active_kck = g_w.tentative_ptk;
        } else if (!g_w.has_tentative_ptk && g_w.has_ptk &&
                   c_mem_cmp(eapol + 17u, g_w.anonce, 32u) == 0) {
            /* KRACK-safe Msg 3/4 retransmission (higher Replay Counter, identical ANonce) */
            is_new_ptk = 0u;
            active_kck = g_w.ptk;
        } else {
            return; /* Mismatched ANonce or unsolicited Msg 3/4 without Msg 1/4 */
        }

        c_mem_copy(verify_buf, eapol, pkt_len);
        u8 want_mic[16], calc_mic[16];
        c_mem_copy(want_mic, eapol + 81u, 16u);
        wifi_compute_eapol_mic(key_ver, active_kck, verify_buf, pkt_len, calc_mic);
        if (c_mem_cmp(want_mic, calc_mic, 16u) != 0)
            return;

        if (is_new_ptk || (is_enc && kd_len >= 24u && (kd_len & 7u) == 0u && kd_len <= sizeof(unwrapped) + 8u)) {
            if (!is_enc || kd_len < 24u || (kd_len & 7u) != 0u || kd_len > sizeof(unwrapped) + 8u)
                return;
            if (aes128_key_unwrap(active_kck + 16u /* KEK */, eapol + 99u, kd_len, unwrapped) != 0)
                return;
            if (!wifi_extract_gtk_kde(unwrapped, (u32)kd_len - 8u, eapol + 73u))
                return;
        }

        /* Authenticated! Commit monotonic Replay Counter */
        c_mem_copy(g_w.eapol_last_replay, rc, 8u);
        g_w.eapol_replay_valid = 1u;

        u8 was_connected = (g_w.state == WIFI_STATE_CONNECTED && g_w.has_ptk) ? 1u : 0u;
        c_mem_zero(reply, 128u);
        u16 r_ki = (u16)(key_ver | 0x0008u | 0x0100u | (key_info & 0x0200u)); /* Pairwise | MIC | Secure */
        reply[0] = 0x01u;
        reply[1] = 0x03u;
        reply[2] = 0x00u; reply[3] = 95u;
        reply[4] = eapol[4];
        reply[5] = (u8)(r_ki >> 8); reply[6] = (u8)(r_ki & 0xffu);
        c_mem_copy(reply + 9u, rc, 8u); /* Echo Replay Counter */

        wifi_compute_eapol_mic(key_ver, active_kck, reply, 99u, reply + 81u);
        (void)wifi_send_data_llc(sa, 0x888Eu, reply, 99u, was_connected, 0u);

        if (is_new_ptk) {
            /* Install new PTK & reset unicast TX/RX PN watermarks ONCE per handshake (KRACK-safe) */
            c_mem_copy(g_w.ptk,    g_w.tentative_ptk,    64u);
            c_mem_copy(g_w.anonce, g_w.tentative_anonce, 32u);
            c_mem_copy(g_w.snonce, g_w.tentative_snonce, 32u);
            g_w.has_tentative_ptk = 0u;
            g_w.has_ptk           = 1u;
            g_w.tx_pn_lo          = 0u;
            g_w.tx_pn_hi          = 0u;
            c_mem_zero(g_w.rx_ucast_pn, sizeof(g_w.rx_ucast_pn));
        }
        g_w.eapol_step    = 4u;
        g_w.state         = WIFI_STATE_CONNECTED;
        g_w.state_ticks   = 0u;
        g_w.state_retries = 0u;
    } else if (!is_pairwise && has_mic && g_w.has_ptk && g_w.state == WIFI_STATE_CONNECTED) {
        /* ==================== Group Key Msg 1/2 (GTK Rekey) ==================== */
        if (pkt_len > sizeof(verify_buf) || !is_enc || kd_len < 24u ||
            (kd_len & 7u) != 0u || kd_len > sizeof(unwrapped) + 8u)
            return;

        c_mem_copy(verify_buf, eapol, pkt_len);
        u8 want_mic[16], calc_mic[16];
        c_mem_copy(want_mic, eapol + 81u, 16u);
        wifi_compute_eapol_mic(key_ver, g_w.ptk /* KCK */, verify_buf, pkt_len, calc_mic);
        if (c_mem_cmp(want_mic, calc_mic, 16u) != 0)
            return;

        if (aes128_key_unwrap(g_w.ptk + 16u /* KEK */, eapol + 99u, kd_len, unwrapped) != 0)
            return;
        if (!wifi_extract_gtk_kde(unwrapped, (u32)kd_len - 8u, eapol + 73u)) {
            u32 min_gtk = (g_w.target_grp_cipher == WIFI_CIPHER_TKIP) ? 24u : 16u;
            u32 raw_len = (u32)kd_len - 8u;
            if (raw_len < min_gtk)
                return;
            u8 kidx = (u8)((key_info >> 4) & 0x03u);
            wifi_install_gtk_slot(kidx, unwrapped, raw_len, eapol + 73u);
        }

        c_mem_copy(g_w.eapol_last_replay, rc, 8u);
        g_w.eapol_replay_valid = 1u;

        c_mem_zero(reply, 128u);
        u16 r_ki = (u16)(key_ver | 0x0100u | 0x0200u); /* Group | MIC | Secure */
        reply[0] = 0x01u;
        reply[1] = 0x03u;
        reply[2] = 0x00u; reply[3] = 95u;
        reply[4] = eapol[4];
        reply[5] = (u8)(r_ki >> 8); reply[6] = (u8)(r_ki & 0xffu);
        c_mem_copy(reply + 9u, rc, 8u);
        wifi_compute_eapol_mic(key_ver, g_w.ptk /* KCK */, reply, 99u, reply + 81u);
        (void)wifi_send_data_llc(sa, 0x888Eu, reply, 99u, 1u, 0u);
    }
}

/* ============================================================================
 * 802.11 Beacon/Probe/Auth/Assoc & Data RX Processing (PASSIVE_LEVEL)
 * ============================================================================ */
static void wifi_reset_crypto_state(void)
{
    g_w.has_ptk            = 0u;
    g_w.has_gtk            = 0u;
    g_w.has_tentative_ptk  = 0u;
    g_w.eapol_replay_valid = 0u;
    c_mem_zero(g_w.ptk, sizeof(g_w.ptk));
    c_mem_zero(g_w.tentative_ptk, sizeof(g_w.tentative_ptk));
    c_mem_zero(g_w.gtk, sizeof(g_w.gtk));
    c_mem_zero(g_w.gtk_len, sizeof(g_w.gtk_len));
    c_mem_zero(g_w.has_gtk_slot, sizeof(g_w.has_gtk_slot));
    c_mem_zero(g_w.eapol_last_replay, sizeof(g_w.eapol_last_replay));
    c_mem_zero(g_w.rx_ucast_pn, sizeof(g_w.rx_ucast_pn));
    c_mem_zero(g_w.rx_mcast_pn, sizeof(g_w.rx_mcast_pn));
}

static void wifi_parse_rsn_ie(const u8 *ie, u32 elen, u8 *out_sec, u8 *out_grp)
{
    /* RSN IE: Ver(2) + GroupSuite(4) + PairCount(2) + PairSuites(4*N) + AKMCount(2) + AKMs(4*M) */
    if (elen < 18u) return;
    u16 ver = (u16)ie[0] | ((u16)ie[1] << 8);
    if (ver != 1u) return;
    if (ie[2] != 0x00u || ie[3] != 0x0Fu || ie[4] != 0xACu) return;
    /* R12: Explicitly accept only 00-0F-AC:04 (CCMP) or 00-0F-AC:02 (TKIP) group cipher */
    u8 grp = 0u;
    if (ie[5] == 0x04u)      grp = WIFI_CIPHER_CCMP;
    else if (ie[5] == 0x02u) grp = WIFI_CIPHER_TKIP;
    else return;

    u16 pcnt = (u16)ie[6] | ((u16)ie[7] << 8);
    u32 pos = 8u + (u32)pcnt * 4u;
    if (pos + 2u > elen) return;
    u8 has_ccmp = 0u;
    for (u16 i = 0u; i < pcnt; ++i) {
        const u8 *s = ie + 8u + (u32)i * 4u;
        if (s[0] == 0x00u && s[1] == 0x0Fu && s[2] == 0xACu && s[3] == 0x04u)
            has_ccmp = 1u;
    }
    u16 acnt = (u16)ie[pos] | ((u16)ie[pos + 1u] << 8);
    pos += 2u;
    if (pos + (u32)acnt * 4u > elen) return;
    u8 has_psk = 0u;
    for (u16 i = 0u; i < acnt; ++i) {
        const u8 *s = ie + pos + (u32)i * 4u;
        if (s[0] == 0x00u && s[1] == 0x0Fu && s[2] == 0xACu && (s[3] == 0x02u || s[3] == 0x06u))
            has_psk = 1u;
    }
    if (has_ccmp && has_psk) {
        *out_sec = WIFI_SEC_WPA2_PSK;
        *out_grp = grp;
    }
}

static void wifi_record_bss(const u8 bssid[6], const u8 *ies, u32 ies_len,
                            u16 capab, LONG rssi)
{
    if (!(capab & 0x0001u)) return; /* Infrastructure ESS only */

    char ssid[36];
    c_mem_zero(ssid, sizeof(ssid));
    u8 chan = g_w.hw.cur_channel ? g_w.hw.cur_channel : 1u;
    u8 sec  = (capab & 0x0010u) ? WIFI_SEC_WEP : WIFI_SEC_OPEN;
    u8 grp  = (sec == WIFI_SEC_WEP) ? WIFI_CIPHER_WEP : WIFI_CIPHER_NONE;
    u8 erp  = 0u;

    u32 pos = 0u;
    while (pos + 2u <= ies_len) {
        u8 id   = ies[pos];
        u8 elen = ies[pos + 1u];
        if (pos + 2u + elen > ies_len) break;
        const u8 *ed = ies + pos + 2u;
        if (id == 0u && elen > 0u && elen <= 32u) {
            c_mem_copy(ssid, ed, elen);
            ssid[elen] = 0;
        } else if (id == 3u && elen == 1u && ed[0] >= 1u && ed[0] <= 14u) {
            chan = ed[0];
        } else if ((id == 42u || id == 50u) && elen > 0u) {
            erp = 1u;
        } else if (id == 48u) {
            wifi_parse_rsn_ie(ed, elen, &sec, &grp);
        }
        pos += 2u + elen;
    }

    if (!ssid[0]) return;
    g_w.rx_beacons++;

    ULONG slot = WIFI_MAX_BSS;
    LONG worst_rssi = 1000;
    ULONG worst_idx = 0u;
    for (ULONG i = 0u; i < WIFI_MAX_BSS; ++i) {
        if (g_w.bss[i].valid && c_mem_cmp(g_w.bss[i].bssid, bssid, 6u) == 0) {
            slot = i;
            break;
        }
        if (!g_w.bss[i].valid && slot == WIFI_MAX_BSS)
            slot = i;
        if (g_w.bss[i].valid && g_w.bss[i].rssi_dbm < worst_rssi) {
            worst_rssi = g_w.bss[i].rssi_dbm;
            worst_idx  = i;
        }
    }
    if (slot == WIFI_MAX_BSS) slot = worst_idx;

    WIFI_BSS_INFO *b = &g_w.bss[slot];
    b->valid        = 1u;
    b->channel      = chan;
    b->sec_mode     = sec;
    b->group_cipher = grp;
    b->rssi_dbm     = rssi;
    b->capab        = capab;
    b->has_erp      = erp;
    c_mem_copy(b->bssid, bssid, 6u);
    c_mem_copy(b->ssid, ssid, 36u);
}

static void wifi_enqueue_rx_eth(const u8 *eth, u32 eth_len)
{
    if (eth_len < 14u || eth_len > ETH_FRAME_MAX) return;
    UCHAR oirql = 0u;
    u8 need_timer = 0u;
    KeAcquireSpinLock(&g_w.ring_lock, &oirql);
    ULONG nxt = (g_w.rx_eth_head + 1u) % RX_ETH_SLOTS;
    if (nxt != g_w.rx_eth_tail) {
        g_w.rx_eth_ring[g_w.rx_eth_head].len = eth_len;
        c_mem_copy(g_w.rx_eth_ring[g_w.rx_eth_head].data, eth, eth_len);
        g_w.rx_eth_head = nxt;
        if (!g_w.rx_timer_armed && g_w.miniport_handle) {
            g_w.rx_timer_armed = 1u;
            need_timer = 1u;
        }
    }
    KeReleaseSpinLock(&g_w.ring_lock, oirql);

    if (need_timer)
        NdisSetTimer(&g_w.rx_timer, 1u);
}

static void wifi_process_raw_urb(const UCHAR *urb, ULONG urb_len)
{
    if (urb_len < sizeof(RTL8187B_RX_HDR) + 14u) return;
    const RTL8187B_RX_HDR *rxh = (const RTL8187B_RX_HDR *)(urb + urb_len - sizeof(RTL8187B_RX_HDR));
    if (rxh->flags & (R818X_RX_DESC_FLAG_CRC32_ERR | R818X_RX_DESC_FLAG_RX_ERR | R818X_RX_DESC_FLAG_DMA_FAIL)) {
        g_w.rx_err++;
        return;
    }
    u32 raw_len = rxh->flags & 0x0fffu;
    if (raw_len < 28u || raw_len + sizeof(RTL8187B_RX_HDR) > urb_len)
        return;

    /* RTL8187B always includes trailing 4-byte 802.11 FCS in (flags & 0x0fff) */
    u32 mpdu_len = raw_len - 4u;
    LONG rssi = 14 - ((LONG)rxh->agc / 2);
    const u8 *f = urb;
    u16 fc = (u16)f[0] | ((u16)f[1] << 8);
    u8 ftype = (u8)((fc >> 2) & 3u);
    u8 fsub  = (u8)((fc >> 4) & 15u);

    if (ftype == 0u /* Management */) {
        if ((fsub == 8u /* Beacon */ || fsub == 5u /* ProbeResp */) && mpdu_len >= 36u) {
            u16 capab = (u16)f[34] | ((u16)f[35] << 8);
            wifi_record_bss(f + 16u, f + 36u, mpdu_len - 36u, capab, rssi);
            if (g_w.state >= WIFI_STATE_AUTHENTICATING && c_mem_cmp(f + 16u, g_w.bssid, 6u) == 0)
                g_w.rssi_dbm = rssi;
        } else if (fsub == 11u /* Auth */ && mpdu_len >= 30u &&
                   g_w.state == WIFI_STATE_AUTHENTICATING &&
                   c_mem_cmp(f + 4u, g_w.hw.mac, 6u) == 0 &&
                   c_mem_cmp(f + 16u, g_w.bssid, 6u) == 0) {
            u16 seq = (u16)f[26] | ((u16)f[27] << 8);
            u16 st  = (u16)f[28] | ((u16)f[29] << 8);
            if (seq == 2u && st == 0u) {
                g_w.state         = WIFI_STATE_ASSOCIATING;
                g_w.state_ticks   = 0u;
                g_w.state_retries = 0u;
                wifi_send_assoc_req();
            } else {
                g_w.last_reason = 0x10000u | st;
                g_w.state       = WIFI_STATE_DISCONNECTED;
            }
        } else if ((fsub == 1u /* AssocResp */ || fsub == 3u /* ReassocResp */) && mpdu_len >= 30u &&
                   g_w.state == WIFI_STATE_ASSOCIATING &&
                   c_mem_cmp(f + 4u, g_w.hw.mac, 6u) == 0 &&
                   c_mem_cmp(f + 16u, g_w.bssid, 6u) == 0) {
            u16 st = (u16)f[26] | ((u16)f[27] << 8);
            if (st == 0u) {
                r8187_hw_set_bssid(&g_w.hw, g_w.bssid, 1u);
                r8187_hw_set_rx_filter(&g_w.hw, 0u);
                g_w.state_ticks   = 0u;
                g_w.state_retries = 0u;
                if (g_w.target_sec == WIFI_SEC_WPA2_PSK) {
                    g_w.state      = WIFI_STATE_4WAY_HS;
                    g_w.eapol_step = 1u;
                } else {
                    g_w.state      = WIFI_STATE_CONNECTED;
                    g_w.eapol_step = 0u;
                }
            } else {
                g_w.last_reason = 0x20000u | st;
                g_w.state       = WIFI_STATE_DISCONNECTED;
            }
        } else if ((fsub == 12u /* Deauth */ || fsub == 10u /* Disassoc */) && mpdu_len >= 26u &&
                   g_w.state >= WIFI_STATE_AUTHENTICATING &&
                   c_mem_cmp(f + 16u, g_w.bssid, 6u) == 0) {
            u16 rsn = (u16)f[24] | ((u16)f[25] << 8);
            g_w.last_reason = 0x30000u | rsn;
            wifi_reset_crypto_state();
            g_w.state       = WIFI_STATE_DISCONNECTED;
            r8187_hw_set_bssid(&g_w.hw, 0, 0u);
        }
        return;
    }

    if (ftype != 2u /* Data */ || (fsub & 4u) /* Null Data */)
        return;
    /* Must be FromDS=1, ToDS=0 */
    if ((f[1] & 0x03u) != 0x02u)
        return;
    if (g_w.state < WIFI_STATE_4WAY_HS)
        return;
    if (c_mem_cmp(f + 10u, g_w.bssid, 6u) != 0)
        return;

    const u8 *da = f + 4u;
    const u8 *sa = f + 16u;
    u8 is_mcast  = (da[0] & 1u) ? 1u : 0u;
    if (!is_mcast && c_mem_cmp(da, g_w.hw.mac, 6u) != 0)
        return;

    g_w.rssi_dbm = rssi;
    u32 hdr_len = (fsub & 8u) ? 26u : 24u;
    if (mpdu_len <= hdr_len)
        return;

    const u8 *body = f + hdr_len;
    u32 body_len   = mpdu_len - hdr_len;
    if (body_len > 2348u)
        return;
    static u8 dec_buf[RX_RAW_MAX];
    const u8 *llc = 0;
    u32 llc_len   = 0u;

    if (fc & 0x4000u /* Protected */) {
        if (g_w.target_sec == WIFI_SEC_WPA2_PSK) {
            if (body_len < 16u) {
                g_w.rx_decrypt_err++;
                return;
            }
            u8 key_id = (u8)((body[3] >> 6) & 0x03u);
            u8 qos_tid = (fsub & 8u) ? (u8)(f[24] & 0x0fu) : 0u;
            WIFI_RX_PN *pn_slot = 0;
            u16 pkt_pn_hi = 0u;
            u32 pkt_pn_lo = 0u;

            if (is_mcast) {
                if (!g_w.has_gtk || !g_w.has_gtk_slot[key_id]) return;
                pn_slot = &g_w.rx_mcast_pn[key_id];
                if (g_w.target_grp_cipher == WIFI_CIPHER_TKIP) {
                    pkt_pn_lo = (u32)body[2] | ((u32)body[0] << 8) |
                                ((u32)body[4] << 16) | ((u32)body[5] << 24);
                    pkt_pn_hi = (u16)body[6] | ((u16)body[7] << 8);
                    if (pn48_is_replay(pn_slot, pkt_pn_hi, pkt_pn_lo)) {
                        g_w.rx_decrypt_err++;
                        return;
                    }
                    llc_len = r8187_tkip_decrypt_group(g_w.gtk[key_id], f + 10u, da, sa, qos_tid,
                                                       body, body_len, dec_buf, sizeof(dec_buf));
                } else {
                    pkt_pn_lo = (u32)body[0] | ((u32)body[1] << 8) |
                                ((u32)body[4] << 16) | ((u32)body[5] << 24);
                    pkt_pn_hi = (u16)body[6] | ((u16)body[7] << 8);
                    if (pn48_is_replay(pn_slot, pkt_pn_hi, pkt_pn_lo)) {
                        g_w.rx_decrypt_err++;
                        return;
                    }
                    llc_len = r8187_ccmp_decrypt(g_w.gtk[key_id], f, hdr_len,
                                                 body, body_len, dec_buf, sizeof(dec_buf));
                }
            } else {
                if (!g_w.has_ptk || key_id != 0u) return;
                u32 tid_slot = (fsub & 8u) ? (u32)qos_tid : 16u;
                pn_slot = &g_w.rx_ucast_pn[tid_slot];
                pkt_pn_lo = (u32)body[0] | ((u32)body[1] << 8) |
                            ((u32)body[4] << 16) | ((u32)body[5] << 24);
                pkt_pn_hi = (u16)body[6] | ((u16)body[7] << 8);
                if (pn48_is_replay(pn_slot, pkt_pn_hi, pkt_pn_lo)) {
                    g_w.rx_decrypt_err++;
                    return;
                }
                llc_len = r8187_ccmp_decrypt(g_w.ptk + 32u /* TK */, f, hdr_len,
                                             body, body_len, dec_buf, sizeof(dec_buf));
            }
            if (llc_len == 0u) {
                g_w.rx_decrypt_err++;
                return;
            }
            /* R10: Advance 48-bit PN/TSC watermark ONLY after AEAD/Michael MIC verification succeeded */
            pn_slot->valid = 1u;
            pn_slot->hi    = pkt_pn_hi;
            pn_slot->lo    = pkt_pn_lo;
        } else if (g_w.target_sec == WIFI_SEC_WEP) {
            llc_len = r8187_wep_decrypt(g_w.active_prof.key, g_w.active_prof.key_len,
                                        body, body_len, dec_buf, sizeof(dec_buf));
            if (llc_len == 0u) {
                g_w.rx_decrypt_err++;
                return;
            }
        } else {
            return;
        }
        llc = dec_buf;
    } else {
        llc     = body;
        llc_len = body_len;
    }

    if (llc_len < 8u || llc[0] != 0xAAu || llc[1] != 0xAAu || llc[2] != 0x03u ||
        llc[3] != 0x00u || llc[4] != 0x00u || (llc[5] != 0x00u && llc[5] != 0xF8u))
        return;

    u16 ethertype = ((u16)llc[6] << 8) | llc[7];
    if (ethertype == 0x888Eu) {
        wifi_handle_eapol(sa, llc + 8u, llc_len - 8u);
        return;
    }

    /* Drop unencrypted user data on WEP/WPA2 links! */
    if (g_w.target_sec != WIFI_SEC_OPEN && !(fc & 0x4000u))
        return;
    if (g_w.state != WIFI_STATE_CONNECTED)
        return;

    u32 pay_len = llc_len - 8u;
    if (14u + pay_len > ETH_FRAME_MAX)
        return;

    static u8 eth_frame[ETH_FRAME_MAX];
    c_mem_copy(eth_frame + 0u,  da, 6u);
    c_mem_copy(eth_frame + 6u,  sa, 6u);
    eth_frame[12] = llc[6];
    eth_frame[13] = llc[7];
    if (pay_len)
        c_mem_copy(eth_frame + 14u, llc + 8u, pay_len);

    wifi_enqueue_rx_eth(eth_frame, 14u + pay_len);
}

/* ============================================================================
 * Worker Thread: Scanning, State Machine, Hotplug & TX Drain (PASSIVE_LEVEL)
 * ============================================================================ */
static void wifi_drain_rx_raw(void)
{
    static RX_RAW_ITEM item;
    for (;;) {
        UCHAR oirql = 0u;
        ULONG got = 0u;
        KeAcquireSpinLock(&g_w.ring_lock, &oirql);
        if (g_w.rx_raw_tail != g_w.rx_raw_head) {
            c_mem_copy(&item, &g_w.rx_raw_ring[g_w.rx_raw_tail], sizeof(item));
            g_w.rx_raw_tail = (g_w.rx_raw_tail + 1u) % RX_RAW_SLOTS;
            got = 1u;
        }
        KeReleaseSpinLock(&g_w.ring_lock, oirql);
        if (!got) break;
        wifi_process_raw_urb(item.data, item.len);
    }
}

static void wifi_drain_tx_eth(void)
{
    static ETH_FRAME_ITEM item;
    for (;;) {
        UCHAR oirql = 0u;
        ULONG got = 0u;
        KeAcquireSpinLock(&g_w.ring_lock, &oirql);
        if (g_w.tx_eth_tail != g_w.tx_eth_head) {
            c_mem_copy(&item, &g_w.tx_eth_ring[g_w.tx_eth_tail], sizeof(item));
            g_w.tx_eth_tail = (g_w.tx_eth_tail + 1u) % TX_ETH_SLOTS;
            got = 1u;
        }
        KeReleaseSpinLock(&g_w.ring_lock, oirql);
        if (!got) break;

        if (g_w.state != WIFI_STATE_CONNECTED || item.len < 14u)
            continue;

        u16 et = ((u16)item.data[12] << 8) | item.data[13];
        u8 enc = (g_w.target_sec != WIFI_SEC_OPEN) ? 1u : 0u;
        u8 rate = g_w.target_has_erp ? 8u /* 24M OFDM */ : 3u /* 11M CCK */;
        if (wifi_send_data_llc(item.data, et, item.data + 14u, item.len - 14u, enc, rate) == STATUS_SUCCESS)
            g_w.tx_pkts++;
        else
            g_w.tx_err++;
    }
}

static void wifi_run_channel_scan(const char *filter_ssid)
{
    if (!g_w.hw_started || !g_w.rf_on) return;
    u32 prev_state = g_w.state;
    u8  prev_chan  = g_w.hw.cur_channel ? g_w.hw.cur_channel : 1u;
    if (prev_state == WIFI_STATE_DISCONNECTED)
        g_w.state = WIFI_STATE_SCANNING;

    r8187_hw_set_rx_filter(&g_w.hw, 1u /* MONITOR=1 to hear all BSSIDs */);
    u8 max_ch = g_w.hw.is_sim ? 3u : 13u;
    u32 dwell = g_w.hw.is_sim ? 25u : 45u;

    for (u8 ch = 1u; ch <= max_ch && !g_w.stop_worker; ++ch) {
        r8187_hw_set_channel(&g_w.hw, ch);
        wifi_arm_rx_urb();
        wifi_send_probe_req(0);
        if (filter_ssid && filter_ssid[0])
            wifi_send_probe_req(filter_ssid);
        hw_msleep(dwell);
        wifi_drain_rx_raw();
    }

    r8187_hw_set_channel(&g_w.hw, prev_chan);
    r8187_hw_set_rx_filter(&g_w.hw, (prev_state == WIFI_STATE_CONNECTED) ? 0u : 1u);
    if (g_w.state == WIFI_STATE_SCANNING)
        g_w.state = WIFI_STATE_DISCONNECTED;
}

static void wifi_begin_connect(void)
{
    if (!g_w.hw_started || !g_w.rf_on || !g_w.active_prof.ssid[0])
        return;

    /* Find best matching BSS in cache; if missing, run an active scan first */
    WIFI_BSS_INFO *best = 0;
    for (ULONG pass = 0u; pass < 2u && !best; ++pass) {
        for (ULONG i = 0u; i < WIFI_MAX_BSS; ++i) {
            if (!g_w.bss[i].valid) continue;
            if (!wifi_streq(g_w.bss[i].ssid, g_w.active_prof.ssid)) continue;
            if (!best || g_w.bss[i].rssi_dbm > best->rssi_dbm)
                best = &g_w.bss[i];
        }
        if (!best && pass == 0u)
            wifi_run_channel_scan(g_w.active_prof.ssid);
    }

    if (!best) {
        g_w.last_reason = 0x40001u; /* SSID not found */
        g_w.state       = WIFI_STATE_DISCONNECTED;
        return;
    }

    g_w.target_chan       = (u8)best->channel;
    g_w.target_sec        = (g_w.active_prof.sec_mode == WIFI_SEC_AUTO)
                            ? (u8)best->sec_mode : g_w.active_prof.sec_mode;
    g_w.target_grp_cipher = (u8)best->group_cipher;
    if (g_w.target_sec == WIFI_SEC_WPA2_PSK &&
        g_w.target_grp_cipher != WIFI_CIPHER_CCMP &&
        g_w.target_grp_cipher != WIFI_CIPHER_TKIP) {
        g_w.last_reason = 0x40005u; /* Unsupported RSN cipher suite */
        g_w.state       = WIFI_STATE_DISCONNECTED;
        return;
    }
    g_w.target_has_erp    = best->has_erp;
    g_w.rssi_dbm          = best->rssi_dbm;
    c_mem_copy(g_w.bssid, best->bssid, 6u);

    wifi_reset_crypto_state();
    g_w.eapol_step    = 0u;
    g_w.last_reason   = 0u;
    g_w.state_ticks   = 0u;
    g_w.state_retries = 0u;

    r8187_hw_set_channel(&g_w.hw, g_w.target_chan);
    r8187_hw_set_bssid(&g_w.hw, g_w.bssid, 0u);
    r8187_hw_set_rx_filter(&g_w.hw, 1u);
    wifi_arm_rx_urb();

    g_w.state = WIFI_STATE_AUTHENTICATING;
    wifi_send_auth_seq1();
}

static void wifi_check_usb_attach(void)
{
    if (!g_w.rf_on) {
        if (g_w.hw_started) {
            r8187_hw_stop(&g_w.hw);
            g_w.hw_started   = 0u;
            g_w.rx_urb_armed = 0u;
            g_w.st_urb_armed = 0u;
            g_w.state        = WIFI_STATE_DISCONNECTED;
        }
        return;
    }

    ULONG h = Usb8089FindDevice(0x0bdau, 0x8189u, 0u);
    if (!h) {
        if (g_w.hw_started) {
            g_w.hw_started   = 0u;
            g_w.hw.usb_handle= 0u;
            g_w.rx_urb_armed = 0u;
            g_w.st_urb_armed = 0u;
            g_w.state        = WIFI_STATE_DISCONNECTED;
        }
        return;
    }

    if (!g_w.hw_started || g_w.hw.usb_handle != h) {
        g_w.hw.usb_handle = h;
        g_w.hw.is_sim     = (h & 0x80000000u) ? 1u : 0u;
        if (r8187_hw_probe_and_start(&g_w.hw) == 0) {
            g_w.hw_started     = 1u;
            g_w.rx_urb_armed   = 0u;
            g_w.st_urb_armed   = 0u;
            g_w.sim_stream_len = 0u;
            wifi_arm_rx_urb();
            if (!g_w.hw.is_sim) {
                g_w.st_urb_armed = 1u;
                if (Usb8089SubmitAsyncBulk(h, R8187B_EP_STATUS, g_w.st_urb_buf, 8u,
                                           Rtl8187StatusUrbCb, 0) != STATUS_SUCCESS) {
                    g_w.st_urb_armed = 0u;
                }
            }
        }
    }
}

static void Rtl8187WorkerThread(PVOID ctx)
{
    (void)ctx;
    ULONG idle_reconnect_ticks = 0u;

    while (!g_w.stop_worker) {
        LARGE_INTEGER li = { (ULONG)(0u - 500000u), -1 }; /* 50 ms periodic tick */
        (void)KeWaitForSingleObject(&g_w.work_event, 0u, 0, FALSE, &li);
        if (g_w.stop_worker) break;
        KeClearEvent(&g_w.work_event);

        wifi_check_usb_attach();
        wifi_arm_rx_urb();
        wifi_drain_rx_raw();

        if (g_w.disc_req_pending) {
            g_w.disc_req_pending = 0u;
            if (g_w.state >= WIFI_STATE_AUTHENTICATING)
                wifi_send_deauth();
            g_w.has_active_prof = 0u;
            wifi_reset_crypto_state();
            g_w.state           = WIFI_STATE_DISCONNECTED;
            r8187_hw_set_bssid(&g_w.hw, 0, 0u);
        }

        if (g_w.scan_req_pending) {
            g_w.scan_req_pending = 0u;
            wifi_run_channel_scan(0);
            KeSetEvent(&g_w.scan_done_event, IO_NO_INCREMENT, FALSE);
        }

        if (g_w.conn_req_pending && g_w.hw_started && g_w.rf_on) {
            g_w.conn_req_pending = 0u;
            if (g_w.state >= WIFI_STATE_AUTHENTICATING)
                wifi_send_deauth();
            c_mem_copy(&g_w.active_prof, &g_w.pending_conn, sizeof(g_w.active_prof));
            g_w.has_active_prof = 1u;
            wifi_begin_connect();
        }

        wifi_drain_rx_raw();
        wifi_drain_tx_eth();

        /* State machine retry / timeout ticks (each tick ~50 ms) */
        if (g_w.state == WIFI_STATE_AUTHENTICATING) {
            g_w.state_ticks++;
            if (g_w.state_ticks >= 10u) { /* 500 ms */
                g_w.state_ticks = 0u;
                if (++g_w.state_retries <= 4u)
                    wifi_send_auth_seq1();
                else {
                    g_w.last_reason = 0x40002u; /* Auth timeout */
                    g_w.state = WIFI_STATE_DISCONNECTED;
                }
            }
        } else if (g_w.state == WIFI_STATE_ASSOCIATING) {
            g_w.state_ticks++;
            if (g_w.state_ticks >= 10u) {
                g_w.state_ticks = 0u;
                if (++g_w.state_retries <= 4u)
                    wifi_send_assoc_req();
                else {
                    g_w.last_reason = 0x40003u; /* Assoc timeout */
                    g_w.state = WIFI_STATE_DISCONNECTED;
                }
            }
        } else if (g_w.state == WIFI_STATE_4WAY_HS) {
            g_w.state_ticks++;
            if (g_w.state_ticks >= 80u) { /* 4.0 s */
                wifi_send_deauth();
                g_w.last_reason = 0x40004u; /* 4-Way Handshake timeout (wrong passphrase?) */
                g_w.state = WIFI_STATE_DISCONNECTED;
            }
        } else if (g_w.state == WIFI_STATE_DISCONNECTED && g_w.has_active_prof &&
                   g_w.hw_started && g_w.rf_on && g_w.last_reason != 0x40004u) {
            /* Automatic roam / reconnect every ~5 seconds if AP rebooted */
            if (++idle_reconnect_ticks >= 100u) {
                idle_reconnect_ticks = 0u;
                wifi_begin_connect();
            }
        } else {
            idle_reconnect_ticks = 0u;
        }
    }

    PsTerminateSystemThread(STATUS_SUCCESS);
}

/* ============================================================================
 * NDIS 3.0 Miniport Handlers & Timer DPC (MiniportBlock->Lock Held!)
 * ============================================================================ */
static void Rtl8187TimerDpc(PVOID sys1, PVOID ctx, PVOID sys2, PVOID sys3)
{
    (void)sys1; (void)ctx; (void)sys2; (void)sys3;
    if (!g_w.miniport_handle || g_w.stop_worker)
        return;

    PVOID eth_db = *(PVOID *)((UCHAR *)g_w.miniport_handle + 0xd8u);
    BOOLEAN indicated = FALSE;
    static ETH_FRAME_ITEM item;

    for (ULONG budget = 0u; budget < 16u; ++budget) {
        UCHAR oirql = 0u;
        ULONG got = 0u;
        KeAcquireSpinLock(&g_w.ring_lock, &oirql);
        if (g_w.rx_eth_tail != g_w.rx_eth_head) {
            c_mem_copy(&item, &g_w.rx_eth_ring[g_w.rx_eth_tail], sizeof(item));
            g_w.rx_eth_tail = (g_w.rx_eth_tail + 1u) % RX_ETH_SLOTS;
            got = 1u;
        } else {
            g_w.rx_timer_armed = 0u;
        }
        KeReleaseSpinLock(&g_w.ring_lock, oirql);

        if (!got) break;
        if (eth_db && item.len >= 14u) {
            ULONG plen = item.len - 14u;
            g_w.cur_rx_frame = item.data;
            g_w.cur_rx_len   = item.len;
            g_w.rx_pkts++;
            EthFilterDprIndicateReceive(eth_db, &g_w, item.data, item.data, 14u,
                                        item.data + 14u, plen, plen);
            indicated = TRUE;
            g_w.cur_rx_frame = 0;
            g_w.cur_rx_len   = 0u;
        }
    }

    if (indicated && eth_db)
        EthFilterDprIndicateReceiveComplete(eth_db);

    /* In QEMU simulation mode, keep gentle 10ms RX poll alive when FTDI was idle */
    if (g_w.hw_started && g_w.hw.is_sim && g_w.rf_on && !g_w.stop_worker) {
        wifi_arm_rx_urb();
        UCHAR oirql = 0u;
        u8 rearm = 0u;
        KeAcquireSpinLock(&g_w.ring_lock, &oirql);
        if (!g_w.rx_timer_armed) {
            g_w.rx_timer_armed = 1u;
            rearm = 1u;
        }
        KeReleaseSpinLock(&g_w.ring_lock, oirql);
        if (rearm)
            NdisSetTimer(&g_w.rx_timer, 10u);
    }
}

static BOOLEAN Rtl8187CheckForHang(NDIS_HANDLE ctx) { (void)ctx; return FALSE; }

static NDIS_STATUS Rtl8187TransferData(NDIS_PACKET *packet, UINT *bytes_transferred,
                                       NDIS_HANDLE ctx, NDIS_HANDLE rx_ctx,
                                       UINT byte_offset, UINT bytes_to_copy)
{
    (void)ctx; (void)rx_ctx;
    *bytes_transferred = 0u;
    if (!g_w.cur_rx_frame || g_w.cur_rx_len <= 14u)
        return NDIS_STATUS_FAILURE;

    ULONG avail = g_w.cur_rx_len - 14u;
    if (byte_offset >= avail)
        return NDIS_STATUS_SUCCESS;
    if (bytes_to_copy > avail - byte_offset)
        bytes_to_copy = avail - byte_offset;

    const UCHAR *src = g_w.cur_rx_frame + 14u + byte_offset;
    ULONG copied = 0u;
    NDIS_BUFFER *buf = packet->Head;
    while (buf && copied < bytes_to_copy) {
        PVOID va = 0;
        UINT blen = 0u;
        NdisQueryBuffer(buf, &va, &blen);
        ULONG chunk = bytes_to_copy - copied;
        if (chunk > blen) chunk = blen;
        if (va && chunk) {
            c_mem_copy(va, src + copied, chunk);
            copied += chunk;
        }
        buf = buf->Next;
    }
    *bytes_transferred = copied;
    return NDIS_STATUS_SUCCESS;
}

static NDIS_STATUS Rtl8187Send(NDIS_HANDLE ctx, NDIS_PACKET *packet, UINT flags)
{
    (void)ctx; (void)flags;
    if (g_w.state != WIFI_STATE_CONNECTED)
        return NDIS_STATUS_SUCCESS; /* Silently drop pre-link frames so TCP/ARP retries cleanly */

    UCHAR oirql = 0u;
    KeAcquireSpinLock(&g_w.ring_lock, &oirql);
    ULONG nxt = (g_w.tx_eth_head + 1u) % TX_ETH_SLOTS;
    if (nxt == g_w.tx_eth_tail) {
        KeReleaseSpinLock(&g_w.ring_lock, oirql);
        g_w.tx_err++;
        return NDIS_STATUS_RESOURCES;
    }

    ETH_FRAME_ITEM *slot = &g_w.tx_eth_ring[g_w.tx_eth_head];
    ULONG total = 0u;
    NDIS_BUFFER *buf = packet->Head;
    while (buf) {
        PVOID va = 0;
        UINT blen = 0u;
        NdisQueryBuffer(buf, &va, &blen);
        if (va && blen) {
            if (total + blen > 1514u)
                blen = 1514u - total;
            c_mem_copy(slot->data + total, va, blen);
            total += blen;
        }
        buf = buf->Next;
    }
    slot->len = total;
    g_w.tx_eth_head = nxt;
    KeReleaseSpinLock(&g_w.ring_lock, oirql);

    KeSetEvent(&g_w.work_event, IO_NO_INCREMENT, FALSE);
    return NDIS_STATUS_SUCCESS;
}

static const ULONG g_wifi_oids[] = {
    0x00010101u, 0x00010102u, 0x00010103u, 0x00010104u, 0x00010105u,
    0x00010106u, 0x00010107u, 0x00010108u, 0x00010109u, 0x0001010Au,
    0x0001010Bu, 0x0001010Cu, 0x0001010Du, 0x0001010Eu, 0x0001010Fu,
    0x00010110u, 0x00010111u, 0x00010112u, 0x00010113u, 0x00020101u,
    0x00020102u, 0x00020103u, 0x00020104u, 0x00020105u, 0x01010101u,
    0x01010102u, 0x01010103u, 0x01010104u, 0x01020101u, 0x01020102u,
    0x01020103u
};

static const char g_wifi_desc[] = "Realtek RTL8187B Wireless LAN (8089B)";

static NDIS_STATUS Rtl8187QueryInformation(NDIS_HANDLE ctx, ULONG oid, PVOID buf,
                                           ULONG buf_len, ULONG *written, ULONG *needed)
{
    (void)ctx;
    ULONG tmp = 0u;
    const void *src = &tmp;
    ULONG len = 4u;

    switch (oid) {
    case 0x00010101u: src = g_wifi_oids; len = sizeof(g_wifi_oids); break;
    case 0x00010102u: tmp = 0u; break;
    case 0x00010103u:
    case 0x00010104u: tmp = NdisMedium802_3; break;
    case 0x00010105u:
    case 0x00010106u: tmp = 1500u; break;
    case 0x00010107u: tmp = 540000u; break; /* 54 Mbps in 100 bps units */
    case 0x00010108u: tmp = TX_ETH_SLOTS * 1514u; break;
    case 0x00010109u: tmp = RX_ETH_SLOTS * 1514u; break;
    case 0x0001010Au:
    case 0x0001010Bu: tmp = 1514u; break;
    case 0x0001010Cu: tmp = 0x00000BDAu; break;
    case 0x0001010Du: src = g_wifi_desc; len = sizeof(g_wifi_desc); break;
    case 0x0001010Eu: tmp = g_w.packet_filter; break;
    case 0x0001010Fu: tmp = g_w.lookahead; break;
    case 0x00010110u: tmp = 0x0300u; len = 2u; break;
    case 0x00010111u: tmp = 1514u; break;
    case 0x00010112u: tmp = 0u; break;
    case 0x00010113u: tmp = 0x0000000Du; break;
    case 0x00020101u: tmp = g_w.tx_pkts; break;
    case 0x00020102u: tmp = g_w.rx_pkts; break;
    case 0x00020103u: tmp = g_w.tx_err; break;
    case 0x00020104u: tmp = g_w.rx_err; break;
    case 0x00020105u: tmp = 0u; break;
    case 0x01010101u:
    case 0x01010102u: src = g_w.hw.mac; len = 6u; break;
    case 0x01010103u: len = 0u; break;
    case 0x01010104u: tmp = 32u; break;
    case 0x01020101u:
    case 0x01020102u:
    case 0x01020103u: tmp = 0u; break;
    default:
        *written = 0u; *needed = 0u;
        return NDIS_STATUS_INVALID_OID;
    }

    if (buf_len < len) {
        *written = 0u; *needed = len;
        return NDIS_STATUS_BUFFER_TOO_SHORT;
    }
    if (len) c_mem_copy(buf, src, len);
    *written = len; *needed = 0u;
    return NDIS_STATUS_SUCCESS;
}

static NDIS_STATUS Rtl8187SetInformation(NDIS_HANDLE ctx, ULONG oid, PVOID buf,
                                         ULONG buf_len, ULONG *read_out, ULONG *needed)
{
    (void)ctx;
    switch (oid) {
    case 0x0001010Eu:
        if (buf_len < 4u) { *needed = 4u; return NDIS_STATUS_INVALID_LENGTH; }
        g_w.packet_filter = *(ULONG *)buf;
        *read_out = 4u; *needed = 0u;
        return NDIS_STATUS_SUCCESS;
    case 0x0001010Fu:
        if (buf_len < 4u) { *needed = 4u; return NDIS_STATUS_INVALID_LENGTH; }
        g_w.lookahead = *(ULONG *)buf;
        *read_out = 4u; *needed = 0u;
        return NDIS_STATUS_SUCCESS;
    case 0x00010112u:
    case 0x01010103u:
        *read_out = buf_len; *needed = 0u;
        return NDIS_STATUS_SUCCESS;
    default:
        *read_out = 0u; *needed = 0u;
        return NDIS_STATUS_INVALID_OID;
    }
}

static NDIS_STATUS Rtl8187Reset(BOOLEAN *addr_reset, NDIS_HANDLE ctx)
{
    (void)ctx;
    *addr_reset = FALSE;
    return NDIS_STATUS_SUCCESS;
}

static void Rtl8187Halt(NDIS_HANDLE ctx)
{
    (void)ctx;
    g_w.stop_worker = 1u;
    BOOLEAN cancelled = FALSE;
    if (g_w.miniport_handle)
        NdisMCancelTimer(&g_w.rx_timer, &cancelled);
    KeSetEvent(&g_w.work_event, IO_NO_INCREMENT, FALSE);
    /* R06: Deterministically wait for worker ETHREAD termination before tearing down USB/MMIO */
    if (g_w.worker_thread_obj) {
        KeWaitForSingleObject(g_w.worker_thread_obj, 0u, 0, FALSE, 0);
        ObDereferenceObject(g_w.worker_thread_obj);
        g_w.worker_thread_obj = 0;
    }
    if (g_w.hw_started) {
        r8187_hw_stop(&g_w.hw);
        g_w.hw_started = 0u;
    }
    hw_msleep(15u); /* Allow USB8089 IAA/SOF reap to drain any cancelled pipes */
    if (g_w.ec_io) {
        MmUnmapIoSpace((PVOID)g_w.ec_io, 16u);
        g_w.ec_io = 0;
    }
    g_w.miniport_handle = 0;
}

static NDIS_STATUS Rtl8187Initialize(NDIS_STATUS *open_err, UINT *selected_medium,
                                     UINT *medium_array, UINT medium_count,
                                     NDIS_HANDLE miniport_handle, NDIS_HANDLE cfg_handle)
{
    (void)cfg_handle;
    *open_err = NDIS_STATUS_SUCCESS;

    UINT i;
    for (i = 0u; i < medium_count; ++i) {
        if (medium_array[i] == NdisMedium802_3) break;
    }
    if (i == medium_count)
        return NDIS_STATUS_UNSUPPORTED_MEDIA;
    *selected_medium = i;

    g_w.miniport_handle = miniport_handle;
    g_w.lookahead       = 1500u;
    g_w.rf_on           = 1u;
    g_w.hw.mac[0] = 0x02u; g_w.hw.mac[1] = 0x80u; g_w.hw.mac[2] = 0x89u;
    g_w.hw.mac[3] = 0x81u; g_w.hw.mac[4] = 0x87u; g_w.hw.mac[5] = 0x01u;

    /* Map KB3310B EC I/O (0x1fd00380) and load saved RF/Wi-Fi profile */
    PHYSICAL_ADDRESS ec_phys = { 0x1fd00380u, 0 };
    g_w.ec_io = (volatile UCHAR *)MmMapIoSpace(ec_phys, 16u, 0u);
    if (g_w.ec_io) {
        u8 b = ec_raw_read(g_w.ec_io, EC_REG_BRIGHTNESS);
        u8 t = ec_raw_read(g_w.ec_io, EC_REG_TEMP);
        if (b != 0xffu || t != 0xffu)
            g_w.ec_present = 1u;
    }

    wifi_load_registry_settings();

    if (g_w.ec_present) {
        if (g_w.rf_on) {
            if (ec_raw_read(g_w.ec_io, EC_REG_WLAN) == 0u)
                ec_raw_write(g_w.ec_io, EC_REG_WLAN, 1u);
        } else {
            ec_raw_write(g_w.ec_io, EC_REG_WLAN, 0u);
        }
    }

    /* Wait up to 1.5s at PASSIVE_LEVEL for USB8089 PollThread to enumerate 0bda:8189
     * so TCPIP.SYS receives the true hardware EEPROM MAC address immediately. */
    if (g_w.rf_on) {
        for (ULONG w = 0u; w < 30u; ++w) {
            wifi_check_usb_attach();
            if (g_w.hw_started) break;
            hw_msleep(50u);
        }
    }

    NdisMSetAttributes(miniport_handle, &g_w, FALSE, NdisInterfacePci);
    NdisMInitializeTimer(&g_w.rx_timer, miniport_handle, (PVOID)Rtl8187TimerDpc, &g_w);

    if (g_w.hw_started && g_w.hw.is_sim) {
        g_w.rx_timer_armed = 1u;
        NdisSetTimer(&g_w.rx_timer, 10u);
    }

    HANDLE th = 0;
    NTSTATUS tst = PsCreateSystemThread(&th, 0x001fffffu, 0, 0, 0,
                                        (PVOID)Rtl8187WorkerThread, 0);
    if (tst != STATUS_SUCCESS || !th) {
        Rtl8187Halt(&g_w);
        return NDIS_STATUS_RESOURCES;
    }
    (void)ObReferenceObjectByHandle(th, 0x001fffffu, 0, 0, &g_w.worker_thread_obj, 0);
    ZwClose(th);
    if (g_w.conn_req_pending)
        KeSetEvent(&g_w.work_event, IO_NO_INCREMENT, FALSE);

    return NDIS_STATUS_SUCCESS;
}

/* ============================================================================
 * Sideband Control Device \Device\RTL8187B (\\.\RTL8187B) Dispatchers
 * ============================================================================ */
static NTSTATUS wifi_complete_irp(PVOID irp, NTSTATUS st, ULONG info)
{
    UCHAR *b = (UCHAR *)irp;
    *(NTSTATUS *)(b + 0x18u) = st;
    *(ULONG *)(b + 0x1cu)    = info;
    IofCompleteRequest(irp, IO_NO_INCREMENT);
    return st;
}

static NTSTATUS WifiDispatchCreate(PVOID dev_obj, PVOID irp)
{
    if (dev_obj == g_w.ctl_dev_obj)
        return wifi_complete_irp(irp, STATUS_SUCCESS, 0u);
    return g_w.orig_create ? g_w.orig_create(dev_obj, irp)
                           : wifi_complete_irp(irp, STATUS_INVALID_DEVICE_REQUEST, 0u);
}

static NTSTATUS WifiDispatchClose(PVOID dev_obj, PVOID irp)
{
    if (dev_obj == g_w.ctl_dev_obj)
        return wifi_complete_irp(irp, STATUS_SUCCESS, 0u);
    return g_w.orig_close ? g_w.orig_close(dev_obj, irp)
                          : wifi_complete_irp(irp, STATUS_INVALID_DEVICE_REQUEST, 0u);
}

static NTSTATUS WifiDispatchIoctl(PVOID dev_obj, PVOID irp)
{
    if (dev_obj != g_w.ctl_dev_obj) {
        return g_w.orig_ioctl ? g_w.orig_ioctl(dev_obj, irp)
                              : wifi_complete_irp(irp, STATUS_INVALID_DEVICE_REQUEST, 0u);
    }

    UCHAR *irp_b  = (UCHAR *)irp;
    UCHAR *stack  = *(UCHAR **)(irp_b + 0x60u);
    ULONG out_len = *(ULONG *)(stack + 0x04u);
    ULONG in_len  = *(ULONG *)(stack + 0x08u);
    ULONG code    = *(ULONG *)(stack + 0x0cu);
    PVOID buf     = *(PVOID *)(irp_b + 0x0cu);

    switch (code) {
    case IOCTL_WIFI_GET_STATUS: {
        if (!buf || out_len < sizeof(WIFI_STATUS_OUT))
            return wifi_complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u);
        WIFI_STATUS_OUT *o = (WIFI_STATUS_OUT *)buf;
        c_mem_zero(o, sizeof(*o));
        o->version        = 0x00010000u;
        o->usb_present    = g_w.hw_started ? 1u : 0u;
        o->is_sim         = g_w.hw.is_sim;
        o->ec_present     = g_w.ec_present;
        o->rf_on          = g_w.ec_present ? (ec_raw_read(g_w.ec_io, EC_REG_WLAN) ? 1u : 0u) : g_w.rf_on;
        o->state          = g_w.state;
        o->sec_mode       = g_w.target_sec;
        o->group_cipher   = g_w.target_grp_cipher;
        o->cur_channel    = g_w.hw.cur_channel;
        o->rssi_dbm       = g_w.rssi_dbm;
        o->eapol_step     = g_w.eapol_step;
        o->last_reason    = g_w.last_reason;
        o->saved_valid    = g_w.saved_valid;
        c_mem_copy(o->mac,   g_w.hw.mac, 6u);
        c_mem_copy(o->bssid, g_w.bssid,  6u);
        c_mem_copy(o->ssid,  g_w.active_prof.ssid, 36u);
        o->tx_pkts        = g_w.tx_pkts;
        o->rx_pkts        = g_w.rx_pkts;
        o->tx_err         = g_w.tx_err;
        o->rx_err         = g_w.rx_err;
        o->rx_beacons     = g_w.rx_beacons;
        o->rx_decrypt_err = g_w.rx_decrypt_err;
        return wifi_complete_irp(irp, STATUS_SUCCESS, sizeof(WIFI_STATUS_OUT));
    }

    case IOCTL_WIFI_SCAN: {
        ULONG need = sizeof(WIFI_BSS_INFO) * WIFI_MAX_BSS;
        if (!buf || out_len < need)
            return wifi_complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u);
        ULONG do_active = (in_len >= 4u) ? *(ULONG *)buf : 1u;
        if (do_active && g_w.hw_started && g_w.rf_on) {
            c_mem_zero(g_w.bss, sizeof(g_w.bss));
            KeClearEvent(&g_w.scan_done_event);
            g_w.scan_req_pending = 1u;
            KeSetEvent(&g_w.work_event, IO_NO_INCREMENT, FALSE);
            LARGE_INTEGER li = { (ULONG)(0u - 35000000u), -1 }; /* 3.5 s max wait */
            (void)KeWaitForSingleObject(&g_w.scan_done_event, 0u, 0, FALSE, &li);
        }
        /* Copy and sort descending by RSSI */
        WIFI_BSS_INFO *out = (WIFI_BSS_INFO *)buf;
        c_mem_copy(out, g_w.bss, need);
        for (ULONG a = 0u; a < WIFI_MAX_BSS; ++a) {
            for (ULONG b = a + 1u; b < WIFI_MAX_BSS; ++b) {
                int swap = 0;
                if (!out[a].valid && out[b].valid) swap = 1;
                else if (out[a].valid && out[b].valid && out[b].rssi_dbm > out[a].rssi_dbm) swap = 1;
                if (swap) {
                    WIFI_BSS_INFO tmp;
                    c_mem_copy(&tmp, &out[a], sizeof(tmp));
                    c_mem_copy(&out[a], &out[b], sizeof(tmp));
                    c_mem_copy(&out[b], &tmp, sizeof(tmp));
                }
            }
        }
        return wifi_complete_irp(irp, STATUS_SUCCESS, need);
    }

    case IOCTL_WIFI_CONNECT: {
        if (!buf || in_len < sizeof(WIFI_CONNECT_REQ))
            return wifi_complete_irp(irp, STATUS_INVALID_PARAMETER, 0u);
        c_mem_copy(&g_w.pending_conn, buf, sizeof(WIFI_CONNECT_REQ));
        g_w.pending_conn.ssid[35] = 0;
        g_w.last_reason      = 0u;
        g_w.conn_req_pending = 1u;
        KeSetEvent(&g_w.work_event, IO_NO_INCREMENT, FALSE);
        return wifi_complete_irp(irp, STATUS_SUCCESS, 0u);
    }

    case IOCTL_WIFI_DISCONNECT: {
        g_w.disc_req_pending = 1u;
        KeSetEvent(&g_w.work_event, IO_NO_INCREMENT, FALSE);
        return wifi_complete_irp(irp, STATUS_SUCCESS, 0u);
    }

    case IOCTL_WIFI_RF_CTRL: {
        if (!buf || in_len < 4u)
            return wifi_complete_irp(irp, STATUS_INVALID_PARAMETER, 0u);
        ULONG cmd = *(ULONG *)buf;
        if (cmd == 0u || cmd == 1u) {
            g_w.rf_on = (u8)cmd;
            if (g_w.ec_present)
                ec_raw_write(g_w.ec_io, EC_REG_WLAN, g_w.rf_on);
            ULONG v = g_w.rf_on;
            RtlCreateRegistryKey(RTL_REGISTRY_ABSOLUTE, g_reg_svc_abs_w);
            RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, g_reg_svc_abs_w,
                                  g_val_rf_w, REG_DWORD, &v, 4u);
            KeSetEvent(&g_w.work_event, IO_NO_INCREMENT, FALSE);
        }
        if (out_len >= 4u) {
            *(ULONG *)buf = g_w.ec_present ? (ec_raw_read(g_w.ec_io, EC_REG_WLAN) ? 1u : 0u) : g_w.rf_on;
            return wifi_complete_irp(irp, STATUS_SUCCESS, 4u);
        }
        return wifi_complete_irp(irp, STATUS_SUCCESS, 0u);
    }

    case IOCTL_WIFI_PROFILE: {
        if (!buf || in_len < 4u)
            return wifi_complete_irp(irp, STATUS_INVALID_PARAMETER, 0u);
        ULONG cmd = *(ULONG *)buf;
        NTSTATUS st = wifi_save_profile_to_registry((cmd == 1u) ? 1u : 0u);
        return wifi_complete_irp(irp, st, 0u);
    }

    default:
        return wifi_complete_irp(irp, STATUS_INVALID_DEVICE_REQUEST, 0u);
    }
}

ULONG DriverEntry(PVOID driver_obj, PVOID reg_path)
{
    c_mem_zero(&g_w, sizeof(g_w));
    g_w.driver_obj = driver_obj;
    g_w.rf_on      = 1u;
    g_w.rssi_dbm   = -100;

    KeInitializeSpinLock(&g_w.ring_lock);
    KeInitializeSpinLock(&g_r8187_ec_fallback_lock);
    KeInitializeEvent(&g_w.work_event, 0u /* NotificationEvent */, FALSE);
    KeInitializeEvent(&g_w.scan_done_event, 0u /* NotificationEvent */, FALSE);

    NDIS_HANDLE wrapper = 0;
    NdisInitializeWrapper(&wrapper, driver_obj, reg_path, 0);

    NDIS30_MINIPORT_CHARACTERISTICS ch;
    c_mem_zero(&ch, sizeof(ch));
    ch.MajorNdisVersion        = 3u;
    ch.MinorNdisVersion        = 0u;
    ch.CheckForHangHandler     = (PVOID)Rtl8187CheckForHang;
    ch.HaltHandler             = (PVOID)Rtl8187Halt;
    ch.InitializeHandler       = (PVOID)Rtl8187Initialize;
    ch.QueryInformationHandler = (PVOID)Rtl8187QueryInformation;
    ch.ResetHandler            = (PVOID)Rtl8187Reset;
    ch.SendHandler             = (PVOID)Rtl8187Send;
    ch.SetInformationHandler   = (PVOID)Rtl8187SetInformation;
    ch.TransferDataHandler     = (PVOID)Rtl8187TransferData;

    NDIS_STATUS st = NdisMRegisterMiniport(wrapper, &ch, sizeof(ch));
    if (st != NDIS_STATUS_SUCCESS) {
        NdisTerminateWrapper(wrapper, 0);
        return st;
    }

    /* Hook DriverObject->MajorFunction AFTER NdisMRegisterMiniport so NDIS device IRPs pass
     * straight through to NdisMDummyIrpHandler while \\.\RTL8187B serves WIFICTL.EXE! */
    UNICODE_STRING u_dev, u_sym;
    make_ustr(&u_dev, g_ctl_dev_w);
    make_ustr(&u_sym, g_ctl_sym_w);
    if (IoCreateDevice(driver_obj, 0u, &u_dev, FILE_DEVICE_UNKNOWN,
                       0u, FALSE, &g_w.ctl_dev_obj) == STATUS_SUCCESS) {
        *(ULONG *)((UCHAR *)g_w.ctl_dev_obj + 0x1cu) |= DO_BUFFERED_IO;
        IoCreateSymbolicLink(&u_sym, &u_dev);

        UCHAR *drv = (UCHAR *)driver_obj;
        g_w.orig_create = *(DRIVER_DISPATCH_FN *)(drv + 0x38u + IRP_MJ_CREATE * 4u);
        g_w.orig_close  = *(DRIVER_DISPATCH_FN *)(drv + 0x38u + IRP_MJ_CLOSE * 4u);
        g_w.orig_ioctl  = *(DRIVER_DISPATCH_FN *)(drv + 0x38u + IRP_MJ_DEVICE_CONTROL * 4u);
        *(PVOID *)(drv + 0x38u + IRP_MJ_CREATE * 4u)         = (PVOID)WifiDispatchCreate;
        *(PVOID *)(drv + 0x38u + IRP_MJ_CLOSE * 4u)          = (PVOID)WifiDispatchClose;
        *(PVOID *)(drv + 0x38u + IRP_MJ_DEVICE_CONTROL * 4u) = (PVOID)WifiDispatchIoctl;
    }

    return NDIS_STATUS_SUCCESS;
}

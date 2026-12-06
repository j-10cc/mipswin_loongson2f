/* USB8089.SYS — Native MIPS USB 1.1/2.0 Stack for Windows NT 3.51 on Lemote Yeeloong 8089B
 * Common NT 3.51 MIPS ABI definitions, resident ELF black-box link, hardware constants & IOCTLs.
 */
#ifndef USB8089_DEFS_H
#define USB8089_DEFS_H

#include <stdint.h>

typedef uint8_t  UCHAR, BOOLEAN;
typedef int8_t   CHAR;
typedef uint16_t USHORT, WCHAR;
typedef int16_t  SHORT;
typedef uint32_t ULONG, NTSTATUS, KSPIN_LOCK;
typedef int32_t  LONG;
typedef uint64_t ULONGLONG;
typedef int64_t  LONGLONG;
typedef void    *PVOID, *HANDLE;

typedef struct __attribute__((aligned(8))) {
    ULONG LowPart;
    LONG  HighPart;
} PHYSICAL_ADDRESS, LARGE_INTEGER;

typedef struct {
    USHORT Length;
    USHORT MaximumLength;
    WCHAR *Buffer;
} UNICODE_STRING;

/* Opaque kernel synchronization objects (generously sized for NT 3.51 MIPS) */
typedef struct __attribute__((aligned(8))) { ULONG opaque[8];  } KEVENT_BUF;
typedef struct __attribute__((aligned(8))) { ULONG opaque[16]; } KDPC_BUF;
typedef struct __attribute__((aligned(8))) { ULONG opaque[16]; } KTIMER_BUF;

#define TRUE  1u
#define FALSE 0u

/* NTSTATUS codes */
#define STATUS_SUCCESS                   0x00000000u
#define STATUS_PENDING                   0x00000103u
#define STATUS_VERIFY_REQUIRED           0x80000016u
#define STATUS_UNSUCCESSFUL              0xC0000001u
#define STATUS_NOT_IMPLEMENTED           0xC0000002u
#define STATUS_INVALID_PARAMETER         0xC000000Du
#define STATUS_NO_SUCH_DEVICE            0xC000000Eu
#define STATUS_INVALID_DEVICE_REQUEST    0xC0000010u
#define STATUS_WRONG_VOLUME              0xC0000012u
#define STATUS_NO_MEDIA_IN_DEVICE        0xC0000013u
#define STATUS_UNRECOGNIZED_MEDIA        0xC0000014u
#define STATUS_NONEXISTENT_SECTOR        0xC0000015u
#define STATUS_ACCESS_DENIED             0xC0000022u
#define STATUS_BUFFER_TOO_SMALL          0xC0000023u
#define STATUS_OBJECT_NAME_COLLISION     0xC0000035u
#define STATUS_SHARING_VIOLATION         0xC0000043u
#define STATUS_DELETE_PENDING            0xC0000056u
#define STATUS_INSUFFICIENT_RESOURCES    0xC000009Au
#define STATUS_MEDIA_WRITE_PROTECTED     0xC00000A2u
#define STATUS_IO_TIMEOUT                0xC00000B5u
#define STATUS_DEVICE_NOT_CONNECTED      0xC000009Du
#define STATUS_IO_DEVICE_ERROR           0xC0000185u

/* Device types, characteristics, and flags */
#define FILE_DEVICE_DISK                 0x00000007u
#define FILE_DEVICE_KEYBOARD             0x0000000Bu
#define FILE_DEVICE_MOUSE                0x0000000Fu
#define FILE_DEVICE_UNKNOWN              0x00000022u

#define FILE_REMOVABLE_MEDIA             0x00000001u
#define DO_VERIFY_VOLUME                 0x00000002u
#define DO_BUFFERED_IO                   0x00000004u
#define DO_DIRECT_IO                     0x00000010u
#define SL_OVERRIDE_VERIFY_VOLUME        0x02u

#define IO_NO_INCREMENT                  0
#define IO_DISK_INCREMENT                1
#define IO_KEYBOARD_INCREMENT            6
#define IO_MOUSE_INCREMENT               6

/* MajorFunction indices (DriverObject + 0x38 + idx * 4) */
#define IRP_MJ_CREATE                    0x00u
#define IRP_MJ_CLOSE                     0x02u
#define IRP_MJ_READ                      0x03u
#define IRP_MJ_WRITE                     0x04u
#define IRP_MJ_FLUSH_BUFFERS             0x09u
#define IRP_MJ_DEVICE_CONTROL            0x0Eu
#define IRP_MJ_INTERNAL_DEVICE_CONTROL   0x0Fu
#define IRP_MJ_SHUTDOWN                  0x10u
#define IRP_MJ_CLEANUP                   0x12u

/* Registry constants */
#define RTL_REGISTRY_ABSOLUTE            0u
#define RTL_REGISTRY_DEVICEMAP           4u
#define REG_SZ                           1u
#define REG_DWORD                        4u

typedef struct {
    ULONG           Length;
    HANDLE          RootDirectory;
    UNICODE_STRING *ObjectName;
    ULONG           Attributes;
    PVOID           SecurityDescriptor;
    PVOID           SecurityQualityOfService;
} OBJECT_ATTRIBUTES_USB;

/* Disk & NT 4.0 Storage IOCTLs (verified against NT 4.0 FASTFAT.SYS & <ntddstor.h>) */
#define IOCTL_DISK_GET_DRIVE_GEOMETRY    0x00070000u
#define IOCTL_DISK_IS_WRITABLE           0x00070024u
#define IOCTL_DISK_GET_PARTITION_INFO    0x00074004u
#define IOCTL_DISK_GET_MEDIA_TYPES       0x00070c00u
#define IOCTL_DISK_CHECK_VERIFY          0x00074800u
#define IOCTL_DISK_MEDIA_REMOVAL         0x00074804u
#define IOCTL_DISK_EJECT_MEDIA           0x00074808u
#define IOCTL_STORAGE_GET_MEDIA_TYPES    0x002D0C00u
#define IOCTL_STORAGE_CHECK_VERIFY       0x002D4800u
#define IOCTL_STORAGE_MEDIA_REMOVAL      0x002D4804u
#define IOCTL_STORAGE_EJECT_MEDIA        0x002D4808u
#define IOCTL_STORAGE_LOAD_MEDIA         0x002D480Cu

/* Mouse & Keyboard Internal/Public IOCTLs (verified against I8042PRT.SYS & MOUCLASS.SYS) */
#define IOCTL_KEYBOARD_QUERY_ATTRIBUTES  0x000B0000u
#define IOCTL_KEYBOARD_SET_TYPEMATIC     0x000B0004u
#define IOCTL_KEYBOARD_SET_INDICATORS    0x000B0008u
#define IOCTL_KEYBOARD_QUERY_TYPEMATIC   0x000B0020u
#define IOCTL_KEYBOARD_QUERY_INDICATORS  0x000B0040u
#define IOCTL_KEYBOARD_QUERY_INDICATOR_TRANSLATION 0x000B0080u

#define IOCTL_INTERNAL_KEYBOARD_CONNECT    0x000B0203u
#define IOCTL_INTERNAL_KEYBOARD_DISCONNECT 0x000B0403u
#define IOCTL_INTERNAL_KEYBOARD_ENABLE     0x000B0803u
#define IOCTL_INTERNAL_KEYBOARD_DISABLE    0x000B1003u

#define IOCTL_MOUSE_QUERY_ATTRIBUTES       0x000F0000u
#define IOCTL_INTERNAL_MOUSE_CONNECT       0x000F0203u
#define IOCTL_INTERNAL_MOUSE_DISCONNECT    0x000F0403u
#define IOCTL_INTERNAL_MOUSE_ENABLE        0x000F0803u
#define IOCTL_INTERNAL_MOUSE_DISABLE       0x000F1003u

/* USB8089.SYS Management IOCTLs (\Device\USB8089, \\.\USB8089) */
#define IOCTL_USB8089_GET_STATUS         0x80002400u
#define IOCTL_USB8089_GET_DEVICES        0x80002404u
#define IOCTL_USB8089_SET_MODE           0x80002408u
#define IOCTL_USB8089_RESCAN             0x8000240Cu
#define IOCTL_USB8089_EJECT_SLOT         0x80002410u
#define IOCTL_USB8089_RAW_READ           0x80002414u
#define IOCTL_USB8089_RAW_WRITE          0x80002418u
#define IOCTL_USB8089_GET_SLOTS          0x8000241Cu
#define IOCTL_USB8089_GET_HID_INFO       0x80002420u
#define IOCTL_USB8089_DIAG_CTRL          0x80002424u
#define IOCTL_USB8089_WAIT_VOL_CHANGE    0x80002428u
#define IOCTL_USB8089_FLUSH_SLOT         0x8000242Cu
#define IOCTL_USB8089_VOL_LOCK           0x80002430u
#define IOCTL_USB8089_VOL_UNLOCK         0x80002434u
#ifdef NT4_TEST_INJECT
#define IOCTL_USB8089_MSC_INJECT         0x80002438u
#endif
#define IOCTL_USB8089_GET_COUNTERS       0x8000243Cu

/* Shared Resident ELF Watchdog & CS5536 Handoff Page at KSEG1 0xa02ff000 */
#define M0_DIAG_MAGIC_VAL                0x44494147u
#define M0_DIAG_KSEG1_BASE               0xa02ff000u

typedef struct {
    volatile ULONG magic;
    volatile ULONG version;
    volatile ULONG nt_base;
    volatile ULONG hal_base;
    volatile ULONG usb_base;
    volatile ULONG usb_size;
    volatile ULONG sm712_vram_kseg1;
    volatile ULONG ip7_ticks;
    volatile ULONG ip6_irqs;
    volatile ULONG ip2_irqs;
    volatile ULONG last_irq_vec;
    volatile ULONG storm_events;
    volatile ULONG storm_last_bit;
    volatile ULONG high_irql_streak;
    volatile ULONG max_irql_streak;
    volatile ULONG last_epc;
    volatile ULONG last_ra;
    volatile ULONG last_sp;
    volatile ULONG last_sr;
    volatile ULONG last_irql;
    volatile ULONG hal_breadcrumb;
    volatile ULONG usb_stage;
    volatile ULONG usb_detail;
    volatile ULONG usb_last_err;
    volatile ULONG freeze_latched;
    volatile ULONG freeze_epc;
    volatile ULONG freeze_ra;
    volatile ULONG freeze_sp;
    volatile ULONG freeze_sr;
    volatile ULONG freeze_cause;
    volatile ULONG freeze_badvaddr;
    volatile ULONG freeze_irql;
    volatile ULONG bugcheck_code;
    volatile ULONG bugcheck_p1;
    volatile ULONG bugcheck_p2;
    volatile ULONG bugcheck_p3;
    volatile ULONG manual_trigger;
    volatile ULONG cs5536_valid[2];
    UCHAR          cs5536_cfg[2][64];
} USB_M0_DIAG_SHARED;

#define USB_M0_DIAG ((USB_M0_DIAG_SHARED *)(uintptr_t)M0_DIAG_KSEG1_BASE)

static inline void usb_diag_stage(ULONG stage, ULONG detail)
{
    if (USB_M0_DIAG->magic == M0_DIAG_MAGIC_VAL) {
        USB_M0_DIAG->usb_stage  = stage;
        USB_M0_DIAG->usb_detail = detail;
    }
}

static inline void usb_diag_err(ULONG err)
{
    if (USB_M0_DIAG->magic == M0_DIAG_MAGIC_VAL)
        USB_M0_DIAG->usb_last_err = err;
}

/* Verified NT 3.51 Input Class structures */
typedef struct {
    PVOID ClassDeviceObject;
    PVOID ClassService;
} CONNECT_DATA;

typedef struct {
    USHORT UnitId;
    USHORT Flags;
    USHORT ButtonFlags;
    USHORT ButtonData;
    ULONG  RawButtons;
    LONG   LastX;
    LONG   LastY;
    ULONG  ExtraInformation;
} MOUSE_INPUT_DATA; /* 24 bytes */

typedef struct {
    USHORT UnitId;
    USHORT MakeCode;
    USHORT Flags;
    USHORT Reserved;
    ULONG  ExtraInformation;
} KEYBOARD_INPUT_DATA; /* 12 bytes */

typedef void (*PSERVICE_CALLBACK_ROUTINE)(PVOID ClassDeviceObject,
                                          PVOID InputDataStart,
                                          PVOID InputDataEnd,
                                          ULONG *InputDataConsumed);

#define KEY_MAKE  0x0000u
#define KEY_BREAK 0x0001u
#define KEY_E0    0x0002u
#define KEY_E1    0x0004u

#define MOUSE_LEFT_BUTTON_DOWN   0x0001u
#define MOUSE_LEFT_BUTTON_UP     0x0002u
#define MOUSE_RIGHT_BUTTON_DOWN  0x0004u
#define MOUSE_RIGHT_BUTTON_UP    0x0008u
#define MOUSE_MIDDLE_BUTTON_DOWN 0x0010u
#define MOUSE_MIDDLE_BUTTON_UP   0x0020u
#define MOUSE_WHEEL              0x0400u

typedef struct {
    USHORT MouseIdentifier;
    USHORT NumberOfButtons;
    USHORT SampleRate;
    ULONG  InputDataQueueLength;
} MOUSE_ATTRIBUTES;

typedef struct {
    UCHAR Version;
    UCHAR Type;
} KEYBOARD_ID;

typedef struct {
    USHORT UnitId;
    USHORT Rate;
    USHORT Delay;
} KEYBOARD_TYPEMATIC_PARAMETERS;

typedef struct {
    USHORT UnitId;
    USHORT LedFlags;
} KEYBOARD_INDICATOR_PARAMETERS;

typedef struct {
    KEYBOARD_ID                   KeyboardIdentifier;
    USHORT                        KeyboardMode;
    USHORT                        NumberOfFunctionKeys;
    USHORT                        NumberOfIndicators;
    USHORT                        NumberOfKeysTotal;
    ULONG                         InputDataQueueLength;
    KEYBOARD_TYPEMATIC_PARAMETERS KeyRepeatMinimum;
    KEYBOARD_TYPEMATIC_PARAMETERS KeyRepeatMaximum;
} KEYBOARD_ATTRIBUTES; /* 28 bytes */

/* Verified NT 3.51 Disk structures */
typedef struct {
    LARGE_INTEGER Cylinders;
    ULONG         MediaType; /* 11 = RemovableMedia, 12 = FixedMedia */
    ULONG         TracksPerCylinder;
    ULONG         SectorsPerTrack;
    ULONG         BytesPerSector;
} DISK_GEOMETRY; /* 24 bytes */

typedef struct {
    LARGE_INTEGER StartingOffset;
    LARGE_INTEGER PartitionLength;
    ULONG         HiddenSectors;
    ULONG         PartitionNumber;
    UCHAR         PartitionType;
    BOOLEAN       BootIndicator;
    BOOLEAN       RecognizedPartition;
    BOOLEAN       RewritePartition;
} PARTITION_INFORMATION; /* 32 bytes */

/* Exported M4.3 Async Bulk URB callback */
typedef void (*USB8089_ASYNC_CB)(PVOID ctx, NTSTATUS status, ULONG actual_len);

/* Shared IOCTL status structures between USB8089.SYS and USBCTL.EXE */
#define USB8089_MAX_HCS      6u
#define USB8089_MAX_DEVS     16u
#define USB8089_MAX_SLOTS    3u  /* 0 = S: (0bda:0158 Card Reader), 1 = U: (Disk0), 2 = V: (Disk1) */
#define USB8089_MAX_HID_INFO 8u

typedef struct {
    ULONG type;        /* 1 = OHCI, 2 = EHCI */
    ULONG pci_slot;    /* dev | (fn << 5) */
    ULONG vendor_dev;  /* (did << 16) | vid */
    ULONG bar0;
    ULONG irq_level;
    ULONG irq_count;
    ULONG num_ports;
    ULONG operational;
    ULONG port_status[6];
} USB8089_HC_INFO;

typedef struct {
    ULONG version;
    ULONG force_ohci;
    ULONG hc_count;
    ULONG dev_count;
    ULONG poll_ticks;
    ULONG hid_kbd_events;
    ULONG hid_mou_events;
    ULONG msc_read_sectors;
    ULONG msc_write_sectors;
    ULONG kbd_connected;
    ULONG mou_connected;
    ULONG reap_ticks;
    USB8089_HC_INFO hcs[USB8089_MAX_HCS];
} USB8089_STATUS_OUT;

typedef struct {
    ULONG active;
    ULONG hc_index;
    ULONG hc_type;      /* 1 = OHCI, 2 = EHCI */
    ULONG port;         /* 1-based */
    ULONG parent_addr;  /* 0 = Root Hub, >0 = External Hub USB addr */
    ULONG usb_addr;
    ULONG speed;        /* 0 = Low (1.5M), 1 = Full (12M), 2 = High (480M) */
    ULONG vid_pid;      /* (vid << 16) | pid */
    ULONG class_info;   /* (dev_class << 24) | (ifc_class << 16) | (ifc_sub << 8) | ifc_proto */
    ULONG driver_role;  /* 0=Unclaimed, 1=Hub, 2=HID-Kbd, 3=HID-Mouse, 4=MassStorage, 5=RTL8187B-WLAN */
    ULONG slot_assigned;/* 0xff or 0=S:, 1=U:, 2=V: */
    char  product[36];
} USB8089_DEV_INFO;

typedef struct {
    ULONG slot_index;      /* 0=S:, 1=U:, 2=V: */
    ULONG dev_present;     /* USB device attached */
    ULONG media_present;   /* Card/disk ready */
    ULONG write_protected;
    ULONG removable;
    ULONG total_sectors;   /* Whole physical disk sectors */
    ULONG part_start_lba;  /* Auto-detected partition 1 LBA (or 0 for superfloppy) */
    ULONG part_sectors;    /* Exposed volume sectors */
    ULONG part_type;       /* MBR partition type (e.g. 0x06 FAT16, 0x0B/0x0C FAT32) */
    ULONG vid_pid;
    ULONG media_id;        /* Monotonic non-zero media attachment generation */
    char  vendor_prod[28];
} USB8089_SLOT_INFO;

typedef struct {
    ULONG  in_use;
    ULONG  usb_addr;
    UCHAR  ifc_num;
    UCHAR  ep_in;
    UCHAR  is_mouse;
    UCHAR  report_id;
    UCHAR  boot_fallback;
    UCHAR  btn_bit_off;
    UCHAR  btn_bit_cnt;
    UCHAR  x_bit_sz;
    USHORT x_bit_off;
    USHORT y_bit_off;
    UCHAR  y_bit_sz;
    UCHAR  wheel_bit_sz;
    USHORT wheel_bit_off;
    USHORT rdesc_len;
    ULONG  pkt_count;
    ULONG  last_len;
    UCHAR  last_pkt[8];
} USB8089_HID_DIAG;

typedef struct {
    ULONG slot_index;      /* 0=S:, 1=U:, 2=V: */
    ULONG use_raw_disk;    /* 0 = relative to part_start_lba, 1 = physical LBA 0 */
    ULONG start_lba;
    ULONG sector_count;    /* 1..64 (up to 32 KiB) */
    ULONG media_id;        /* Bound media generation (required on RAW_WRITE; checked if non-zero on RAW_READ) */
} USB8089_RAW_IO_HDR;

typedef struct {
    ULONG slot_index;      /* 0=S:, 1=U:, 2=V: */
    ULONG timeout_ms;      /* Max wait for exclusive transaction lock (0 = default 15000 ms) */
} USB8089_VOL_LOCK_REQ;

typedef struct {
    ULONG slot_index;
    ULONG media_id;        /* Optional: if non-zero, fail with STATUS_WRONG_VOLUME if media changed */
} USB8089_FLUSH_REQ;

/* Read-only production telemetry counters for IOCTL_USB8089_GET_COUNTERS */
typedef struct {
    ULONG msc_sync_count;
    ULONG iaa_reclaim_count;
    ULONG iaa_fallback_count;
    ULONG periodic_reclaim_count;
    ULONG dpc_barrier_count;
    ULONG set_mode_quiesce_count;
    ULONG dma_pinned_count;
    ULONG unit_attn_abort_count;
} USB8089_COUNTERS_OUT;

#ifdef NT4_TEST_INJECT
/* Controlled test-only structure for IOCTL_USB8089_MSC_INJECT (excluded from release SYS!) */
typedef struct {
    ULONG cmd;             /* 0=query, 1=set fault rule, 2=clear, 3=media swap, 4=inspect pipe state */
    ULONG mode;            /* 1..7=HCD/Unload, 10..16=BOT/CSW, 20..21=sync, 25=UnitAttn, 26=ModeSense08 */
    ULONG param;           /* Mode-specific parameter / slot index */
    ULONG count;           /* Number of times fault triggers before auto-clearing */
    ULONG msc_sync_count;
    ULONG iaa_reclaim_count;
    ULONG iaa_fallback_count;
    ULONG periodic_reclaim_count;
} USB8089_INJECT_IO;
#endif

typedef struct {
    ULONG seq;             /* Monotonic sequence incremented on U:/V: mount/unmount */
    ULONG mounted_mask;    /* Drive letter bitmask: (1<<18)=S:, (1<<20)=U:, (1<<21)=V: */
} USB8089_VOL_STATE;

/* Imported NTOSKRNL.EXE & HAL.DLL APIs */
extern NTSTATUS IoCreateDevice(PVOID DriverObject, ULONG DeviceExtensionSize,
                               UNICODE_STRING *DeviceName, ULONG DeviceType,
                               ULONG DeviceCharacteristics, BOOLEAN Exclusive,
                               PVOID *DeviceObject);
extern void     IoDeleteDevice(PVOID DeviceObject);
extern NTSTATUS IoCreateSymbolicLink(UNICODE_STRING *SymLink, UNICODE_STRING *DeviceName);
extern NTSTATUS IoDeleteSymbolicLink(UNICODE_STRING *SymLink);
extern void     IofCompleteRequest(PVOID Irp, CHAR PriorityBoost);
extern NTSTATUS IoConnectInterrupt(PVOID *InterruptObject, PVOID ServiceRoutine,
                                   PVOID ServiceContext, PVOID SpinLock, ULONG Vector,
                                   UCHAR Irql, UCHAR SynchronizeIrql, ULONG InterruptMode,
                                   BOOLEAN ShareVector, ULONG ProcessorEnableMask,
                                   BOOLEAN FloatingSave);
extern void     IoDisconnectInterrupt(PVOID InterruptObject);
extern NTSTATUS IoRegisterShutdownNotification(PVOID DeviceObject);
extern void     IoUnregisterShutdownNotification(PVOID DeviceObject);
extern void     IoSetHardErrorOrVerifyDevice(PVOID Irp, PVOID DeviceObject);

extern void     KeInitializeSpinLock(KSPIN_LOCK *SpinLock);
extern void     KeAcquireSpinLock(KSPIN_LOCK *SpinLock, UCHAR *OldIrql);
extern void     KeReleaseSpinLock(KSPIN_LOCK *SpinLock, UCHAR NewIrql);
extern void     KeInitializeDpc(PVOID Dpc, PVOID DeferredRoutine, PVOID DeferredContext);
extern BOOLEAN  KeInsertQueueDpc(PVOID Dpc, PVOID SystemArgument1, PVOID SystemArgument2);
extern void     KeSetTargetProcessorDpc(PVOID Dpc, CHAR Number);
extern void     KeInitializeTimer(PVOID Timer);
extern BOOLEAN  KeSetTimer(PVOID Timer, LARGE_INTEGER DueTime, PVOID Dpc);
extern BOOLEAN  KeCancelTimer(PVOID Timer);
extern void     KeInitializeEvent(PVOID Event, ULONG Type, BOOLEAN State);
extern LONG     KeSetEvent(PVOID Event, LONG Increment, BOOLEAN Wait);
extern void     KeClearEvent(PVOID Event);
extern NTSTATUS KeWaitForSingleObject(PVOID Object, ULONG WaitReason, CHAR WaitMode,
                                      BOOLEAN Alertable, LARGE_INTEGER *Timeout);
extern NTSTATUS KeDelayExecutionThread(CHAR WaitMode, BOOLEAN Alertable, LARGE_INTEGER *Interval);

extern NTSTATUS PsCreateSystemThread(HANDLE *ThreadHandle, ULONG DesiredAccess,
                                     PVOID ObjectAttributes, HANDLE ProcessHandle,
                                     PVOID ClientId, PVOID StartRoutine, PVOID StartContext);
extern NTSTATUS PsTerminateSystemThread(NTSTATUS ExitStatus);
extern NTSTATUS ObReferenceObjectByHandle(HANDLE Handle, ULONG DesiredAccess, PVOID ObjectType,
                                          CHAR AccessMode, PVOID *Object, PVOID HandleInformation);
extern void     ObfDereferenceObject(PVOID Object);
extern NTSTATUS ZwWaitForSingleObject(HANDLE Handle, BOOLEAN Alertable, LARGE_INTEGER *Timeout);
extern NTSTATUS ZwOpenKey(HANDLE *KeyHandle, ULONG DesiredAccess, OBJECT_ATTRIBUTES_USB *ObjectAttributes);
extern NTSTATUS ZwQueryValueKey(HANDLE KeyHandle, UNICODE_STRING *ValueName,
                                ULONG KeyValueInformationClass, PVOID KeyValueInformation,
                                ULONG Length, ULONG *ResultLength);
extern NTSTATUS ZwClose(HANDLE Handle);

extern PVOID    MmAllocateContiguousMemory(ULONG Bytes, PHYSICAL_ADDRESS HighestAcceptable);
extern void     MmFreeContiguousMemory(PVOID BaseAddress);
extern PHYSICAL_ADDRESS MmGetPhysicalAddress(PVOID BaseAddress);
extern PVOID    MmMapIoSpace(PHYSICAL_ADDRESS PhysAddr, ULONG Bytes, ULONG CacheEnable);
extern void     MmUnmapIoSpace(PVOID BaseAddress, ULONG Bytes);
extern PVOID    MmMapLockedPages(PVOID MemoryDescriptorList, CHAR AccessMode);

extern NTSTATUS RtlWriteRegistryValue(ULONG RelativeTo, const WCHAR *Path,
                                      const WCHAR *ValueName, ULONG ValueType,
                                      PVOID ValueData, ULONG ValueLength);
extern PVOID    ExAllocatePool(ULONG PoolType, ULONG NumberOfBytes);
extern void     ExFreePool(PVOID P);

extern ULONG    HalGetBusDataByOffset(ULONG Type, ULONG Bus, ULONG Slot, PVOID Buffer,
                                      ULONG Offset, ULONG Length);
extern ULONG    HalSetBusDataByOffset(ULONG Type, ULONG Bus, ULONG Slot, PVOID Buffer,
                                      ULONG Offset, ULONG Length);
extern BOOLEAN  HalTranslateBusAddress(ULONG Iface, ULONG Bus, PHYSICAL_ADDRESS BusAddr,
                                       ULONG *AddrSpace, PHYSICAL_ADDRESS *Translated);
extern ULONG    HalGetInterruptVector(ULONG Iface, ULONG Bus, ULONG Level, ULONG Vector,
                                      UCHAR *Irql, ULONG *Affinity);
extern void     KeStallExecutionProcessor(ULONG Microseconds);

/* Utility helpers */
static void usb_mem_zero(void *dst, ULONG n)
{
    UCHAR *d = (UCHAR *)dst;
    while (n--) *d++ = 0u;
}

static void usb_mem_copy(void *dst, const void *src, ULONG n)
{
    UCHAR *d = (UCHAR *)dst;
    const UCHAR *s = (const UCHAR *)src;
    while (n--) *d++ = *s++;
}

static void usb_delay_ms(ULONG ms)
{
    if (ms == 0u) return;
    /* Pure 32-bit negative 100ns units (ms <= 400,000 fits in 32-bit signed!) — avoids 64-bit ld/sd */
    ULONG prod = ms * 10000u;
    LARGE_INTEGER li;
    li.LowPart  = (0u - prod);
    li.HighPart = (prod == 0u) ? 0 : -1;
    KeDelayExecutionThread(0, FALSE, &li);
}

static PVOID usb_irp_buffer(PVOID irp)
{
    UCHAR *irp_b = (UCHAR *)irp;
    UCHAR *mdl = *(UCHAR **)(irp_b + 0x04u);
    if (mdl) {
        USHORT flags = *(USHORT *)(mdl + 0x06u);
        if (flags & 0x0005u)
            return *(PVOID *)(mdl + 0x0cu);
        return MmMapLockedPages(mdl, 0);
    }
    PVOID sys_buf = *(PVOID *)(irp_b + 0x0cu);
    if (sys_buf)
        return sys_buf;
    return *(PVOID *)(irp_b + 0x3cu); /* irp->UserBuffer */
}

static NTSTATUS usb_complete_irp(PVOID irp, NTSTATUS status, ULONG info, CHAR boost)
{
    *(NTSTATUS *)((UCHAR *)irp + 0x18u) = status;
    *(ULONG *)((UCHAR *)irp + 0x1cu) = info;
    IofCompleteRequest(irp, boost);
    return status;
}

#endif /* USB8089_DEFS_H */

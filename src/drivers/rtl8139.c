/* Realtek RTL8139 (10ec:8139) NDIS 3.0 Miniport Driver for Windows NT 3.51 MIPS
 * Target: Lemote Yeeloong 8089B (PCI 00:07.0, bonito_irq 37) and QEMU fuloong2e (-device rtl8139).
 */
#include <stdint.h>

typedef uint8_t  UCHAR, BOOLEAN;
typedef uint16_t USHORT;
typedef uint32_t ULONG, UINT, NDIS_STATUS;
typedef int32_t  LONG;
typedef void    *PVOID, *NDIS_HANDLE;
typedef struct __attribute__((aligned(8))) { ULONG LowPart; LONG HighPart; } PHYSICAL_ADDRESS;

#define TRUE  1
#define FALSE 0

#define NDIS_STATUS_SUCCESS             0x00000000u
#define NDIS_STATUS_PENDING             0x00000103u
#define NDIS_STATUS_FAILURE             0xC0000001u
#define NDIS_STATUS_NOT_SUPPORTED       0xC00000BBu
#define NDIS_STATUS_INVALID_OID         0xC0010017u
#define NDIS_STATUS_INVALID_LENGTH      0xC0010014u
#define NDIS_STATUS_BUFFER_TOO_SHORT    0xC0010016u
#define NDIS_STATUS_ADAPTER_NOT_FOUND   0xC0010006u
#define NDIS_STATUS_RESOURCES           0xC000009Au
#define NDIS_STATUS_UNSUPPORTED_MEDIA   0xC0010019u

#define NdisMedium802_3                 0u
#define NdisInterfacePci                5u
#define NdisInterruptLevelSensitive     0u

/* RTL8139 registers */
#define RTL_IDR0        0x00u
#define RTL_MAR0        0x08u
#define RTL_TSD0        0x10u
#define RTL_TSAD0       0x20u
#define RTL_RBSTART     0x30u
#define RTL_CR          0x37u
#define RTL_CAPR        0x38u
#define RTL_CBR         0x3Au
#define RTL_IMR         0x3Cu
#define RTL_ISR         0x3Eu
#define RTL_TCR         0x40u
#define RTL_RCR         0x44u
#define RTL_9346CR      0x50u
#define RTL_CONFIG1     0x52u
#define RTL_BMCR        0x62u

#define RTL_CR_BUFE     0x01u
#define RTL_CR_TE       0x04u
#define RTL_CR_RE       0x08u
#define RTL_CR_RST      0x10u

#define RTL_ISR_ROK     0x0001u
#define RTL_ISR_RER     0x0002u
#define RTL_ISR_TOK     0x0004u
#define RTL_ISR_TER     0x0008u
#define RTL_ISR_RXOVW   0x0010u
#define RTL_ISR_FOVW    0x0040u
#define RTL_INTR_MASK   (RTL_ISR_ROK | RTL_ISR_RER | RTL_ISR_TOK | RTL_ISR_TER | RTL_ISR_RXOVW | RTL_ISR_FOVW)

#define RTL_TSD_OWN     0x00002000u
#define RTL_TSD_TUN     0x00004000u
#define RTL_TSD_TOK     0x00008000u
#define RTL_TSD_OWC     0x20000000u
#define RTL_TSD_TABT    0x40000000u

#define RX_RING_SIZE    65536u
#define RX_ALLOC_SIZE   (RX_RING_SIZE + 2048u)
#define TX_BUF_COUNT    4u
#define TX_BUF_STRIDE   2048u
#define DMA_TOTAL_SIZE  (80u * 1024u)
#define TX_OFFSET_BASE  0x11000u

/* NDIS 3.0 Miniport Characteristics (60 bytes) */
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

/* Opaque NDIS_MINIPORT_INTERRUPT (256 bytes safely covers NT 3.51 KINTERRUPT + KDPC) */
typedef struct {
    ULONG Reserved[64];
} NDIS_MINIPORT_INTERRUPT;

/* NT 3.51 NDIS_PACKET header: Private.Head at +0x08 */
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
} NDIS_PACKET_PRIVATE;

typedef struct {
    NDIS_PACKET_PRIVATE Private;
} NDIS_PACKET;

/* Imported NT / HAL / NDIS functions */
extern void NdisInitializeWrapper(NDIS_HANDLE *WrapperHandle, PVOID SystemSpecific1,
                                  PVOID SystemSpecific2, PVOID SystemSpecific3);
extern void NdisTerminateWrapper(NDIS_HANDLE WrapperHandle, PVOID SystemSpecific);
extern NDIS_STATUS NdisMRegisterMiniport(NDIS_HANDLE WrapperHandle,
                                         NDIS30_MINIPORT_CHARACTERISTICS *Chars,
                                         UINT Length);
extern void NdisMSetAttributes(NDIS_HANDLE MiniportAdapterHandle, NDIS_HANDLE MiniportAdapterContext,
                               BOOLEAN BusMaster, UINT AdapterType);
extern NDIS_STATUS NdisMRegisterInterrupt(NDIS_MINIPORT_INTERRUPT *Interrupt,
                                          NDIS_HANDLE MiniportAdapterHandle,
                                          UINT InterruptVector, UINT InterruptLevel,
                                          BOOLEAN RequestIsr, BOOLEAN SharedInterrupt,
                                          UINT InterruptMode);
extern void NdisMDeregisterInterrupt(NDIS_MINIPORT_INTERRUPT *Interrupt);
extern void NdisMSendResourcesAvailable(NDIS_HANDLE MiniportAdapterHandle);
extern void NdisQueryBuffer(NDIS_BUFFER *Buffer, PVOID *VirtualAddress, UINT *Length);
extern void EthFilterDprIndicateReceive(PVOID Filter, NDIS_HANDLE MacReceiveContext,
                                        PVOID Address, PVOID HeaderBuffer, UINT HeaderBufferSize,
                                        PVOID LookaheadBuffer, UINT LookaheadBufferSize,
                                        UINT PacketSize);
extern void EthFilterDprIndicateReceiveComplete(PVOID Filter);

extern ULONG HalGetBusDataByOffset(ULONG Type, ULONG Bus, ULONG Slot, PVOID Buffer,
                                   ULONG Offset, ULONG Length);
extern ULONG HalSetBusDataByOffset(ULONG Type, ULONG Bus, ULONG Slot, PVOID Buffer,
                                   ULONG Offset, ULONG Length);
extern BOOLEAN HalTranslateBusAddress(ULONG Iface, ULONG Bus, PHYSICAL_ADDRESS BusAddr,
                                      ULONG *AddrSpace, PHYSICAL_ADDRESS *Translated);
extern void KeStallExecutionProcessor(ULONG Microseconds);

extern PVOID MmAllocateContiguousMemory(ULONG Bytes, PHYSICAL_ADDRESS HighestAcceptable);
extern void  MmFreeContiguousMemory(PVOID BaseAddress);
extern PHYSICAL_ADDRESS MmGetPhysicalAddress(PVOID BaseAddress);
extern PVOID MmMapIoSpace(PHYSICAL_ADDRESS PhysAddr, ULONG Bytes, ULONG CacheEnable);
extern void  MmUnmapIoSpace(PVOID BaseAddress, ULONG Bytes);

typedef struct {
    NDIS_HANDLE             miniport_handle;
    volatile UCHAR         *io;
    PVOID                   dma_va;
    UCHAR                  *dma_kseg1;
    ULONG                   dma_bus;
    ULONG                   rx_offset;
    ULONG                   tx_head;
    ULONG                   tx_tail;
    ULONG                   tx_inflight;
    ULONG                   tx_last_tail;
    ULONG                   tx_hang_ticks;
    ULONG                   packet_filter;
    ULONG                   lookahead;
    ULONG                   xmit_ok;
    ULONG                   rcv_ok;
    ULONG                   xmit_err;
    ULONG                   rcv_err;
    ULONG                   rcv_no_buf;
    UCHAR                  *cur_rx_frame;
    ULONG                   cur_rx_len;
    UCHAR                   mac[6];
    UCHAR                   irq_registered;
    UCHAR                   tx_need_kick;
    NDIS_MINIPORT_INTERRUPT interrupt;
} RTL_ADAPTER;

static RTL_ADAPTER g_adapter;

static void mem_copy(void *dst, const void *src, ULONG n)
{
    UCHAR *d = (UCHAR *)dst;
    const UCHAR *s = (const UCHAR *)src;
    while (n--) *d++ = *s++;
}

static void mem_zero(void *dst, ULONG n)
{
    UCHAR *d = (UCHAR *)dst;
    while (n--) *d++ = 0;
}

static UCHAR rtl_in8(RTL_ADAPTER *a, ULONG reg)
{
    return *(const volatile UCHAR *)(a->io + reg);
}

static USHORT rtl_in16(RTL_ADAPTER *a, ULONG reg)
{
    return *(const volatile USHORT *)(a->io + reg);
}

static ULONG rtl_in32(RTL_ADAPTER *a, ULONG reg)
{
    return *(const volatile ULONG *)(a->io + reg);
}

static void rtl_out8(RTL_ADAPTER *a, ULONG reg, UCHAR val)
{
    *(volatile UCHAR *)(a->io + reg) = val;
    __asm__ volatile("sync" ::: "memory");
}

static void rtl_out16(RTL_ADAPTER *a, ULONG reg, USHORT val)
{
    *(volatile USHORT *)(a->io + reg) = val;
    __asm__ volatile("sync" ::: "memory");
}

static void rtl_out32(RTL_ADAPTER *a, ULONG reg, ULONG val)
{
    *(volatile ULONG *)(a->io + reg) = val;
    __asm__ volatile("sync" ::: "memory");
}

static void rtl_hw_reset(RTL_ADAPTER *a)
{
    /* Unlock CONFIG registers, power up RTL8139C/D PHY, and restart auto-negotiation. */
    rtl_out8(a, RTL_9346CR, 0xC0u);
    rtl_out8(a, RTL_CONFIG1, 0x00u);
    rtl_out8(a, RTL_9346CR, 0x00u);
    rtl_out8(a, RTL_CR, RTL_CR_RST);
    for (ULONG i = 0; i < 10000u; ++i) {
        if (!(rtl_in8(a, RTL_CR) & RTL_CR_RST))
            break;
        KeStallExecutionProcessor(10u);
    }
    rtl_out16(a, RTL_IMR, 0x0000u);
    rtl_out16(a, RTL_ISR, 0xffffu);
    (void)rtl_in16(a, RTL_IMR); /* Flush posted PCI I/O write */
}

static void rtl_hw_start(RTL_ADAPTER *a)
{
    a->rx_offset    = 0u;
    a->tx_head      = 0u;
    a->tx_tail      = 0u;
    a->tx_inflight  = 0u;
    a->tx_hang_ticks= 0u;
    a->tx_need_kick = 0u;
    rtl_out16(a, RTL_BMCR, 0x1200u); /* Enable + restart 10/100 auto-negotiation */
    rtl_out32(a, RTL_RBSTART, a->dma_bus);
    rtl_out16(a, RTL_CAPR, 0xfff0u);
    rtl_out32(a, RTL_MAR0, 0xffffffffu);
    rtl_out32(a, RTL_MAR0 + 4u, 0xffffffffu);
    /* 64KB ring + WRAP + MXDMA 1024 + Broadcast + Multicast + Physical match */
    rtl_out32(a, RTL_RCR, (3u << 11) | (1u << 7) | (6u << 8) | 0x0eu);
    rtl_out32(a, RTL_TCR, (3u << 24) | (6u << 8));
    rtl_out8(a, RTL_CR, RTL_CR_RE | RTL_CR_TE);
    (void)rtl_in8(a, RTL_CR);
}

/* R03: Reap completed TX descriptors in strict FIFO order (0..3) and update NDIS stats */
static void rtl_reap_tx(RTL_ADAPTER *a)
{
    while (a->tx_inflight > 0u) {
        ULONG slot = a->tx_tail;
        ULONG tsd = rtl_in32(a, RTL_TSD0 + slot * 4u);
        if (!(tsd & (RTL_TSD_TOK | RTL_TSD_TABT | RTL_TSD_TUN)))
            break;
        if (tsd & RTL_TSD_TABT) {
            rtl_out32(a, RTL_TCR, rtl_in32(a, RTL_TCR) | 0x00000001u /* CLRABT */);
            a->xmit_err++;
        } else if (tsd & RTL_TSD_TOK) {
            a->xmit_ok++;
        } else {
            /* TUN without TOK/TABT: wait until TOK or TABT also asserts unless OWN=1 & OWC=1 */
            if (!(tsd & (RTL_TSD_OWN | RTL_TSD_OWC)))
                break;
            a->xmit_err++;
        }
        a->tx_tail = (slot + 1u) & 3u;
        a->tx_inflight--;
        a->tx_hang_ticks = 0u;
    }
}

static BOOLEAN RtlCheckForHang(NDIS_HANDLE ctx)
{
    RTL_ADAPTER *a = (RTL_ADAPTER *)ctx;
    rtl_reap_tx(a);
    if (a->tx_inflight > 0u) {
        if (a->tx_tail == a->tx_last_tail) {
            a->tx_hang_ticks++;
            if (a->tx_hang_ticks >= 3u)
                return TRUE;
        } else {
            a->tx_last_tail = a->tx_tail;
            a->tx_hang_ticks = 0u;
        }
    } else {
        a->tx_hang_ticks = 0u;
    }
    return FALSE;
}

static void RtlDisableInterrupt(NDIS_HANDLE ctx)
{
    RTL_ADAPTER *a = (RTL_ADAPTER *)ctx;
    rtl_out16(a, RTL_IMR, 0x0000u);
    (void)rtl_in16(a, RTL_IMR);
}

static void RtlEnableInterrupt(NDIS_HANDLE ctx)
{
    RTL_ADAPTER *a = (RTL_ADAPTER *)ctx;
    rtl_out16(a, RTL_IMR, RTL_INTR_MASK);
    (void)rtl_in16(a, RTL_IMR);
}

static void RtlISR(BOOLEAN *recognized, BOOLEAN *queue_dpc, NDIS_HANDLE ctx)
{
    RTL_ADAPTER *a = (RTL_ADAPTER *)ctx;
    USHORT isr = rtl_in16(a, RTL_ISR);
    if (isr == 0u || isr == 0xffffu) {
        *recognized = FALSE;
        *queue_dpc = FALSE;
        return;
    }
    rtl_out16(a, RTL_IMR, 0x0000u);
    rtl_out16(a, RTL_ISR, isr);
    (void)rtl_in16(a, RTL_IMR); /* Ensure PCI INTB# deasserts before ISR returns */
    *recognized = TRUE;
    *queue_dpc = TRUE;
}

static void RtlHandleInterrupt(NDIS_HANDLE ctx)
{
    RTL_ADAPTER *a = (RTL_ADAPTER *)ctx;
    PVOID eth_db = *(PVOID *)((UCHAR *)a->miniport_handle + 0xd8u);
    BOOLEAN indicated = FALSE;

    rtl_reap_tx(a);
    if (a->tx_need_kick && a->tx_inflight < TX_BUF_COUNT) {
        a->tx_need_kick = 0u;
        NdisMSendResourcesAvailable(a->miniport_handle);
    }

    for (ULONG budget = 0; budget < 64u; ++budget) {
        if (rtl_in8(a, RTL_CR) & RTL_CR_BUFE)
            break;

        UCHAR *hdr = a->dma_kseg1 + a->rx_offset;
        USHORT status = (USHORT)hdr[0] | ((USHORT)hdr[1] << 8);
        USHORT pkt_len = (USHORT)hdr[2] | ((USHORT)hdr[3] << 8);

        if ((status & 0x0001u) && pkt_len >= 18u && pkt_len <= 1518u) {
            ULONG frame_len = (ULONG)pkt_len - 4u;
            UCHAR *frame = hdr + 4u;
            ULONG payload_len = frame_len - 14u;
            a->cur_rx_frame = frame;
            a->cur_rx_len = frame_len;
            a->rcv_ok++;
            if (eth_db) {
                EthFilterDprIndicateReceive(eth_db, a, frame, frame, 14u,
                                            frame + 14u, payload_len, payload_len);
                indicated = TRUE;
            }
            a->cur_rx_frame = 0;
            a->cur_rx_len = 0u;
        } else {
            a->rcv_err++;
        }

        a->rx_offset = (a->rx_offset + (ULONG)pkt_len + 4u + 3u) & ~3u;
        if (a->rx_offset >= RX_RING_SIZE)
            a->rx_offset -= RX_RING_SIZE;
        rtl_out16(a, RTL_CAPR, (USHORT)(a->rx_offset - 16u));
    }

    if (indicated && eth_db)
        EthFilterDprIndicateReceiveComplete(eth_db);

    rtl_out16(a, RTL_IMR, RTL_INTR_MASK);
}

static NDIS_STATUS RtlTransferData(NDIS_PACKET *packet, UINT *bytes_transferred,
                                   NDIS_HANDLE ctx, NDIS_HANDLE rx_ctx,
                                   UINT byte_offset, UINT bytes_to_copy)
{
    RTL_ADAPTER *a = (RTL_ADAPTER *)ctx;
    (void)rx_ctx;
    *bytes_transferred = 0u;
    if (!a->cur_rx_frame || a->cur_rx_len <= 14u)
        return NDIS_STATUS_FAILURE;

    ULONG avail = a->cur_rx_len - 14u;
    if (byte_offset >= avail)
        return NDIS_STATUS_SUCCESS;
    if (bytes_to_copy > avail - byte_offset)
        bytes_to_copy = avail - byte_offset;

    const UCHAR *src = a->cur_rx_frame + 14u + byte_offset;
    ULONG copied = 0u;
    NDIS_BUFFER *buf = packet->Private.Head;
    while (buf && copied < bytes_to_copy) {
        PVOID va = 0;
        UINT blen = 0u;
        NdisQueryBuffer(buf, &va, &blen);
        ULONG chunk = bytes_to_copy - copied;
        if (chunk > blen)
            chunk = blen;
        if (va && chunk) {
            mem_copy(va, src + copied, chunk);
            copied += chunk;
        }
        buf = buf->Next;
    }
    *bytes_transferred = copied;
    return NDIS_STATUS_SUCCESS;
}

static NDIS_STATUS RtlSend(NDIS_HANDLE ctx, NDIS_PACKET *packet, UINT flags)
{
    RTL_ADAPTER *a = (RTL_ADAPTER *)ctx;
    (void)flags;

    rtl_reap_tx(a);
    if (a->tx_inflight >= TX_BUF_COUNT) {
        a->tx_need_kick = 1u;
        return NDIS_STATUS_RESOURCES;
    }

    ULONG slot = a->tx_head;
    UCHAR *tx_va = a->dma_kseg1 + TX_OFFSET_BASE + slot * TX_BUF_STRIDE;
    ULONG tx_bus = a->dma_bus + TX_OFFSET_BASE + slot * TX_BUF_STRIDE;

    ULONG total = 0u;
    NDIS_BUFFER *buf = packet->Private.Head;
    while (buf) {
        PVOID va = 0;
        UINT blen = 0u;
        NdisQueryBuffer(buf, &va, &blen);
        if (va && blen) {
            if (total + blen > 1514u)
                blen = 1514u - total;
            mem_copy(tx_va + total, va, blen);
            total += blen;
        }
        buf = buf->Next;
    }
    if (total < 60u) {
        mem_zero(tx_va + total, 60u - total);
        total = 60u;
    }
    __asm__ volatile("sync" ::: "memory");

    rtl_out32(a, RTL_TSAD0 + slot * 4u, tx_bus);
    rtl_out32(a, RTL_TSD0 + slot * 4u, total & 0x1fffu);
    a->tx_head = (slot + 1u) & 3u;
    a->tx_inflight++;
    return NDIS_STATUS_SUCCESS;
}

static const ULONG g_supported_oids[] = {
    0x00010101u, 0x00010102u, 0x00010103u, 0x00010104u, 0x00010105u,
    0x00010106u, 0x00010107u, 0x00010108u, 0x00010109u, 0x0001010Au,
    0x0001010Bu, 0x0001010Cu, 0x0001010Du, 0x0001010Eu, 0x0001010Fu,
    0x00010110u, 0x00010111u, 0x00010112u, 0x00010113u, 0x00020101u,
    0x00020102u, 0x00020103u, 0x00020104u, 0x00020105u, 0x01010101u,
    0x01010102u, 0x01010103u, 0x01010104u, 0x01020101u, 0x01020102u,
    0x01020103u
};

static const char g_vendor_desc[] = "Realtek RTL8139 (Yeeloong 8089B)";

static NDIS_STATUS RtlQueryInformation(NDIS_HANDLE ctx, ULONG oid, PVOID buf,
                                       ULONG buf_len, ULONG *written, ULONG *needed)
{
    RTL_ADAPTER *a = (RTL_ADAPTER *)ctx;
    ULONG tmp = 0u;
    const void *src = &tmp;
    ULONG len = 4u;

    switch (oid) {
    case 0x00010101u: /* OID_GEN_SUPPORTED_LIST */
        src = g_supported_oids; len = sizeof(g_supported_oids); break;
    case 0x00010102u: /* OID_GEN_HARDWARE_STATUS */
        tmp = 0u; break; /* NdisHardwareStatusReady */
    case 0x00010103u: /* OID_GEN_MEDIA_SUPPORTED */
    case 0x00010104u: /* OID_GEN_MEDIA_IN_USE */
        tmp = NdisMedium802_3; break;
    case 0x00010105u: /* OID_GEN_MAXIMUM_LOOKAHEAD */
    case 0x00010106u: /* OID_GEN_MAXIMUM_FRAME_SIZE */
        tmp = 1500u; break;
    case 0x00010107u: /* OID_GEN_LINK_SPEED */
        tmp = 1000000u; break; /* 100 Mbps in 100 bps units */
    case 0x00010108u: /* OID_GEN_TRANSMIT_BUFFER_SPACE */
        tmp = 4u * 1514u; break;
    case 0x00010109u: /* OID_GEN_RECEIVE_BUFFER_SPACE */
        tmp = RX_RING_SIZE; break;
    case 0x0001010Au: /* OID_GEN_TRANSMIT_BLOCK_SIZE */
    case 0x0001010Bu: /* OID_GEN_RECEIVE_BLOCK_SIZE */
        tmp = 1514u; break;
    case 0x0001010Cu: /* OID_GEN_VENDOR_ID */
        tmp = 0x000010ECu; break;
    case 0x0001010Du: /* OID_GEN_VENDOR_DESCRIPTION */
        src = g_vendor_desc; len = sizeof(g_vendor_desc); break;
    case 0x0001010Eu: /* OID_GEN_CURRENT_PACKET_FILTER */
        tmp = a->packet_filter; break;
    case 0x0001010Fu: /* OID_GEN_CURRENT_LOOKAHEAD */
        tmp = a->lookahead; break;
    case 0x00010110u: /* OID_GEN_DRIVER_VERSION */
        tmp = 0x0300u; len = 2u; break;
    case 0x00010111u: /* OID_GEN_MAXIMUM_TOTAL_SIZE */
        tmp = 1514u; break;
    case 0x00010112u: /* OID_GEN_PROTOCOL_OPTIONS */
        tmp = 0u; break;
    case 0x00010113u: /* OID_GEN_MAC_OPTIONS */
        tmp = 0x0000000Du; break; /* COPY_LOOKAHEAD | RECEIVE_SERIALIZED | TRANSFERS_NOT_PEND */
    case 0x00020101u: /* OID_GEN_XMIT_OK */
        tmp = a->xmit_ok; break;
    case 0x00020102u: /* OID_GEN_RCV_OK */
        tmp = a->rcv_ok; break;
    case 0x00020103u: /* OID_GEN_XMIT_ERROR */
        tmp = a->xmit_err; break;
    case 0x00020104u: /* OID_GEN_RCV_ERROR */
        tmp = a->rcv_err; break;
    case 0x00020105u: /* OID_GEN_RCV_NO_BUFFER */
        tmp = a->rcv_no_buf; break;
    case 0x01010101u: /* OID_802_3_PERMANENT_ADDRESS */
    case 0x01010102u: /* OID_802_3_CURRENT_ADDRESS */
        src = a->mac; len = 6u; break;
    case 0x01010103u: /* OID_802_3_MULTICAST_LIST */
        len = 0u; break;
    case 0x01010104u: /* OID_802_3_MAXIMUM_LIST_SIZE */
        tmp = 32u; break;
    case 0x01020101u: /* OID_802_3_RCV_ERROR_ALIGNMENT */
    case 0x01020102u: /* OID_802_3_XMIT_ONE_COLLISION */
    case 0x01020103u: /* OID_802_3_XMIT_MORE_COLLISIONS */
        tmp = 0u; break;
    default:
        *written = 0u;
        *needed = 0u;
        return NDIS_STATUS_INVALID_OID;
    }

    if (buf_len < len) {
        *written = 0u;
        *needed = len;
        return NDIS_STATUS_BUFFER_TOO_SHORT;
    }
    if (len)
        mem_copy(buf, src, len);
    *written = len;
    *needed = 0u;
    return NDIS_STATUS_SUCCESS;
}

static NDIS_STATUS RtlSetInformation(NDIS_HANDLE ctx, ULONG oid, PVOID buf,
                                     ULONG buf_len, ULONG *read, ULONG *needed)
{
    RTL_ADAPTER *a = (RTL_ADAPTER *)ctx;
    switch (oid) {
    case 0x0001010Eu: /* OID_GEN_CURRENT_PACKET_FILTER */
        if (buf_len < 4u) { *needed = 4u; return NDIS_STATUS_INVALID_LENGTH; }
        a->packet_filter = *(ULONG *)buf;
        {
            ULONG rcr = (3u << 11) | (1u << 7) | (6u << 8) | 0x02u; /* APM */
            if (a->packet_filter & 0x08u) rcr |= 0x08u; /* BROADCAST */
            if (a->packet_filter & 0x06u) rcr |= 0x04u; /* MULTICAST / ALL_MULTICAST */
            if (a->packet_filter & 0x20u) rcr |= 0x01u; /* PROMISCUOUS */
            rtl_out32(a, RTL_RCR, rcr);
        }
        *read = 4u; *needed = 0u;
        return NDIS_STATUS_SUCCESS;
    case 0x0001010Fu: /* OID_GEN_CURRENT_LOOKAHEAD */
        if (buf_len < 4u) { *needed = 4u; return NDIS_STATUS_INVALID_LENGTH; }
        a->lookahead = *(ULONG *)buf;
        *read = 4u; *needed = 0u;
        return NDIS_STATUS_SUCCESS;
    case 0x00010112u: /* OID_GEN_PROTOCOL_OPTIONS */
        *read = buf_len; *needed = 0u;
        return NDIS_STATUS_SUCCESS;
    case 0x01010103u: /* OID_802_3_MULTICAST_LIST */
        *read = buf_len; *needed = 0u;
        return NDIS_STATUS_SUCCESS;
    default:
        *read = 0u; *needed = 0u;
        return NDIS_STATUS_INVALID_OID;
    }
}

static NDIS_STATUS RtlReset(BOOLEAN *addr_reset, NDIS_HANDLE ctx)
{
    RTL_ADAPTER *a = (RTL_ADAPTER *)ctx;
    rtl_hw_reset(a);
    rtl_hw_start(a);
    rtl_out16(a, RTL_IMR, RTL_INTR_MASK);
    *addr_reset = FALSE;
    return NDIS_STATUS_SUCCESS;
}

static void RtlHalt(NDIS_HANDLE ctx)
{
    RTL_ADAPTER *a = (RTL_ADAPTER *)ctx;
    if (a->io) {
        rtl_hw_reset(a);
    }
    if (a->irq_registered) {
        NdisMDeregisterInterrupt(&a->interrupt);
        a->irq_registered = 0u;
    }
    if (a->dma_va) {
        MmFreeContiguousMemory(a->dma_va);
        a->dma_va = 0;
    }
    if (a->io) {
        MmUnmapIoSpace((PVOID)a->io, 256u);
        a->io = 0;
    }
}

static NDIS_STATUS RtlInitialize(NDIS_STATUS *open_err, UINT *selected_medium,
                                 UINT *medium_array, UINT medium_count,
                                 NDIS_HANDLE miniport_handle, NDIS_HANDLE cfg_handle)
{
    (void)cfg_handle;
    *open_err = NDIS_STATUS_SUCCESS;

    UINT i;
    for (i = 0u; i < medium_count; ++i) {
        if (medium_array[i] == NdisMedium802_3)
            break;
    }
    if (i == medium_count)
        return NDIS_STATUS_UNSUPPORTED_MEDIA;
    *selected_medium = i;

    /* Probe Bus 0 for Realtek RTL8139 (10ec:8139). */
    ULONG found_slot = 0xffffffffu;
    for (ULONG slot = 0u; slot <= 20u; ++slot) {
        if (slot == 14u)
            continue;
        ULONG id = 0xffffffffu;
        if (HalGetBusDataByOffset(4u, 0u, slot, &id, 0u, 4u) == 4u && id == 0x813910ecu) {
            found_slot = slot;
            break;
        }
    }
    if (found_slot == 0xffffffffu)
        return NDIS_STATUS_ADAPTER_NOT_FOUND;

    ULONG bar0 = 0u;
    HalGetBusDataByOffset(4u, 0u, found_slot, &bar0, 0x10u, 4u);
    if (!(bar0 & 1u))
        return NDIS_STATUS_ADAPTER_NOT_FOUND;
    if ((bar0 & ~3u) == 0u) {
        /* QEMU without PMON ROM leaves BAR0 unassigned (0); assign 0x4000 like 8089B PMON. */
        bar0 = 0x00004001u;
        HalSetBusDataByOffset(4u, 0u, found_slot, &bar0, 0x10u, 4u);
        HalGetBusDataByOffset(4u, 0u, found_slot, &bar0, 0x10u, 4u);
    }
    ULONG io_port = bar0 & ~3u;

    USHORT cmd = 0u;
    HalGetBusDataByOffset(4u, 0u, found_slot, &cmd, 4u, 2u);
    cmd |= 0x0007u; /* I/O + Memory + Bus Master */
    HalSetBusDataByOffset(4u, 0u, found_slot, &cmd, 4u, 2u);

    RTL_ADAPTER *a = &g_adapter;
    mem_zero(a, sizeof(*a));
    a->miniport_handle = miniport_handle;
    a->lookahead = 1500u;

    PHYSICAL_ADDRESS bus_addr = { io_port, 0 };
    PHYSICAL_ADDRESS phys_io = { 0, 0 };
    ULONG addr_space = 1u;
    if (!HalTranslateBusAddress(NdisInterfacePci, 0u, bus_addr, &addr_space, &phys_io))
        return NDIS_STATUS_FAILURE;

    a->io = (volatile UCHAR *)MmMapIoSpace(phys_io, 256u, 0u);
    if (!a->io)
        return NDIS_STATUS_RESOURCES;

    /* Reset NIC and mask all interrupts BEFORE registering Bonito PCI IRQ. */
    rtl_hw_reset(a);
    for (ULONG k = 0u; k < 6u; ++k)
        a->mac[k] = rtl_in8(a, RTL_IDR0 + k);

    PHYSICAL_ADDRESS max_dma = { 0x0fffffffu, 0 };
    a->dma_va = MmAllocateContiguousMemory(DMA_TOTAL_SIZE, max_dma);
    if (!a->dma_va) {
        RtlHalt(a);
        return NDIS_STATUS_RESOURCES;
    }
    PHYSICAL_ADDRESS dma_phys = MmGetPhysicalAddress(a->dma_va);
    ULONG bonito_dma_base = (*(const volatile ULONG *)(uintptr_t)0xbfe00010u) & 0xfffffff0u;
    a->dma_bus = dma_phys.LowPart | bonito_dma_base;
    a->dma_kseg1 = (UCHAR *)(uintptr_t)(0xa0000000u | dma_phys.LowPart);
    /* Writeback+invalidate any stale KSEG0 L1/L2 lines before using KSEG1 DMA buffer. */
    for (ULONG off = 0u; off < DMA_TOTAL_SIZE; off += 32u) {
        ULONG ka = (0x80000000u | dma_phys.LowPart) + off;
        __asm__ volatile("cache 0x15,0(%0)\n\tcache 0x17,0(%0)" :: "r"(ka) : "memory");
    }
    __asm__ volatile("sync" ::: "memory");
    mem_zero(a->dma_kseg1, DMA_TOTAL_SIZE);

    NdisMSetAttributes(miniport_handle, a, TRUE, NdisInterfacePci);

    /* Yeeloong 8089B & QEMU fuloong2e wire slot 7 RTL8139 to bonito_irq 37. */
    ULONG irq_level = 37u;
    if (found_slot != 7u) {
        UCHAR line = 0u;
        HalGetBusDataByOffset(4u, 0u, found_slot, &line, 0x3cu, 1u);
        if (line != 0u && line != 0xffu)
            irq_level = line;
    }

    NDIS_STATUS st = NdisMRegisterInterrupt(&a->interrupt, miniport_handle,
                                            irq_level, irq_level,
                                            TRUE, TRUE, NdisInterruptLevelSensitive);
    if (st != NDIS_STATUS_SUCCESS) {
        RtlHalt(a);
        return st;
    }
    a->irq_registered = 1u;

    rtl_hw_start(a);
    rtl_out16(a, RTL_IMR, RTL_INTR_MASK);
    return NDIS_STATUS_SUCCESS;
}

ULONG DriverEntry(PVOID driver_obj, PVOID reg_path)
{
    NDIS_HANDLE wrapper = 0;
    NdisInitializeWrapper(&wrapper, driver_obj, reg_path, 0);

    NDIS30_MINIPORT_CHARACTERISTICS ch;
    mem_zero(&ch, sizeof(ch));
    ch.MajorNdisVersion        = 3u;
    ch.MinorNdisVersion        = 0u;
    ch.CheckForHangHandler     = (PVOID)RtlCheckForHang;
    ch.DisableInterruptHandler = (PVOID)RtlDisableInterrupt;
    ch.EnableInterruptHandler  = (PVOID)RtlEnableInterrupt;
    ch.HaltHandler             = (PVOID)RtlHalt;
    ch.HandleInterruptHandler  = (PVOID)RtlHandleInterrupt;
    ch.InitializeHandler       = (PVOID)RtlInitialize;
    ch.ISRHandler              = (PVOID)RtlISR;
    ch.QueryInformationHandler = (PVOID)RtlQueryInformation;
    ch.ResetHandler            = (PVOID)RtlReset;
    ch.SendHandler             = (PVOID)RtlSend;
    ch.SetInformationHandler   = (PVOID)RtlSetInformation;
    ch.TransferDataHandler     = (PVOID)RtlTransferData;

    NDIS_STATUS st = NdisMRegisterMiniport(wrapper, &ch, sizeof(ch));
    if (st != NDIS_STATUS_SUCCESS) {
        NdisTerminateWrapper(wrapper, 0);
        return st;
    }
    return NDIS_STATUS_SUCCESS;
}

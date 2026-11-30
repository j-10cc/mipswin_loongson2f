/* USB8089.SYS — M4.2b USB Mass Storage (BOT) & Realtek 0bda:0158 SD Card Reader
 * Exposes persistent hotpluggable removable disk devices:
 *   Slot 0 -> \Device\UsbCard0 (\DosDevices\S:) : Onboard Realtek 0bda:0158 Card Reader
 *   Slot 1 -> \Device\UsbDisk0 (\DosDevices\U:) : External USB Flash / Disk #0
 *   Slot 2 -> \Device\UsbDisk1 (\DosDevices\V:) : External USB Flash / Disk #1
 */
#ifndef USB8089_MSC_H
#define USB8089_MSC_H

#include "usb8089_hid.h"

#define MSC_CBW_SIG 0x43425355u /* 'USBC' */
#define MSC_CSW_SIG 0x53425355u /* 'USBS' */

typedef struct __attribute__((packed)) {
    ULONG dCBWSignature;
    ULONG dCBWTag;
    ULONG dCBWDataTransferLength;
    UCHAR bmCBWFlags;
    UCHAR bCBWLUN;
    UCHAR bCBWCBLength;
    UCHAR CBWCB[16];
} USB_MSC_CBW; /* 31 bytes */

typedef struct __attribute__((packed)) {
    ULONG dCSWSignature;
    ULONG dCSWTag;
    ULONG dCSWDataResidue;
    UCHAR bCSWStatus;
} USB_MSC_CSW; /* 13 bytes */

typedef struct {
    ULONG      dev_present;
    ULONG      dev_idx;
    UCHAR      ifc_num;
    UCHAR      ep_in;
    UCHAR      ep_out;
    UCHAR      max_lun;
    ULONG      cbw_tag;
    ULONG      removable;
    ULONG      media_present;
    ULONG      ejected;
    ULONG      write_protected;
    ULONG      ever_mounted;
    ULONG      block_size;
    ULONG      total_sectors;
    ULONG      part_start_lba;
    ULONG      part_sectors;
    UCHAR      part_type;
    UCHAR      is_fat32;
    ULONG      vol_sig;       /* FNV-1a signature over MBR + partition VBR */
    ULONG      media_gen;     /* Monotonic non-zero generation of current media */
    PVOID      raw_lock_fo;
    ULONG      raw_lock_gen;  /* media_gen bound when raw_lock_fo acquired lease */
    KEVENT_BUF io_lock;
    char       vendor_prod[28];
} USB_MSC_SLOT;

static USB_MSC_SLOT g_msc[USB8089_MAX_SLOTS];
static ULONG        g_msc_media_gen_seq;

static void usb_msc_revoke_lease_locked(USB_MSC_SLOT *s)
{
    s->raw_lock_fo  = 0;
    s->raw_lock_gen = 0u;
}

static ULONG usb_msc_next_media_gen(void)
{
    g_msc_media_gen_seq++;
    if (g_msc_media_gen_seq == 0u)
        g_msc_media_gen_seq = 1u;
    return g_msc_media_gen_seq;
}

static ULONG usb_msc_hash_sector(ULONG h, const UCHAR *sec)
{
    for (ULONG i = 0u; i < 512u; ++i) {
        h ^= (ULONG)sec[i];
        h *= 16777619u;
    }
    return h;
}

static void usb_msc_clear_halt(USB_DEV *dev, UCHAR ep_addr)
{
    usb_hc_control_msg(dev, 0x02u, USB_REQ_CLEAR_FEATURE, 0u /* ENDPOINT_HALT */, ep_addr, 0, 0u, 0);
    UCHAR epn = ep_addr & 0x0fu;
    if (ep_addr & 0x80u) dev->toggle_in[epn] = 0u;
    else                 dev->toggle_out[epn] = 0u;
}

static void usb_msc_bot_reset(USB_MSC_SLOT *s)
{
    USB_DEV *dev = &g_usb.devs[s->dev_idx];
    usb_hc_control_msg(dev, 0x21u, 0xFFu /* BULK_ONLY_RESET */, 0u, s->ifc_num, 0, 0u, 0);
    usb_delay_ms(20u);
    usb_msc_clear_halt(dev, s->ep_in);
    usb_msc_clear_halt(dev, s->ep_out);
    usb_delay_ms(10u);
}

/* RR08: Execute one BOT CBW -> Data -> CSW transaction (caller holds s->io_lock).
 * Separately preserves data-stage status and byte count, validates dCSWDataResidue bounds &
 * consistency against actual USB data transfer, and outputs verified completed bytes. */
static NTSTATUS usb_msc_exec_scsi(USB_MSC_SLOT *s, const UCHAR *cdb, UCHAR cdb_len,
                                  UCHAR is_in, PVOID data_buf, ULONG data_len,
                                  ULONG *xfer_done_out, UCHAR *csw_status_out,
                                  ULONG timeout_ms)
{
    if (xfer_done_out)
        *xfer_done_out = 0u;
    if (csw_status_out)
        *csw_status_out = 0xffu;

    if (!s->dev_present || s->dev_idx >= USB8089_MAX_DEVS)
        return STATUS_DEVICE_NOT_CONNECTED;
    USB_DEV *dev = &g_usb.devs[s->dev_idx];
    if (!dev->active)
        return STATUS_DEVICE_NOT_CONNECTED;

    USB_MSC_CBW cbw;
    usb_mem_zero(&cbw, sizeof(cbw));
    cbw.dCBWSignature          = MSC_CBW_SIG;
    cbw.dCBWTag                = ++s->cbw_tag;
    cbw.dCBWDataTransferLength = data_len;
    cbw.bmCBWFlags             = is_in ? 0x80u : 0x00u;
    cbw.bCBWLUN                = 0u;
    cbw.bCBWCBLength           = cdb_len;
    usb_mem_copy(cbw.CBWCB, cdb, cdb_len);

    ULONG cbw_act = 0u;
    ULONG cmd_to = (timeout_ms < 400u) ? timeout_ms : 600u;
    NTSTATUS cbw_st = usb_hc_bulk_msg(dev, s->ep_out, &cbw, 31u, &cbw_act, cmd_to);
    if (cbw_st != STATUS_SUCCESS || cbw_act != 31u) {
        /* Avoid 1.5s BULK_ONLY_RESET cascade if Realtek 0bda:0158 is in RTS5158 auto-delink sleep */
        if (!(dev->vid == 0x0bdau && dev->pid == 0x0158u && cbw_st == STATUS_IO_TIMEOUT))
            usb_msc_bot_reset(s);
        return STATUS_IO_DEVICE_ERROR;
    }

    NTSTATUS data_st  = STATUS_SUCCESS;
    ULONG    data_act = 0u;
    if (data_len > 0u) {
        UCHAR ep = is_in ? s->ep_in : s->ep_out;
        data_st = usb_hc_bulk_msg(dev, ep, data_buf, data_len, &data_act, timeout_ms);
        if (data_st != STATUS_SUCCESS) {
            /* USB BOT 6.7.2/6.7.3: Clear stalled data pipe before reading CSW! */
            usb_msc_clear_halt(dev, ep);
        }
    }

    USB_MSC_CSW csw;
    usb_mem_zero(&csw, sizeof(csw));
    ULONG    csw_act = 0u;
    NTSTATUS csw_st  = usb_hc_bulk_msg(dev, s->ep_in, &csw, 13u, &csw_act, 1000u);
    if (csw_st != STATUS_SUCCESS || csw_act != 13u) {
        usb_msc_clear_halt(dev, s->ep_in);
        csw_act = 0u;
        csw_st  = usb_hc_bulk_msg(dev, s->ep_in, &csw, 13u, &csw_act, 1000u);
        if (csw_st != STATUS_SUCCESS || csw_act != 13u) {
            usb_msc_bot_reset(s);
            return STATUS_IO_DEVICE_ERROR;
        }
    }

    if (csw.dCSWSignature != MSC_CSW_SIG || csw.dCSWTag != cbw.dCBWTag ||
        csw.bCSWStatus > 2u || csw.bCSWStatus == 2u || csw.dCSWDataResidue > data_len) {
        usb_msc_bot_reset(s);
        return STATUS_IO_DEVICE_ERROR;
    }

    if (csw_status_out)
        *csw_status_out = csw.bCSWStatus;

    if (csw.bCSWStatus != 0u)
        return STATUS_UNSUCCESSFUL;

    ULONG csw_done = data_len - csw.dCSWDataResidue;
    if (data_len > 0u) {
        if (data_st != STATUS_SUCCESS || csw_done > data_act) {
            /* Transport error or CSW claims more bytes than actually moved on bus -> BOT reset */
            usb_msc_bot_reset(s);
            return STATUS_IO_DEVICE_ERROR;
        }
        if (!is_in && (data_act != data_len || csw.dCSWDataResidue != 0u)) {
            if (xfer_done_out)
                *xfer_done_out = csw_done;
            return STATUS_IO_DEVICE_ERROR;
        }
    }

    if (xfer_done_out)
        *xfer_done_out = csw_done;
    return STATUS_SUCCESS;
}

static void usb_msc_request_sense(USB_MSC_SLOT *s, UCHAR *sense_key, UCHAR *asc)
{
    UCHAR cdb[6] = { 0x03u, 0u, 0u, 0u, 18u, 0u };
    UCHAR sb[18];
    UCHAR cst = 0u;
    ULONG done = 0u;
    usb_mem_zero(sb, sizeof(sb));
    if (usb_msc_exec_scsi(s, cdb, 6u, 1u, sb, 18u, &done, &cst, 800u) == STATUS_SUCCESS && done >= 3u) {
        if (sense_key) *sense_key = sb[2] & 0x0fu;
        if (asc)       *asc       = (done >= 13u) ? sb[12] : 0u;
    } else {
        if (sense_key) *sense_key = 0xffu;
        if (asc)       *asc       = 0xffu;
    }
}

static NTSTATUS usb_msc_rw_blocks_locked(USB_MSC_SLOT *s, ULONG phys_lba, ULONG count,
                                         UCHAR is_write, UCHAR *buf)
{
    ULONG slot_idx = (ULONG)(s - &g_msc[0]);
    PVOID disk_dev = (slot_idx < USB8089_MAX_SLOTS) ? g_usb.disk_devs[slot_idx] : 0;
    ULONG done = 0u;
    while (done < count) {
        ULONG chunk = count - done;
        if (chunk > 64u) chunk = 64u; /* 64 * 512 = 32 KiB max per bounce transfer */
        ULONG lba = phys_lba + done;
        ULONG bytes = chunk * 512u;

        UCHAR cdb[10];
        cdb[0] = is_write ? 0x2Au : 0x28u; /* WRITE(10) / READ(10) */
        cdb[1] = 0u;
        cdb[2] = (UCHAR)(lba >> 24);
        cdb[3] = (UCHAR)(lba >> 16);
        cdb[4] = (UCHAR)(lba >> 8);
        cdb[5] = (UCHAR)(lba & 0xffu);
        cdb[6] = 0u;
        cdb[7] = (UCHAR)(chunk >> 8);
        cdb[8] = (UCHAR)(chunk & 0xffu);
        cdb[9] = 0u;

        NTSTATUS st = STATUS_UNSUCCESSFUL;
        for (ULONG retry = 0u; retry < 2u; ++retry) {
            UCHAR cst = 0u;
            ULONG xfer_done = 0u;
            st = usb_msc_exec_scsi(s, cdb, 10u, is_write ? 0u : 1u,
                                   buf + done * 512u, bytes, &xfer_done, &cst, 3000u);
            if (st == STATUS_SUCCESS) {
                /* RR08: Fixed-block READ(10)/WRITE(10) MUST complete all requested bytes (zero residue) */
                if (xfer_done == bytes)
                    break;
                st = STATUS_IO_DEVICE_ERROR;
            }
            UCHAR sk = 0u, asc = 0u;
            usb_msc_request_sense(s, &sk, &asc);
            if (sk == 0x06u) { /* UNIT ATTENTION: media swapped! Never retry old I/O onto new card! */
                s->media_present = 0u;
                s->is_fat32      = 0u;
                s->media_gen     = 0u;
                usb_msc_revoke_lease_locked(s);
                if (disk_dev) *(ULONG *)((UCHAR *)disk_dev + 0x1cu) |= DO_VERIFY_VOLUME;
                return STATUS_VERIFY_REQUIRED;
            }
            if (sk == 0x02u && asc == 0x3Au) { /* Medium not present */
                s->media_present = 0u;
                s->is_fat32      = 0u;
                s->media_gen     = 0u;
                usb_msc_revoke_lease_locked(s);
                if (disk_dev) *(ULONG *)((UCHAR *)disk_dev + 0x1cu) |= DO_VERIFY_VOLUME;
                return STATUS_NO_MEDIA_IN_DEVICE;
            }
            if (sk == 0x07u) /* Data protect */
                return STATUS_MEDIA_WRITE_PROTECTED;
        }
        if (st != STATUS_SUCCESS)
            return st;

        if (is_write) g_usb.msc_write_sectors += chunk;
        else          g_usb.msc_read_sectors  += chunk;
        done += chunk;
    }
    return STATUS_SUCCESS;
}

static void usb_msc_parse_mbr(USB_MSC_SLOT *s)
{
    s->part_start_lba = 0u;
    s->part_sectors   = s->total_sectors;
    s->part_type      = 0x06u;

    if (s->total_sectors < 16u)
        return;

    UCHAR sec0[512];
    usb_mem_zero(sec0, sizeof(sec0));
    if (usb_msc_rw_blocks_locked(s, 0u, 1u, 0u, sec0) != STATUS_SUCCESS)
        return;

    if (sec0[510] != 0x55u || sec0[511] != 0xAAu)
        return;

    /* Check if sector 0 has a valid MBR partition table */
    ULONG valid_entries = 0u, chosen_lba = 0u, chosen_cnt = 0u;
    UCHAR chosen_type = 0u;
    for (ULONG i = 0u; i < 4u; ++i) {
        const UCHAR *p = &sec0[0x1beu + i * 16u];
        UCHAR boot = p[0];
        UCHAR ptype = p[4];
        ULONG lba = (ULONG)p[8] | ((ULONG)p[9] << 8) | ((ULONG)p[10] << 16) | ((ULONG)p[11] << 24);
        ULONG cnt = (ULONG)p[12] | ((ULONG)p[13] << 8) | ((ULONG)p[14] << 16) | ((ULONG)p[15] << 24);
        if ((boot & 0x7fu) != 0u) {
            valid_entries = 0u;
            break;
        }
        if (ptype == 0u && lba == 0u && cnt == 0u)
            continue;
        if (lba == 0u || cnt == 0u || lba >= s->total_sectors || cnt > (s->total_sectors - lba)) {
            valid_entries = 0u;
            break;
        }
        valid_entries++;
        if (chosen_cnt == 0u || ptype == 0x06u || ptype == 0x04u || ptype == 0x0Eu || ptype == 0x07u) {
            if (chosen_cnt == 0u || (chosen_type != 0x06u && (ptype == 0x06u || ptype == 0x0Eu))) {
                chosen_lba  = lba;
                chosen_cnt  = cnt;
                chosen_type = ptype;
            }
        }
    }

    /* Distinguish Superfloppy VBR (has "FAT12"/"FAT16"/"FAT32"/"NTFS " OEM/FS tag) from MBR */
    ULONG looks_vbr = 0u;
    if (sec0[0] == 0xEBu || sec0[0] == 0xE9u) {
        if ((sec0[0x36] == 'F' && sec0[0x37] == 'A' && sec0[0x38] == 'T') ||
            (sec0[0x52] == 'F' && sec0[0x53] == 'A' && sec0[0x54] == 'T') ||
            (sec0[0x03] == 'N' && sec0[0x04] == 'T' && sec0[0x05] == 'F' && sec0[0x06] == 'S')) {
            looks_vbr = 1u;
        }
    }

    if (valid_entries > 0u && chosen_cnt > 0u && !looks_vbr) {
        s->part_start_lba = chosen_lba;
        s->part_sectors   = chosen_cnt;
        s->part_type      = chosen_type;
    } else if (looks_vbr) {
        s->part_start_lba = 0u;
        s->part_sectors   = s->total_sectors;
        s->part_type      = (sec0[0x52] == 'F' && sec0[0x56] == '2') ? 0x0Cu : 0x06u;
    }

    /* R09/RR07: Inspect actual partition BPB and compute MBR+VBR signature to detect silent card swaps */
    s->is_fat32 = 0u;
    ULONG sig = usb_msc_hash_sector(2166136261u, sec0);
    UCHAR vbr_buf[512];
    const UCHAR *vbr = sec0;
    if (s->part_start_lba != 0u) {
        usb_mem_zero(vbr_buf, sizeof(vbr_buf));
        if (usb_msc_rw_blocks_locked(s, s->part_start_lba, 1u, 0u, vbr_buf) == STATUS_SUCCESS) {
            vbr = vbr_buf;
            sig = usb_msc_hash_sector(sig, vbr_buf);
        } else {
            vbr = 0;
        }
    }
    s->vol_sig = sig;
    if (vbr && vbr[510] == 0x55u && vbr[511] == 0xAAu) {
        ULONG bps   = (ULONG)vbr[11] | ((ULONG)vbr[12] << 8);
        ULONG fsz16 = (ULONG)vbr[22] | ((ULONG)vbr[23] << 8);
        ULONG fsz32 = (ULONG)vbr[36] | ((ULONG)vbr[37] << 8) |
                      ((ULONG)vbr[38] << 16) | ((ULONG)vbr[39] << 24);
        if (bps == 512u && fsz16 == 0u && fsz32 != 0u)
            s->is_fat32 = 1u;
    }
}

/* Probe / refresh media state (caller holds s->io_lock).
 * If verify_content != 0, re-reads READ CAPACITY + MBR/VBR even if media_present==1 so silent
 * same-capacity card swaps without UNIT ATTENTION still advance media_gen and revoke stale leases. */
static NTSTATUS usb_msc_refresh_media_locked_ex(ULONG slot_idx, UCHAR verify_content)
{
    USB_MSC_SLOT *s = &g_msc[slot_idx];
    PVOID disk_dev = g_usb.disk_devs[slot_idx];

    if (!s->dev_present || s->ejected) {
        s->is_fat32  = 0u;
        s->media_gen = 0u;
        usb_msc_revoke_lease_locked(s);
        if (s->media_present) {
            s->media_present = 0u;
            if (disk_dev) *(ULONG *)((UCHAR *)disk_dev + 0x1cu) |= DO_VERIFY_VOLUME;
        }
        return STATUS_NO_MEDIA_IN_DEVICE;
    }

    /* TEST_UNIT_READY (short 250ms timeout on slot 0 card reader to prevent UI stalls) */
    UCHAR tur[6] = { 0x00u, 0u, 0u, 0u, 0u, 0u };
    NTSTATUS ready = STATUS_UNSUCCESSFUL;
    UCHAR unit_attn = 0u;
    ULONG max_tries = (slot_idx == 0u) ? 2u : 3u;
    ULONG tur_to    = (slot_idx == 0u) ? 250u : 600u;
    for (ULONG t = 0u; t < max_tries; ++t) {
        UCHAR cst = 0u;
        ULONG tur_done = 0u;
        NTSTATUS tst = usb_msc_exec_scsi(s, tur, 6u, 0u, 0, 0u, &tur_done, &cst, tur_to);
        if (tst == STATUS_SUCCESS) {
            ready = STATUS_SUCCESS;
            break;
        }
        if (tst == STATUS_IO_DEVICE_ERROR && slot_idx == 0u)
            break; /* 0bda:0158 in RTS5158 auto-delink sleep (no SD card) */
        UCHAR sk = 0u, asc = 0u;
        usb_msc_request_sense(s, &sk, &asc);
        if (sk == 0x06u) { /* UNIT ATTENTION: media changed -> immediately revoke old raw lease! */
            unit_attn = 1u;
            usb_msc_revoke_lease_locked(s);
        }
        if (sk == 0x02u && asc == 0x3Au) /* Medium not present (empty 0bda:0158 slot) */
            break;
        usb_delay_ms(20u);
    }

    if (ready != STATUS_SUCCESS) {
        s->is_fat32      = 0u;
        s->media_gen     = 0u;
        s->total_sectors = 0u;
        s->part_sectors  = 0u;
        usb_msc_revoke_lease_locked(s);
        if (s->media_present) {
            s->media_present = 0u;
            if (disk_dev) *(ULONG *)((UCHAR *)disk_dev + 0x1cu) |= DO_VERIFY_VOLUME;
        }
        return STATUS_NO_MEDIA_IN_DEVICE;
    }

    if (!s->media_present || unit_attn || verify_content || s->total_sectors == 0u || s->media_gen == 0u) {
        ULONG prev_sectors   = s->total_sectors;
        ULONG prev_part_lba  = s->part_start_lba;
        ULONG prev_part_secs = s->part_sectors;
        UCHAR prev_fat32     = s->is_fat32;
        ULONG prev_sig       = s->vol_sig;
        ULONG was_present    = s->media_present;

        UCHAR rcap_cdb[10] = { 0x25u, 0u,0u,0u,0u,0u,0u,0u,0u,0u };
        UCHAR rcap[8];
        UCHAR cst = 0u;
        ULONG rcap_done = 0u;
        usb_mem_zero(rcap, sizeof(rcap));
        if (usb_msc_exec_scsi(s, rcap_cdb, 10u, 1u, rcap, 8u, &rcap_done, &cst, 1000u) != STATUS_SUCCESS ||
            rcap_done != 8u) {
            UCHAR sk = 0u, asc = 0u;
            usb_msc_request_sense(s, &sk, &asc);
            if (sk == 0x06u) unit_attn = 1u;
            rcap_done = 0u;
            if (usb_msc_exec_scsi(s, rcap_cdb, 10u, 1u, rcap, 8u, &rcap_done, &cst, 1000u) != STATUS_SUCCESS ||
                rcap_done != 8u) {
                s->media_present = 0u;
                s->is_fat32      = 0u;
                s->media_gen     = 0u;
                usb_msc_revoke_lease_locked(s);
                return STATUS_NO_MEDIA_IN_DEVICE;
            }
        }

        ULONG last_lba = ((ULONG)rcap[0] << 24) | ((ULONG)rcap[1] << 16) |
                         ((ULONG)rcap[2] << 8)  | (ULONG)rcap[3];
        ULONG blk_sz   = ((ULONG)rcap[4] << 24) | ((ULONG)rcap[5] << 16) |
                         ((ULONG)rcap[6] << 8)  | (ULONG)rcap[7];
        if (blk_sz != 512u || last_lba == 0u) {
            s->media_present = 0u;
            s->is_fat32      = 0u;
            s->media_gen     = 0u;
            usb_msc_revoke_lease_locked(s);
            return STATUS_UNRECOGNIZED_MEDIA;
        }

        /* Optional MODE_SENSE(6): gracefully ignore failure for Realtek 0bda:0158 */
        s->write_protected = 0u;
        UCHAR ms_cdb[6] = { 0x1Au, 0u, 0x3Fu, 0u, 4u, 0u };
        UCHAR ms_buf[4] = { 0, 0, 0, 0 };
        ULONG ms_done = 0u;
        if (usb_msc_exec_scsi(s, ms_cdb, 6u, 1u, ms_buf, 4u, &ms_done, &cst, 500u) == STATUS_SUCCESS &&
            ms_done >= 4u) {
            if (ms_buf[2] & 0x80u)
                s->write_protected = 1u;
        } else {
            UCHAR sk = 0u, asc = 0u;
            usb_msc_request_sense(s, &sk, &asc);
            if (sk == 0x06u) unit_attn = 1u;
        }

        s->block_size    = 512u;
        s->total_sectors = last_lba + 1u;
        usb_msc_parse_mbr(s);

        UCHAR geom_or_sig_changed = (s->total_sectors != prev_sectors ||
                                     s->part_start_lba != prev_part_lba ||
                                     s->part_sectors != prev_part_secs ||
                                     s->is_fat32 != prev_fat32 ||
                                     s->vol_sig != prev_sig) ? 1u : 0u;

        s->media_present = 1u;
        if (!was_present || unit_attn || s->media_gen == 0u || geom_or_sig_changed) {
            s->media_gen = usb_msc_next_media_gen();
            usb_msc_revoke_lease_locked(s);
            if (s->ever_mounted && disk_dev)
                *(ULONG *)((UCHAR *)disk_dev + 0x1cu) |= DO_VERIFY_VOLUME;
        }
    }

    return STATUS_SUCCESS;
}

static NTSTATUS usb_msc_refresh_media_locked(ULONG slot_idx)
{
    return usb_msc_refresh_media_locked_ex(slot_idx, 0u);
}

static void usb_msc_on_device_attach(ULONG dev_idx)
{
    USB_DEV *dev = &g_usb.devs[dev_idx];
    for (ULONG i = 0u; i < dev->num_ifcs; ++i) {
        USB_IFC_DESC_PARSED *ifc = &dev->ifcs[i];
        /* USB Mass Storage (Class 0x08), Bulk-Only Transport (Protocol 0x50) */
        if (ifc->ifc_class != 0x08u || ifc->ifc_proto != 0x50u || !ifc->ep_in || !ifc->ep_out)
            continue;

        /* Slot 0 (S:) is reserved for Realtek 0bda:0158 Card Reader; Slots 1..2 (U:, V:) for U-disks */
        ULONG target_slot = 0xffu;
        if (dev->vid == 0x0bdau && dev->pid == 0x0158u) {
            if (!g_msc[0].dev_present)
                target_slot = 0u;
        } else {
            for (ULONG sl = 1u; sl < USB8089_MAX_SLOTS; ++sl) {
                if (!g_msc[sl].dev_present) { target_slot = sl; break; }
            }
            if (target_slot == 0xffu && !g_msc[0].dev_present)
                target_slot = 0u;
        }
        if (target_slot == 0xffu)
            return;

        USB_MSC_SLOT *s = &g_msc[target_slot];
        usb_lock_wait(&s->io_lock);

        s->dev_present     = 1u;
        s->dev_idx         = dev_idx;
        s->ifc_num         = ifc->ifc_num;
        s->ep_in           = ifc->ep_in;
        s->ep_out          = ifc->ep_out;
        s->media_present   = 0u;
        s->ejected         = 0u;
        s->is_fat32        = 0u;
        s->media_gen       = 0u;
        s->total_sectors   = 0u;
        s->part_start_lba  = 0u;
        s->part_sectors    = 0u;
        usb_msc_revoke_lease_locked(s);
        usb_mem_zero(s->vendor_prod, sizeof(s->vendor_prod));

        dev->driver_role = 4u;
        dev->msc_slot    = target_slot;

        /* INQUIRY (up to 36 bytes; RR08 allows standard short INQUIRY >= 5 bytes) */
        UCHAR inq_cdb[6] = { 0x12u, 0u, 0u, 0u, 36u, 0u };
        UCHAR inq[36];
        UCHAR cst = 0u;
        ULONG inq_done = 0u;
        usb_mem_zero(inq, sizeof(inq));
        if (usb_msc_exec_scsi(s, inq_cdb, 6u, 1u, inq, 36u, &inq_done, &cst, 1000u) == STATUS_SUCCESS &&
            inq_done >= 5u) {
            s->removable = (inq[1] & 0x80u) ? 1u : 0u;
            ULONG p = 0u;
            ULONG max_str = (inq_done < 32u) ? inq_done : 32u;
            for (ULONG k = 8u; k < max_str && p + 1u < sizeof(s->vendor_prod); ++k) {
                UCHAR ch = inq[k];
                if (ch >= 32u && ch < 127u)
                    s->vendor_prod[p++] = (char)ch;
            }
            while (p > 0u && s->vendor_prod[p - 1u] == ' ')
                p--;
            s->vendor_prod[p] = 0;
            if (!dev->product[0] && p > 0u)
                usb_mem_copy(dev->product, s->vendor_prod, p + 1u);
        }

        (void)usb_msc_refresh_media_locked(target_slot);
        usb_lock_release(&s->io_lock);
        return;
    }
}

static void usb_msc_lock_all(UCHAR acquire)
{
    if (acquire) {
        for (ULONG sl = 0u; sl < USB8089_MAX_SLOTS; ++sl)
            usb_lock_wait(&g_msc[sl].io_lock);
    } else {
        for (ULONG sl = USB8089_MAX_SLOTS; sl > 0u; --sl)
            usb_lock_release(&g_msc[sl - 1u].io_lock);
    }
}

static void usb_msc_on_device_detach(ULONG dev_idx)
{
    for (ULONG sl = 0u; sl < USB8089_MAX_SLOTS; ++sl) {
        USB_MSC_SLOT *s = &g_msc[sl];
        if (s->dev_present && s->dev_idx == dev_idx) {
            usb_lock_wait(&s->io_lock);
            s->dev_present   = 0u;
            s->media_present = 0u;
            s->is_fat32      = 0u;
            s->media_gen     = 0u;
            usb_msc_revoke_lease_locked(s);
            s->total_sectors = 0u;
            s->part_sectors  = 0u;
            if (g_usb.disk_devs[sl])
                *(ULONG *)((UCHAR *)g_usb.disk_devs[sl] + 0x1cu) |= DO_VERIFY_VOLUME;
            usb_lock_release(&s->io_lock);
        }
    }
}

/* Explicit on-demand refresh (invoked ONLY by 'usbctl rescan', never in background loops) */
static void usb_msc_poll_removable(void)
{
    for (ULONG sl = 0u; sl < USB8089_MAX_SLOTS; ++sl) {
        USB_MSC_SLOT *s = &g_msc[sl];
        if (!s->dev_present || s->ejected)
            continue;
        usb_lock_wait(&s->io_lock);
        /* RR07: Explicit rescan always revokes prior raw leases and re-verifies MBR/VBR media identity */
        s->media_present = 0u;
        s->media_gen     = 0u;
        usb_msc_revoke_lease_locked(s);
        (void)usb_msc_refresh_media_locked_ex(sl, 1u);
        usb_lock_release(&s->io_lock);
    }
}

/* B02: Synchronize Loongson-2F Write-Back L1 D-cache (cache 1 / 0x15), L2 unified cache
 * (cache 0x17 -> DRAM), and L1 I-cache (cache 0 + DiagI) across every physical page of an MDL
 * so both cached (CCA=3) and uncached (CCA=2) mappings observe coherent sector transfers. */
static void usb_msc_sync_mdl_caches(PVOID mdl_ptr, UCHAR is_read_complete)
{
    if (!mdl_ptr)
        return;
    UCHAR *mdl = (UCHAR *)mdl_ptr;
    ULONG mapped_va = *(ULONG *)(mdl + 0x0cu);
    ULONG byte_cnt  = *(ULONG *)(mdl + 0x14u);
    ULONG byte_off  = *(ULONG *)(mdl + 0x18u);
    ULONG *pfns     = (ULONG *)(mdl + 0x1cu);
    if (byte_cnt == 0u)
        return;

    ULONG pages = ((byte_off & 0xfffu) + byte_cnt + 0xfffu) >> 12;
    UCHAR color_mask = 0u;
    for (ULONG i = 0u; i < pages; ++i) {
        ULONG pfn = pfns[i];
        color_mask |= (UCHAR)(1u << (pfn & 3u));
        if (mapped_va) {
            ULONG va_color = ((mapped_va >> 12) + i) & 3u;
            color_mask |= (UCHAR)(1u << va_color);
        }
    }
    for (ULONG c = 0u; c < 4u; ++c) {
        if (!(color_mask & (1u << c)))
            continue;
        ULONG start = 0x80000000u | (c << 12);
        for (ULONG va = start; va < start + 4096u; va += 32u) {
            __asm__ volatile(
                "cache 1,0(%0)\n\tcache 1,1(%0)\n\tcache 1,2(%0)\n\tcache 1,3(%0)"
                :: "r"(va) : "memory");
            if (is_read_complete) {
                __asm__ volatile(
                    "cache 0,0(%0)\n\tcache 0,1(%0)\n\tcache 0,2(%0)\n\tcache 0,3(%0)"
                    :: "r"(va) : "memory");
            }
        }
    }
    __asm__ volatile("sync" ::: "memory");

    for (ULONG i = 0u; i < pages; ++i) {
        ULONG pfn = pfns[i];
        if (pfn >= 0x10000u)
            continue;
        ULONG k0 = 0x80000000u | (pfn << 12);
        for (ULONG va = k0; va < k0 + 4096u; va += 32u)
            __asm__ volatile("cache 0x15,0(%0)\n\tcache 0x17,0(%0)" :: "r"(va) : "memory");
    }
    if (is_read_complete) {
        ULONG diag_i = 4u;
        __asm__ volatile("mtc0 %0,$22\n\tsync" :: "r"(diag_i) : "memory");
    } else {
        __asm__ volatile("sync" ::: "memory");
    }
}

static ULONG usb_msc_find_slot_by_devobj(PVOID dev_obj)
{
    for (ULONG sl = 0u; sl < USB8089_MAX_SLOTS; ++sl) {
        if (g_usb.disk_devs[sl] == dev_obj)
            return sl;
    }
    return 0xffu;
}

static NTSTATUS usb_msc_dispatch_rw(ULONG sl, PVOID dev_obj, PVOID irp, UCHAR is_write)
{
    UCHAR *irp_b = (UCHAR *)irp;
    UCHAR *stack = *(UCHAR **)(irp_b + 0x60u);
    UCHAR sflags = *(UCHAR *)(stack + 0x02u);
    ULONG dflags = *(ULONG *)((UCHAR *)dev_obj + 0x1cu);

    USB_MSC_SLOT *s = &g_msc[sl];
    /* Fast non-blocking exit for empty/disconnected slots (zero USB traffic, zero UI stall) */
    if (!s->dev_present || !s->media_present)
        return usb_complete_irp(irp, STATUS_NO_MEDIA_IN_DEVICE, 0u, IO_NO_INCREMENT);

    if ((dflags & DO_VERIFY_VOLUME) && !(sflags & SL_OVERRIDE_VERIFY_VOLUME)) {
        IoSetHardErrorOrVerifyDevice(irp, dev_obj);
        return usb_complete_irp(irp, STATUS_VERIFY_REQUIRED, 0u, IO_NO_INCREMENT);
    }

    /* Verified against NT 3.51 MIPS FLOPPY.SYS: Length at stack+4, ByteOffset at stack+12 */
    ULONG length  = *(ULONG *)(stack + 0x04u);
    ULONG off_lo  = *(ULONG *)(stack + 0x0cu);
    LONG  off_hi  = *(LONG *)(stack + 0x10u);
    ULONGLONG byte_off = ((ULONGLONG)(ULONG)off_hi << 32) | (ULONGLONG)off_lo;

    if (length == 0u)
        return usb_complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);
    if ((length & 511u) || (off_lo & 511u))
        return usb_complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);

    UCHAR *buf = (UCHAR *)usb_irp_buffer(irp);
    if (!buf)
        return usb_complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);

    usb_lock_wait(&s->io_lock);
    if (!s->dev_present || !s->media_present) {
        usb_lock_release(&s->io_lock);
        return usb_complete_irp(irp, STATUS_NO_MEDIA_IN_DEVICE, 0u, IO_NO_INCREMENT);
    }

    if (is_write && s->write_protected) {
        usb_lock_release(&s->io_lock);
        return usb_complete_irp(irp, STATUS_MEDIA_WRITE_PROTECTED, 0u, IO_NO_INCREMENT);
    }

    ULONGLONG rel_lba = byte_off >> 9;
    ULONG sec_cnt = length >> 9;
    if (rel_lba >= s->part_sectors || sec_cnt > (s->part_sectors - (ULONG)rel_lba)) {
        usb_lock_release(&s->io_lock);
        return usb_complete_irp(irp, STATUS_NONEXISTENT_SECTOR, 0u, IO_NO_INCREMENT);
    }

    PVOID mdl = *(PVOID *)(irp_b + 0x04u);
    if (is_write && mdl)
        usb_msc_sync_mdl_caches(mdl, 0u);

    s->ever_mounted = 1u;
    NTSTATUS st = usb_msc_rw_blocks_locked(s, s->part_start_lba + (ULONG)rel_lba, sec_cnt, is_write, buf);
    usb_lock_release(&s->io_lock);

    if (!is_write && st == STATUS_SUCCESS && mdl)
        usb_msc_sync_mdl_caches(mdl, 1u);

    return usb_complete_irp(irp, st, (st == STATUS_SUCCESS) ? length : 0u, IO_DISK_INCREMENT);
}

static NTSTATUS usb_msc_dispatch_ioctl(ULONG sl, PVOID dev_obj, PVOID irp)
{
    UCHAR *irp_b  = (UCHAR *)irp;
    UCHAR *stack  = *(UCHAR **)(irp_b + 0x60u);
    UCHAR sflags  = *(UCHAR *)(stack + 0x02u);
    ULONG out_len = *(ULONG *)(stack + 0x04u);
    ULONG code    = *(ULONG *)(stack + 0x0cu);
    PVOID sys_buf = *(PVOID *)(irp_b + 0x0cu);
    ULONG dflags  = *(ULONG *)((UCHAR *)dev_obj + 0x1cu);

    USB_MSC_SLOT *s = &g_msc[sl];

    if (code == IOCTL_DISK_MEDIA_REMOVAL)
        return usb_complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);

    if (code == IOCTL_DISK_EJECT_MEDIA) {
        usb_lock_wait(&s->io_lock);
        s->ejected       = 1u;
        s->media_present = 0u;
        s->is_fat32      = 0u;
        s->media_gen     = 0u;
        usb_msc_revoke_lease_locked(s);
        *(ULONG *)((UCHAR *)dev_obj + 0x1cu) |= DO_VERIFY_VOLUME;
        usb_lock_release(&s->io_lock);
        return usb_complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);
    }

    /* CRITICAL FIX FOR CONTROL.EXE / EXPLORER VOLUME SCANS:
     * Never initiate synchronous USB BOT SCSI transactions or raise CSRSS HardError popups
     * when user/GUI threads probe an empty slot (e.g. empty 0bda:0158 SD card reader on S:
     * or empty V:). Return cached STATUS_NO_MEDIA_IN_DEVICE in < 1 us! */
    if (!s->dev_present || !s->media_present)
        return usb_complete_irp(irp, STATUS_NO_MEDIA_IN_DEVICE, 0u, IO_NO_INCREMENT);

    if ((dflags & DO_VERIFY_VOLUME) && !(sflags & SL_OVERRIDE_VERIFY_VOLUME)) {
        IoSetHardErrorOrVerifyDevice(irp, dev_obj);
        return usb_complete_irp(irp, STATUS_VERIFY_REQUIRED, 0u, IO_NO_INCREMENT);
    }

    switch (code) {
    case IOCTL_DISK_CHECK_VERIFY:
        return usb_complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);

    case IOCTL_DISK_IS_WRITABLE:
        return usb_complete_irp(irp, s->write_protected ? STATUS_MEDIA_WRITE_PROTECTED : STATUS_SUCCESS,
                                0u, IO_NO_INCREMENT);

    case IOCTL_DISK_GET_DRIVE_GEOMETRY:
    case IOCTL_DISK_GET_MEDIA_TYPES: {
        if (out_len < sizeof(DISK_GEOMETRY) || !sys_buf)
            return usb_complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u, IO_NO_INCREMENT);
        ULONG secs = s->part_sectors;
        DISK_GEOMETRY *dg = (DISK_GEOMETRY *)sys_buf;
        usb_mem_zero(dg, sizeof(*dg));
        ULONG spc = 64u * 32u;
        ULONG cyl = secs / spc;
        if (cyl == 0u) cyl = 1u;
        dg->Cylinders.LowPart = cyl;
        dg->Cylinders.HighPart = 0;
        dg->MediaType         = 11u; /* RemovableMedia */
        dg->TracksPerCylinder = 64u;
        dg->SectorsPerTrack   = 32u;
        dg->BytesPerSector    = 512u;
        return usb_complete_irp(irp, STATUS_SUCCESS, sizeof(DISK_GEOMETRY), IO_NO_INCREMENT);
    }

    case IOCTL_DISK_GET_PARTITION_INFO: {
        if (out_len < sizeof(PARTITION_INFORMATION) || !sys_buf)
            return usb_complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u, IO_NO_INCREMENT);
        ULONG start_lba = s->part_start_lba;
        ULONG secs      = s->part_sectors;
        UCHAR ptype     = s->part_type;
        PARTITION_INFORMATION *pi = (PARTITION_INFORMATION *)sys_buf;
        usb_mem_zero(pi, sizeof(*pi));
        ULONGLONG start_b = (ULONGLONG)start_lba * 512ULL;
        ULONGLONG len_b   = (ULONGLONG)secs * 512ULL;
        pi->StartingOffset.LowPart  = (ULONG)(start_b & 0xffffffffULL);
        pi->StartingOffset.HighPart = (LONG)(start_b >> 32);
        pi->PartitionLength.LowPart = (ULONG)(len_b & 0xffffffffULL);
        pi->PartitionLength.HighPart= (LONG)(len_b >> 32);
        pi->HiddenSectors           = start_lba;
        pi->PartitionNumber         = 1u;
        pi->PartitionType           = ptype;
        pi->BootIndicator           = FALSE;
        pi->RecognizedPartition     = TRUE;
        pi->RewritePartition        = FALSE;
        return usb_complete_irp(irp, STATUS_SUCCESS, sizeof(PARTITION_INFORMATION), IO_NO_INCREMENT);
    }

    default:
        return usb_complete_irp(irp, STATUS_INVALID_DEVICE_REQUEST, 0u, IO_NO_INCREMENT);
    }
}

#endif /* USB8089_MSC_H */

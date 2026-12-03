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
    ULONG      sym_created;
    ULONG      block_size;
    ULONG      total_sectors;
    ULONG      part_start_lba;
    ULONG      part_sectors;
    UCHAR      part_type;
    KEVENT_BUF io_lock;
    char       vendor_prod[28];
} USB_MSC_SLOT;

static USB_MSC_SLOT g_msc[USB8089_MAX_SLOTS];

static const WCHAR g_disk_dev_0[] = { '\\','D','e','v','i','c','e','\\','U','s','b','C','a','r','d','0',0 };
static const WCHAR g_disk_dev_1[] = { '\\','D','e','v','i','c','e','\\','U','s','b','D','i','s','k','0',0 };
static const WCHAR g_disk_dev_2[] = { '\\','D','e','v','i','c','e','\\','U','s','b','D','i','s','k','1',0 };

static const WCHAR g_disk_sym_0[] = { '\\','D','o','s','D','e','v','i','c','e','s','\\','S',':',0 };
static const WCHAR g_disk_sym_1[] = { '\\','D','o','s','D','e','v','i','c','e','s','\\','U',':',0 };
static const WCHAR g_disk_sym_2[] = { '\\','D','o','s','D','e','v','i','c','e','s','\\','V',':',0 };

static void usb_make_ustr(UNICODE_STRING *u, const WCHAR *w)
{
    USHORT n = 0u;
    while (w[n]) n++;
    u->Length        = (USHORT)(n * 2u);
    u->MaximumLength = (USHORT)((n + 1u) * 2u);
    u->Buffer        = (WCHAR *)w;
}

static ULONG usb_msc_get_mounted_mask(void)
{
    ULONG m = 0u;
    if (g_msc[0].sym_created) m |= (1u << 18); /* 'S' */
    if (g_msc[1].sym_created) m |= (1u << 20); /* 'U' */
    if (g_msc[2].sym_created) m |= (1u << 21); /* 'V' */
    return m;
}

/* Dynamically mount/unmount \DosDevices\U: (slot 1) & \DosDevices\V: (slot 2) at PASSIVE_LEVEL
 * while keeping \DosDevices\S: (slot 0, onboard SD card reader) permanently resident. */
static void usb_msc_sync_symlink(ULONG sl)
{
    if (sl == 0u || sl >= USB8089_MAX_SLOTS)
        return;

    USB_MSC_SLOT *s = &g_msc[sl];
    ULONG want = (s->dev_present && s->media_present && !s->ejected) ? 1u : 0u;
    if (want == s->sym_created)
        return;

    UNICODE_STRING ud, us;
    usb_make_ustr(&ud, (sl == 1u) ? g_disk_dev_1 : g_disk_dev_2);
    usb_make_ustr(&us, (sl == 1u) ? g_disk_sym_1 : g_disk_sym_2);
    if (want) {
        if (IoCreateSymbolicLink(&us, &ud) == STATUS_SUCCESS)
            s->sym_created = 1u;
    } else {
        IoDeleteSymbolicLink(&us);
        s->sym_created = 0u;
    }

    g_usb.vol_seq = g_usb.vol_seq + 1u;
    KeSetEvent(&g_usb.vol_event, IO_NO_INCREMENT, FALSE);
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

/* Execute one BOT CBW -> Data -> CSW transaction (caller holds s->io_lock) */
static NTSTATUS usb_msc_exec_scsi(USB_MSC_SLOT *s, const UCHAR *cdb, UCHAR cdb_len,
                                  UCHAR is_in, PVOID data_buf, ULONG data_len,
                                  UCHAR *csw_status_out, ULONG timeout_ms)
{
    if (!s->dev_present || s->dev_idx >= USB8089_MAX_DEVS)
        return STATUS_DEVICE_NOT_CONNECTED;
    USB_DEV *dev = &g_usb.devs[s->dev_idx];
    if (!dev->active)
        return STATUS_DEVICE_NOT_CONNECTED;

    UCHAR cbw[31];
    usb_mem_zero(cbw, sizeof(cbw));
    ULONG tag = ++s->cbw_tag;
    cbw[0] = 0x55u; cbw[1] = 0x53u; cbw[2] = 0x42u; cbw[3] = 0x43u; /* 'USBC' */
    cbw[4] = (UCHAR)(tag & 0xffu);
    cbw[5] = (UCHAR)((tag >> 8) & 0xffu);
    cbw[6] = (UCHAR)((tag >> 16) & 0xffu);
    cbw[7] = (UCHAR)((tag >> 24) & 0xffu);
    cbw[8]  = (UCHAR)(data_len & 0xffu);
    cbw[9]  = (UCHAR)((data_len >> 8) & 0xffu);
    cbw[10] = (UCHAR)((data_len >> 16) & 0xffu);
    cbw[11] = (UCHAR)((data_len >> 24) & 0xffu);
    cbw[12] = is_in ? 0x80u : 0x00u;
    cbw[13] = 0u;
    cbw[14] = cdb_len;
    usb_mem_copy(&cbw[15], cdb, cdb_len);

    ULONG act = 0u;
    ULONG cmd_to = (timeout_ms < 400u) ? timeout_ms : 600u;
    NTSTATUS st = usb_hc_bulk_msg(dev, s->ep_out, cbw, 31u, &act, cmd_to);
    if (st != STATUS_SUCCESS || act != 31u) {
        if (!(dev->vid == 0x0bdau && dev->pid == 0x0158u && st == STATUS_IO_TIMEOUT))
            usb_msc_bot_reset(s);
        return STATUS_IO_DEVICE_ERROR;
    }

    if (data_len > 0u) {
        UCHAR ep = is_in ? s->ep_in : s->ep_out;
        st = usb_hc_bulk_msg(dev, ep, data_buf, data_len, &act, timeout_ms);
        if (st != STATUS_SUCCESS) {
            usb_msc_clear_halt(dev, ep);
        }
    }

    UCHAR csw[13];
    usb_mem_zero(csw, sizeof(csw));
    st = usb_hc_bulk_msg(dev, s->ep_in, csw, 13u, &act, 1000u);
    if (st != STATUS_SUCCESS || act < 13u) {
        usb_msc_clear_halt(dev, s->ep_in);
        st = usb_hc_bulk_msg(dev, s->ep_in, csw, 13u, &act, 1000u);
        if (st != STATUS_SUCCESS || act < 13u) {
            usb_msc_bot_reset(s);
            return STATUS_IO_DEVICE_ERROR;
        }
    }

    ULONG csw_sig = (ULONG)csw[0] | ((ULONG)csw[1] << 8) | ((ULONG)csw[2] << 16) | ((ULONG)csw[3] << 24);
    ULONG csw_tag = (ULONG)csw[4] | ((ULONG)csw[5] << 8) | ((ULONG)csw[6] << 16) | ((ULONG)csw[7] << 24);
    UCHAR csw_sts = csw[12];
    if (csw_sig != MSC_CSW_SIG || csw_tag != tag || csw_sts == 2u) {
        usb_msc_bot_reset(s);
        return STATUS_IO_DEVICE_ERROR;
    }

    if (csw_status_out)
        *csw_status_out = csw_sts;
    return (csw_sts == 0u) ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}

static void usb_msc_request_sense(USB_MSC_SLOT *s, UCHAR *sense_key, UCHAR *asc)
{
    UCHAR cdb[6] = { 0x03u, 0u, 0u, 0u, 18u, 0u };
    UCHAR sb[18];
    UCHAR cst = 0u;
    usb_mem_zero(sb, sizeof(sb));
    if (usb_msc_exec_scsi(s, cdb, 6u, 1u, sb, 18u, &cst, 800u) == STATUS_SUCCESS) {
        if (sense_key) *sense_key = sb[2] & 0x0fu;
        if (asc)       *asc       = sb[12];
    } else {
        if (sense_key) *sense_key = 0xffu;
        if (asc)       *asc       = 0xffu;
    }
}

static NTSTATUS usb_msc_rw_blocks_locked(USB_MSC_SLOT *s, ULONG phys_lba, ULONG count,
                                         UCHAR is_write, UCHAR *buf)
{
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
            st = usb_msc_exec_scsi(s, cdb, 10u, is_write ? 0u : 1u,
                                   buf + done * 512u, bytes, &cst, 3000u);
            if (st == STATUS_SUCCESS)
                break;
            UCHAR sk = 0u, asc = 0u;
            usb_msc_request_sense(s, &sk, &asc);
            if (sk == 0x02u && asc == 0x3Au) { /* Medium not present */
                s->media_present = 0u;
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
}

/* Probe / refresh media state (caller holds s->io_lock) */
static NTSTATUS usb_msc_refresh_media_locked(ULONG slot_idx)
{
    USB_MSC_SLOT *s = &g_msc[slot_idx];
    PVOID disk_dev = g_usb.disk_devs[slot_idx];

    if (!s->dev_present || s->ejected) {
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
    ULONG max_tries = (slot_idx == 0u) ? 2u : 12u;
    ULONG tur_to    = (slot_idx == 0u) ? 250u : 600u;
    for (ULONG t = 0u; t < max_tries; ++t) {
        UCHAR cst = 0u;
        NTSTATUS tst = usb_msc_exec_scsi(s, tur, 6u, 0u, 0, 0u, &cst, tur_to);
        if (tst == STATUS_SUCCESS) {
            ready = STATUS_SUCCESS;
            break;
        }
        if (tst == STATUS_IO_DEVICE_ERROR && slot_idx == 0u)
            break; /* 0bda:0158 in RTS5158 auto-delink sleep (no SD card) */
        UCHAR sk = 0u, asc = 0u;
        usb_msc_request_sense(s, &sk, &asc);
        if (sk == 0x06u) /* UNIT ATTENTION: media changed! */
            unit_attn = 1u;
        if (sk == 0x02u && asc == 0x3Au) /* Medium not present (empty slot) */
            break;
        usb_delay_ms((slot_idx == 0u) ? 20u : 50u);
    }

    if (ready != STATUS_SUCCESS) {
        if (s->media_present) {
            s->media_present = 0u;
            s->total_sectors = 0u;
            s->part_sectors  = 0u;
            if (disk_dev) *(ULONG *)((UCHAR *)disk_dev + 0x1cu) |= DO_VERIFY_VOLUME;
        }
        return STATUS_NO_MEDIA_IN_DEVICE;
    }

    if (!s->media_present || unit_attn || s->total_sectors == 0u) {
        UCHAR rcap_cdb[10] = { 0x25u, 0u,0u,0u,0u,0u,0u,0u,0u,0u };
        UCHAR rcap[8];
        UCHAR cst = 0u;
        usb_mem_zero(rcap, sizeof(rcap));
        if (usb_msc_exec_scsi(s, rcap_cdb, 10u, 1u, rcap, 8u, &cst, 1000u) != STATUS_SUCCESS) {
            UCHAR sk = 0u, asc = 0u;
            usb_msc_request_sense(s, &sk, &asc);
            if (usb_msc_exec_scsi(s, rcap_cdb, 10u, 1u, rcap, 8u, &cst, 1000u) != STATUS_SUCCESS)
                return STATUS_NO_MEDIA_IN_DEVICE;
        }

        ULONG last_lba = ((ULONG)rcap[0] << 24) | ((ULONG)rcap[1] << 16) |
                         ((ULONG)rcap[2] << 8)  | (ULONG)rcap[3];
        ULONG blk_sz   = ((ULONG)rcap[4] << 24) | ((ULONG)rcap[5] << 16) |
                         ((ULONG)rcap[6] << 8)  | (ULONG)rcap[7];
        if (blk_sz != 512u || last_lba == 0u)
            return STATUS_UNRECOGNIZED_MEDIA;

        /* Optional MODE_SENSE(6): gracefully ignore failure for Realtek 0bda:0158 */
        s->write_protected = 0u;
        UCHAR ms_cdb[6] = { 0x1Au, 0u, 0x3Fu, 0u, 4u, 0u };
        UCHAR ms_buf[4] = { 0, 0, 0, 0 };
        if (usb_msc_exec_scsi(s, ms_cdb, 6u, 1u, ms_buf, 4u, &cst, 500u) == STATUS_SUCCESS) {
            if (ms_buf[2] & 0x80u)
                s->write_protected = 1u;
        } else {
            UCHAR sk = 0u, asc = 0u;
            usb_msc_request_sense(s, &sk, &asc);
        }

        s->block_size    = 512u;
        s->total_sectors = last_lba + 1u;
        usb_msc_parse_mbr(s);

        ULONG was_present = s->media_present;
        s->media_present = 1u;
        if ((!was_present || unit_attn) && s->ever_mounted && disk_dev)
            *(ULONG *)((UCHAR *)disk_dev + 0x1cu) |= DO_VERIFY_VOLUME;
    }

    return STATUS_SUCCESS;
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
        s->total_sectors   = 0u;
        s->part_start_lba  = 0u;
        s->part_sectors    = 0u;
        usb_mem_zero(s->vendor_prod, sizeof(s->vendor_prod));

        dev->driver_role = 4u;
        dev->msc_slot    = target_slot;

        /* INQUIRY (36 bytes) */
        UCHAR inq_cdb[6] = { 0x12u, 0u, 0u, 0u, 36u, 0u };
        UCHAR inq[36];
        UCHAR cst = 0u;
        usb_mem_zero(inq, sizeof(inq));
        if (usb_msc_exec_scsi(s, inq_cdb, 6u, 1u, inq, 36u, &cst, 1000u) == STATUS_SUCCESS) {
            s->removable = (inq[1] & 0x80u) ? 1u : 0u;
            ULONG p = 0u;
            for (ULONG k = 8u; k < 32u && p + 1u < sizeof(s->vendor_prod); ++k) {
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
        usb_msc_sync_symlink(target_slot);
        return;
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
            s->total_sectors = 0u;
            s->part_sectors  = 0u;
            if (g_usb.disk_devs[sl])
                *(ULONG *)((UCHAR *)g_usb.disk_devs[sl] + 0x1cu) |= DO_VERIFY_VOLUME;
            usb_lock_release(&s->io_lock);
            usb_msc_sync_symlink(sl);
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
        (void)usb_msc_refresh_media_locked(sl);
        usb_lock_release(&s->io_lock);
        usb_msc_sync_symlink(sl);
    }
}

/* Ensure M3 Write-Back L1 D-cache & I-cache coherency when sectors are read into cached MDLs */
static void usb_msc_sync_read_caches(void)
{
    for (ULONG va = 0x80000000u; va < 0x80004000u; va += 32u) {
        __asm__ volatile(
            "cache 1,0(%0)\n\tcache 1,1(%0)\n\tcache 1,2(%0)\n\tcache 1,3(%0)\n\t"
            "cache 0,0(%0)\n\tcache 0,1(%0)\n\tcache 0,2(%0)\n\tcache 0,3(%0)"
            :: "r"(va) : "memory");
    }
    ULONG diag_i = 4u;
    __asm__ volatile("mtc0 %0,$22\n\tsync" :: "r"(diag_i) : "memory");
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

    ULONG length  = *(ULONG *)(stack + 0x04u);
    ULONG off_lo  = *(ULONG *)(stack + 0x0cu);
    ULONG off_hi  = *(ULONG *)(stack + 0x10u);

    if (length == 0u)
        return usb_complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);
    if ((length & 511u) || (off_lo & 511u) || (off_hi >> 9) != 0u)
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

    ULONG rel_lba = (off_lo >> 9) | (off_hi << 23);
    ULONG sec_cnt = length >> 9;
    if (rel_lba >= s->part_sectors || sec_cnt > (s->part_sectors - rel_lba)) {
        usb_lock_release(&s->io_lock);
        return usb_complete_irp(irp, STATUS_NONEXISTENT_SECTOR, 0u, IO_NO_INCREMENT);
    }

    s->ever_mounted = 1u;
    NTSTATUS st = usb_msc_rw_blocks_locked(s, s->part_start_lba + rel_lba, sec_cnt, is_write, buf);
    usb_lock_release(&s->io_lock);

    if (!is_write && st == STATUS_SUCCESS && *(PVOID *)(irp_b + 0x04u))
        usb_msc_sync_read_caches();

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

    if (code == IOCTL_DISK_MEDIA_REMOVAL || code == IOCTL_STORAGE_MEDIA_REMOVAL ||
        code == IOCTL_STORAGE_LOAD_MEDIA)
        return usb_complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);

    if (code == IOCTL_DISK_EJECT_MEDIA || code == IOCTL_STORAGE_EJECT_MEDIA) {
        usb_lock_wait(&s->io_lock);
        s->ejected       = 1u;
        s->media_present = 0u;
        *(ULONG *)((UCHAR *)dev_obj + 0x1cu) |= DO_VERIFY_VOLUME;
        usb_lock_release(&s->io_lock);
        usb_msc_sync_symlink(sl);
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
    case IOCTL_STORAGE_CHECK_VERIFY:
        return usb_complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);

    case IOCTL_DISK_IS_WRITABLE:
        return usb_complete_irp(irp, s->write_protected ? STATUS_MEDIA_WRITE_PROTECTED : STATUS_SUCCESS,
                                0u, IO_NO_INCREMENT);

    case IOCTL_DISK_GET_DRIVE_GEOMETRY:
    case IOCTL_DISK_GET_MEDIA_TYPES:
    case IOCTL_STORAGE_GET_MEDIA_TYPES: {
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
        pi->StartingOffset.LowPart   = start_lba << 9;
        pi->StartingOffset.HighPart  = (LONG)(start_lba >> 23);
        pi->PartitionLength.LowPart  = secs << 9;
        pi->PartitionLength.HighPart = (LONG)(secs >> 23);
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

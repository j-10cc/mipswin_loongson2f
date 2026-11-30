/* USB8089.SYS — Native USB 1.1/2.0 Stack for Windows NT 3.51 MIPS (Lemote Yeeloong 8089B)
 * Combines:
 *   - M4.1: OHCI 1.0 + EHCI 1.0 Host Controllers, Hub Enumeration, M4.3 Wi-Fi URB Exports
 *   - M4.2a: USB HID Keyboard & Mouse (dual-channel hotplug alongside PS/2 i8042prt)
 *   - M4.2b: USB Mass Storage BOT + Realtek 0bda:0158 SD Card Reader (S:, U:, V: hotplug)
 */
#include "usb8089_msc.h"

static const WCHAR g_ctrl_dev_name[] = {
    '\\','D','e','v','i','c','e','\\','U','S','B','8','0','8','9',0
};
static const WCHAR g_ctrl_sym_name[] = {
    '\\','D','o','s','D','e','v','i','c','e','s','\\','U','S','B','8','0','8','9',0
};

static const WCHAR g_kbd_dev_names[4][24] = {
    { '\\','D','e','v','i','c','e','\\','K','e','y','b','o','a','r','d','P','o','r','t','0',0 },
    { '\\','D','e','v','i','c','e','\\','K','e','y','b','o','a','r','d','P','o','r','t','1',0 },
    { '\\','D','e','v','i','c','e','\\','K','e','y','b','o','a','r','d','P','o','r','t','2',0 },
    { '\\','D','e','v','i','c','e','\\','K','e','y','b','o','a','r','d','P','o','r','t','3',0 }
};
static const WCHAR g_mou_dev_names[4][24] = {
    { '\\','D','e','v','i','c','e','\\','P','o','i','n','t','e','r','P','o','r','t','0',0 },
    { '\\','D','e','v','i','c','e','\\','P','o','i','n','t','e','r','P','o','r','t','1',0 },
    { '\\','D','e','v','i','c','e','\\','P','o','i','n','t','e','r','P','o','r','t','2',0 },
    { '\\','D','e','v','i','c','e','\\','P','o','i','n','t','e','r','P','o','r','t','3',0 }
};
static const WCHAR g_kbd_map_path[] = { 'K','e','y','b','o','a','r','d','P','o','r','t',0 };
static const WCHAR g_mou_map_path[] = { 'P','o','i','n','t','e','r','P','o','r','t',0 };
static const WCHAR g_svc_reg_val[]  = {
    '\\','R','e','g','i','s','t','r','y','\\','M','a','c','h','i','n','e','\\','S','y','s','t','e','m',
    '\\','C','u','r','r','e','n','t','C','o','n','t','r','o','l','S','e','t','\\','S','e','r','v','i','c','e','s',
    '\\','u','s','b','8','0','8','9',0
};

static const WCHAR g_disk_dev_0[] = { '\\','D','e','v','i','c','e','\\','U','s','b','C','a','r','d','0',0 };
static const WCHAR g_disk_dev_1[] = { '\\','D','e','v','i','c','e','\\','U','s','b','D','i','s','k','0',0 };
static const WCHAR g_disk_dev_2[] = { '\\','D','e','v','i','c','e','\\','U','s','b','D','i','s','k','1',0 };

static const WCHAR g_disk_sym_0[] = { '\\','D','o','s','D','e','v','i','c','e','s','\\','S',':',0 };
static const WCHAR g_disk_sym_1[] = { '\\','D','o','s','D','e','v','i','c','e','s','\\','U',':',0 };
static const WCHAR g_disk_sym_2[] = { '\\','D','o','s','D','e','v','i','c','e','s','\\','V',':',0 };

static void make_ustr(UNICODE_STRING *u, const WCHAR *w)
{
    USHORT n = 0u;
    while (w[n]) n++;
    u->Length        = (USHORT)(n * 2u);
    u->MaximumLength = (USHORT)((n + 1u) * 2u);
    u->Buffer        = (WCHAR *)w;
}

/* Background hotplug & hub port status monitor (zero SCSI bus traffic when idle!) */
static void Usb8089PollThread(PVOID ctx)
{
    (void)ctx;
    /* Initial scan shortly after boot */
    usb_delay_ms(100u);
    usb_diag_stage(0x504F4C4Cu /* 'POLL' */, 0u);
    usb_poll_root_hubs();
    usb_diag_stage(0x49444C45u /* 'IDLE' */, 0u);

    while (!g_usb.stop_thread) {
        LONGLONG rel = -2500000LL; /* 250 ms Root Hub / External Hub port register check */
        LARGE_INTEGER li = { (ULONG)((ULONGLONG)rel & 0xffffffffULL), (LONG)((ULONGLONG)rel >> 32) };
        (void)KeWaitForSingleObject(&g_usb.rescan_event, 0u, 0, FALSE, &li);
        if (g_usb.stop_thread)
            break;

        KeClearEvent(&g_usb.rescan_event);
        usb_diag_stage(0x504F4C4Cu /* 'POLL' */, g_usb.poll_ticks + 1u);
        usb_poll_root_hubs();
        usb_diag_stage(0x49444C45u /* 'IDLE' */, g_usb.poll_ticks + 1u);
        g_usb.poll_ticks++;
    }

    PsTerminateSystemThread(STATUS_SUCCESS);
}

/* Management IOCTLs on \Device\USB8089 (\\.\USB8089) */
static NTSTATUS usb_ctrl_ioctl(PVOID irp)
{
    UCHAR *irp_b  = (UCHAR *)irp;
    UCHAR *stack  = *(UCHAR **)(irp_b + 0x60u);
    ULONG out_len = *(ULONG *)(stack + 0x04u);
    ULONG in_len  = *(ULONG *)(stack + 0x08u);
    ULONG code    = *(ULONG *)(stack + 0x0cu);
    PVOID buf     = *(PVOID *)(irp_b + 0x0cu);

    switch (code) {
    case IOCTL_USB8089_GET_STATUS: {
        if (!buf || out_len < sizeof(USB8089_STATUS_OUT))
            return usb_complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u, IO_NO_INCREMENT);
        USB8089_STATUS_OUT *o = (USB8089_STATUS_OUT *)buf;
        usb_mem_zero(o, sizeof(*o));
        o->version           = 0x00010500u; /* v1.5.0 (M4.1 + M4.2 + M4.3 4KB Async Bulk URB) */
        o->force_ohci        = g_usb.force_ohci;
        o->hc_count          = g_usb.hc_count;
        o->poll_ticks        = g_usb.poll_ticks;
        o->hid_kbd_events    = g_usb.hid_kbd_events;
        o->hid_mou_events    = g_usb.hid_mou_events;
        o->msc_read_sectors  = g_usb.msc_read_sectors;
        o->msc_write_sectors = g_usb.msc_write_sectors;
        o->kbd_connected     = g_usb.kbd_class_cb ? 1u : 0u;
        o->mou_connected     = g_usb.mou_class_cb ? 1u : 0u;
        o->reap_ticks        = g_usb.reap_ticks;

        ULONG dc = 0u;
        for (ULONG i = 0u; i < USB8089_MAX_DEVS; ++i) {
            if (g_usb.devs[i].active) dc++;
        }
        o->dev_count = dc;

        for (ULONG h = 0u; h < g_usb.hc_count && h < USB8089_MAX_HCS; ++h) {
            USB_HC *hc = &g_usb.hcs[h];
            USB8089_HC_INFO *hi = &o->hcs[h];
            hi->type        = hc->type;
            hi->pci_slot    = hc->pci_slot;
            hi->vendor_dev  = hc->vendor_dev;
            hi->bar0        = hc->bar0_raw;
            hi->irq_level   = hc->irq_level;
            hi->irq_count   = hc->irq_count;
            hi->num_ports   = hc->num_ports;
            hi->operational = hc->operational;
            for (ULONG p = 0u; p < hc->num_ports && p < 6u; ++p) {
                if (hc->type == HC_TYPE_EHCI && hc->op_base)
                    hi->port_status[p] = hc_read32(hc->op_base, EHCI_PORTSC(p));
                else if (hc->type == HC_TYPE_OHCI && hc->mmio)
                    hi->port_status[p] = hc_read32(hc->mmio, OHCI_RHPORTSTATUS(p));
            }
        }
        return usb_complete_irp(irp, STATUS_SUCCESS, sizeof(USB8089_STATUS_OUT), IO_NO_INCREMENT);
    }

    case IOCTL_USB8089_GET_DEVICES: {
        ULONG need = sizeof(USB8089_DEV_INFO) * USB8089_MAX_DEVS;
        if (!buf || out_len < need)
            return usb_complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u, IO_NO_INCREMENT);
        USB8089_DEV_INFO *arr = (USB8089_DEV_INFO *)buf;
        usb_mem_zero(arr, need);
        for (ULONG i = 0u; i < USB8089_MAX_DEVS; ++i) {
            USB_DEV *d = &g_usb.devs[i];
            if (!d->active) continue;
            arr[i].active      = 1u;
            arr[i].hc_index    = d->hc_idx;
            arr[i].hc_type     = (d->hc_idx < g_usb.hc_count) ? g_usb.hcs[d->hc_idx].type : 0u;
            arr[i].port        = d->parent_dev ? d->hub_port : d->root_port;
            arr[i].parent_addr = d->parent_dev ? g_usb.devs[d->parent_dev - 1u].usb_addr : 0u;
            arr[i].usb_addr    = d->usb_addr;
            arr[i].speed       = d->speed;
            arr[i].vid_pid     = ((ULONG)d->vid << 16) | (ULONG)d->pid;
            UCHAR ic = d->num_ifcs ? d->ifcs[0].ifc_class : 0u;
            UCHAR is = d->num_ifcs ? d->ifcs[0].ifc_subclass : 0u;
            UCHAR ip = d->num_ifcs ? d->ifcs[0].ifc_proto : 0u;
            arr[i].class_info  = ((ULONG)d->dev_class << 24) | ((ULONG)ic << 16) | ((ULONG)is << 8) | ip;
            arr[i].driver_role = d->driver_role;
            arr[i].slot_assigned = d->msc_slot;
            usb_mem_copy(arr[i].product, d->product, sizeof(arr[i].product));
        }
        return usb_complete_irp(irp, STATUS_SUCCESS, need, IO_NO_INCREMENT);
    }

    case IOCTL_USB8089_GET_SLOTS: {
        ULONG need = sizeof(USB8089_SLOT_INFO) * USB8089_MAX_SLOTS;
        if (!buf || out_len < need)
            return usb_complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u, IO_NO_INCREMENT);
        USB8089_SLOT_INFO *si = (USB8089_SLOT_INFO *)buf;
        usb_mem_zero(si, need);
        for (ULONG sl = 0u; sl < USB8089_MAX_SLOTS; ++sl) {
            USB_MSC_SLOT *s = &g_msc[sl];
            usb_lock_wait(&s->io_lock);
            si[sl].slot_index      = sl;
            si[sl].dev_present     = s->dev_present;
            si[sl].media_present   = s->media_present;
            si[sl].write_protected = s->write_protected;
            si[sl].removable       = s->removable;
            si[sl].total_sectors   = s->total_sectors;
            si[sl].part_start_lba  = s->part_start_lba;
            si[sl].part_sectors    = s->part_sectors;
            si[sl].part_type       = s->part_type;
            si[sl].is_fat32        = s->is_fat32;
            si[sl].media_gen       = s->media_gen;
            if (s->dev_present && s->dev_idx < USB8089_MAX_DEVS) {
                USB_DEV *d = &g_usb.devs[s->dev_idx];
                si[sl].vid_pid = ((ULONG)d->vid << 16) | d->pid;
            }
            usb_mem_copy(si[sl].vendor_prod, s->vendor_prod, sizeof(si[sl].vendor_prod));
            usb_lock_release(&s->io_lock);
        }
        return usb_complete_irp(irp, STATUS_SUCCESS, need, IO_NO_INCREMENT);
    }

    case IOCTL_USB8089_GET_HID_INFO: {
        ULONG need = sizeof(USB8089_HID_DIAG) * USB8089_MAX_HID_INFO;
        if (!buf || out_len < need)
            return usb_complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u, IO_NO_INCREMENT);
        USB8089_HID_DIAG *hd = (USB8089_HID_DIAG *)buf;
        usb_mem_zero(hd, need);
        for (ULONG i = 0u; i < USB8089_MAX_HID_INFO; ++i) {
            USB_HID_INST *inst = &g_hid[i];
            if (!inst->in_use) continue;
            hd[i].in_use        = 1u;
            hd[i].usb_addr      = (inst->dev_idx < USB8089_MAX_DEVS) ? g_usb.devs[inst->dev_idx].usb_addr : 0u;
            hd[i].ifc_num       = inst->ifc_num;
            hd[i].ep_in         = inst->ep_in;
            hd[i].is_mouse      = inst->is_mouse;
            hd[i].report_id     = inst->report_id;
            if (inst->is_mouse) {
                hd[i].boot_fallback = inst->boot_fallback;
                hd[i].btn_bit_off   = inst->btn_bit_off;
                hd[i].btn_bit_cnt   = inst->btn_bit_cnt;
                hd[i].x_bit_off     = inst->x_bit_off;
                hd[i].x_bit_sz      = inst->x_bit_sz;
                hd[i].y_bit_off     = inst->y_bit_off;
                hd[i].y_bit_sz      = inst->y_bit_sz;
                hd[i].wheel_bit_off = inst->wheel_bit_off;
                hd[i].wheel_bit_sz  = inst->wheel_bit_sz;
            } else {
                hd[i].boot_fallback = inst->kbd_num_bmp;
                hd[i].btn_bit_off   = (UCHAR)inst->kbd_mod_off;
                hd[i].btn_bit_cnt   = inst->kbd_has_arr ? inst->kbd_arr_cnt : 0u;
                hd[i].x_bit_off     = inst->kbd_num_bmp ? inst->kbd_bmp_off[0] : inst->kbd_arr_off;
                hd[i].x_bit_sz      = inst->kbd_num_bmp ? inst->kbd_bmp_umin[0] : 0u;
                hd[i].y_bit_off     = inst->kbd_num_bmp ? inst->kbd_bmp_cnt[0] : 0u;
            }
            hd[i].rdesc_len     = inst->rdesc_len;
            hd[i].pkt_count     = inst->pkt_count;
            hd[i].last_len      = inst->last_len;
            usb_mem_copy(hd[i].last_pkt, inst->last_pkt, 8u);
        }
        return usb_complete_irp(irp, STATUS_SUCCESS, need, IO_NO_INCREMENT);
    }

    case IOCTL_USB8089_DIAG_CTRL: {
        if (!buf || out_len < sizeof(USB_M0_DIAG_SHARED))
            return usb_complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u, IO_NO_INCREMENT);
        if (in_len >= 4u) {
            ULONG cmd = *(ULONG *)buf;
            if ((cmd == 1u || cmd == 2u) && USB_M0_DIAG->magic == M0_DIAG_MAGIC_VAL)
                USB_M0_DIAG->manual_trigger = cmd;
        }
        usb_mem_copy(buf, (const void *)USB_M0_DIAG, sizeof(USB_M0_DIAG_SHARED));
        return usb_complete_irp(irp, STATUS_SUCCESS, sizeof(USB_M0_DIAG_SHARED), IO_NO_INCREMENT);
    }

    case IOCTL_USB8089_SET_MODE: {
        if (!buf || in_len < 4u)
            return usb_complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);
        ULONG force_ohci = (*(ULONG *)buf) ? 1u : 0u;
        usb_hcd_set_mode(force_ohci);
        usb_poll_root_hubs();
        return usb_complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);
    }

    case IOCTL_USB8089_RESCAN: {
        for (ULONG sl = 0u; sl < USB8089_MAX_SLOTS; ++sl)
            g_msc[sl].ejected = 0u;
        KeSetEvent(&g_usb.rescan_event, IO_NO_INCREMENT, FALSE);
        usb_poll_root_hubs();
        usb_msc_poll_removable();
        return usb_complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);
    }

    case IOCTL_USB8089_EJECT_SLOT: {
        if (!buf || in_len < 4u)
            return usb_complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);
        ULONG sl = *(ULONG *)buf;
        if (sl >= USB8089_MAX_SLOTS)
            return usb_complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);
        USB_MSC_SLOT *s = &g_msc[sl];
        usb_lock_wait(&s->io_lock);
        s->ejected       = 1u;
        s->media_present = 0u;
        s->is_fat32      = 0u;
        s->media_gen     = 0u;
        usb_msc_revoke_lease_locked(s);
        if (g_usb.disk_devs[sl])
            *(ULONG *)((UCHAR *)g_usb.disk_devs[sl] + 0x1cu) |= DO_VERIFY_VOLUME;
        usb_lock_release(&s->io_lock);
        return usb_complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);
    }

    case IOCTL_USB8089_RAW_READ: {
        if (!buf || in_len < sizeof(USB8089_RAW_IO_HDR))
            return usb_complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);
        USB8089_RAW_IO_HDR hdr = *(USB8089_RAW_IO_HDR *)buf;
        if (hdr.slot_index >= USB8089_MAX_SLOTS || hdr.sector_count == 0u || hdr.sector_count > 64u)
            return usb_complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);
        ULONG bytes = hdr.sector_count * 512u;
        if (out_len < bytes)
            return usb_complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u, IO_NO_INCREMENT);
        USB_MSC_SLOT *s = &g_msc[hdr.slot_index];
        usb_lock_wait(&s->io_lock);
        NTSTATUS st = STATUS_SUCCESS;
        if (hdr.media_gen != 0u) {
            if (!s->dev_present || !s->media_present)
                st = STATUS_NO_MEDIA_IN_DEVICE;
            else if (s->media_gen != hdr.media_gen)
                st = STATUS_VERIFY_REQUIRED;
        } else {
            st = s->media_present ? STATUS_SUCCESS : usb_msc_refresh_media_locked(hdr.slot_index);
        }
        if (st == STATUS_SUCCESS) {
            ULONG base_lba = hdr.use_raw_disk ? 0u : s->part_start_lba;
            ULONG limit    = hdr.use_raw_disk ? s->total_sectors : s->part_sectors;
            if (hdr.start_lba >= limit || hdr.sector_count > (limit - hdr.start_lba))
                st = STATUS_NONEXISTENT_SECTOR;
            else
                st = usb_msc_rw_blocks_locked(s, base_lba + hdr.start_lba, hdr.sector_count, 0u, (UCHAR *)buf);
        }
        usb_lock_release(&s->io_lock);
        return usb_complete_irp(irp, st, (st == STATUS_SUCCESS) ? bytes : 0u, IO_NO_INCREMENT);
    }

    case IOCTL_USB8089_RAW_LOCK:
    case IOCTL_USB8089_RAW_UNLOCK: {
        if (!buf || in_len < 4u)
            return usb_complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);
        ULONG sl = *(ULONG *)buf;
        if (sl >= USB8089_MAX_SLOTS)
            return usb_complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);
        PVOID file_obj = *(PVOID *)(stack + 0x18u);
        USB_MSC_SLOT *s = &g_msc[sl];
        usb_lock_wait(&s->io_lock);
        NTSTATUS st = STATUS_SUCCESS;
        ULONG out_info = 0u;
        if (code == IOCTL_USB8089_RAW_LOCK) {
            if (!file_obj) {
                st = STATUS_ACCESS_DENIED;
            } else if (s->raw_lock_fo && s->raw_lock_fo != file_obj) {
                st = STATUS_SHARING_VIOLATION;
            } else {
                st = usb_msc_refresh_media_locked_ex(sl, 1u);
                if (st == STATUS_SUCCESS) {
                    if (!s->is_fat32 || s->media_gen == 0u) {
                        st = STATUS_ACCESS_DENIED;
                    } else if (s->write_protected) {
                        st = STATUS_MEDIA_WRITE_PROTECTED;
                    } else {
                        s->raw_lock_fo  = file_obj;
                        s->raw_lock_gen = s->media_gen;
                        if (out_len >= 4u) {
                            *(ULONG *)buf = s->media_gen;
                            out_info      = 4u;
                        }
                    }
                }
            }
        } else {
            if (s->raw_lock_fo == file_obj)
                usb_msc_revoke_lease_locked(s);
        }
        usb_lock_release(&s->io_lock);
        return usb_complete_irp(irp, st, out_info, IO_NO_INCREMENT);
    }

    case IOCTL_USB8089_RAW_WRITE: {
        if (!buf || in_len < sizeof(USB8089_RAW_IO_HDR))
            return usb_complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);
        USB8089_RAW_IO_HDR hdr = *(USB8089_RAW_IO_HDR *)buf;
        if (hdr.slot_index >= USB8089_MAX_SLOTS || hdr.sector_count == 0u || hdr.sector_count > 64u)
            return usb_complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);
        ULONG bytes = hdr.sector_count * 512u;
        if (in_len < sizeof(USB8089_RAW_IO_HDR) + bytes)
            return usb_complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u, IO_NO_INCREMENT);
        PVOID file_obj = *(PVOID *)(stack + 0x18u);
        USB_MSC_SLOT *s = &g_msc[hdr.slot_index];
        usb_lock_wait(&s->io_lock);
        NTSTATUS st = STATUS_SUCCESS;
        /* R09/RR07: Never auto-refresh missing media on RAW_WRITE; require active FAT32 lease + matching media_gen! */
        if (!s->dev_present || !s->media_present) {
            st = STATUS_NO_MEDIA_IN_DEVICE;
        } else if (!s->is_fat32 || !file_obj || s->raw_lock_fo != file_obj) {
            st = STATUS_ACCESS_DENIED;
        } else if (s->media_gen == 0u || s->raw_lock_gen != s->media_gen ||
                   hdr.media_gen == 0u || hdr.media_gen != s->media_gen) {
            st = STATUS_VERIFY_REQUIRED;
        } else if (s->write_protected) {
            st = STATUS_MEDIA_WRITE_PROTECTED;
        } else {
            ULONG base_lba = hdr.use_raw_disk ? 0u : s->part_start_lba;
            ULONG limit    = hdr.use_raw_disk ? s->total_sectors : s->part_sectors;
            if (hdr.start_lba >= limit || hdr.sector_count > (limit - hdr.start_lba))
                st = STATUS_NONEXISTENT_SECTOR;
            else
                st = usb_msc_rw_blocks_locked(s, base_lba + hdr.start_lba, hdr.sector_count,
                                              1u, (UCHAR *)buf + sizeof(USB8089_RAW_IO_HDR));
        }
        usb_lock_release(&s->io_lock);
        return usb_complete_irp(irp, st, (st == STATUS_SUCCESS) ? bytes : 0u, IO_NO_INCREMENT);
    }

    default:
        return usb_complete_irp(irp, STATUS_INVALID_DEVICE_REQUEST, 0u, IO_NO_INCREMENT);
    }
}

/* Unified IRP Dispatchers */
static NTSTATUS Usb8089CreateClose(PVOID dev_obj, PVOID irp)
{
    UCHAR *irp_b = (UCHAR *)irp;
    UCHAR *stack = *(UCHAR **)(irp_b + 0x60u);
    if (stack && stack[0] == IRP_MJ_CLOSE && dev_obj == g_usb.ctrl_dev_obj) {
        PVOID file_obj = *(PVOID *)(stack + 0x18u);
        if (file_obj) {
            for (ULONG sl = 0u; sl < USB8089_MAX_SLOTS; ++sl) {
                USB_MSC_SLOT *s = &g_msc[sl];
                usb_lock_wait(&s->io_lock);
                if (s->raw_lock_fo == file_obj)
                    usb_msc_revoke_lease_locked(s);
                usb_lock_release(&s->io_lock);
            }
        }
    }
    return usb_complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);
}

static NTSTATUS Usb8089FlushShutdown(PVOID dev_obj, PVOID irp)
{
    UCHAR *irp_b = (UCHAR *)irp;
    UCHAR *stack = *(UCHAR **)(irp_b + 0x60u);
    if (stack && stack[0] == IRP_MJ_SHUTDOWN && dev_obj == g_usb.ctrl_dev_obj) {
        g_usb.stop_thread = 1u;
        KeCancelTimer(&g_usb.reap_timer);
        for (ULONG h = 0u; h < g_usb.hc_count; ++h)
            (void)usb_hc_halt_hw(&g_usb.hcs[h]);
    }
    return usb_complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);
}

static NTSTATUS Usb8089Read(PVOID dev_obj, PVOID irp)
{
    ULONG sl = usb_msc_find_slot_by_devobj(dev_obj);
    if (sl != 0xffu)
        return usb_msc_dispatch_rw(sl, dev_obj, irp, 0u);
    return usb_complete_irp(irp, STATUS_INVALID_DEVICE_REQUEST, 0u, IO_NO_INCREMENT);
}

static NTSTATUS Usb8089Write(PVOID dev_obj, PVOID irp)
{
    ULONG sl = usb_msc_find_slot_by_devobj(dev_obj);
    if (sl != 0xffu)
        return usb_msc_dispatch_rw(sl, dev_obj, irp, 1u);
    return usb_complete_irp(irp, STATUS_INVALID_DEVICE_REQUEST, 0u, IO_NO_INCREMENT);
}

static NTSTATUS Usb8089DeviceControl(PVOID dev_obj, PVOID irp)
{
    if (dev_obj == g_usb.ctrl_dev_obj)
        return usb_ctrl_ioctl(irp);
    ULONG sl = usb_msc_find_slot_by_devobj(dev_obj);
    if (sl != 0xffu)
        return usb_msc_dispatch_ioctl(sl, dev_obj, irp);
    if (dev_obj == g_usb.kbd_port_dev || dev_obj == g_usb.mou_port_dev)
        return usb_hid_internal_ioctl(dev_obj, irp);
    return usb_complete_irp(irp, STATUS_INVALID_DEVICE_REQUEST, 0u, IO_NO_INCREMENT);
}

static NTSTATUS Usb8089InternalDeviceControl(PVOID dev_obj, PVOID irp)
{
    if (dev_obj == g_usb.kbd_port_dev || dev_obj == g_usb.mou_port_dev)
        return usb_hid_internal_ioctl(dev_obj, irp);
    return usb_complete_irp(irp, STATUS_INVALID_DEVICE_REQUEST, 0u, IO_NO_INCREMENT);
}

/* R06: Deterministic internal teardown (used on DriverEntry rollback; note USB8089.SYS binds
 * system KeyboardPort/PointerPort in DEVICEMAP, so runtime DriverUnload is intentionally omitted). */
static void Usb8089Teardown(void)
{
    g_usb.stop_thread = 1u;
    KeCancelTimer(&g_usb.reap_timer);
    KeSetEvent(&g_usb.rescan_event, IO_NO_INCREMENT, FALSE);
    if (g_usb.poll_thread_obj) {
        KeWaitForSingleObject(g_usb.poll_thread_obj, 0u, 0, FALSE, 0);
        ObDereferenceObject(g_usb.poll_thread_obj);
        g_usb.poll_thread_obj = 0;
    }

    for (ULONG h = 0u; h < g_usb.hc_count; ++h)
        (void)usb_hc_halt_hw(&g_usb.hcs[h]);

    for (ULONG b = 0u; b < g_usb.irq_bind_count; ++b) {
        if (g_usb.irq_binds[b].irq_obj) {
            IoDisconnectInterrupt(g_usb.irq_binds[b].irq_obj);
            g_usb.irq_binds[b].irq_obj = 0;
        }
    }
    for (ULONG h = 0u; h < g_usb.hc_count; ++h) {
        USB_HC *hc = &g_usb.hcs[h];
        if (!hc->present) continue;
        hc->irq_obj = 0;
        /* RR03: Never return DMA pages to NT pool if HC stop/reset timed out */
        if (hc->dma_va && !hc->dma_quarantined) {
            MmFreeContiguousMemory(hc->dma_va);
            hc->dma_va = 0;
        }
        if (hc->mmio) {
            MmUnmapIoSpace((PVOID)hc->mmio, hc->mmio_size);
            hc->mmio    = 0;
            hc->op_base = 0;
        }
        hc->present = 0u;
    }

    const WCHAR *syms[3] = { g_disk_sym_0, g_disk_sym_1, g_disk_sym_2 };
    for (ULONG sl = 0u; sl < USB8089_MAX_SLOTS; ++sl) {
        UNICODE_STRING us;
        make_ustr(&us, syms[sl]);
        IoDeleteSymbolicLink(&us);
        if (g_usb.disk_devs[sl]) {
            IoDeleteDevice(g_usb.disk_devs[sl]);
            g_usb.disk_devs[sl] = 0;
        }
    }
    if (g_usb.kbd_port_dev) { IoDeleteDevice(g_usb.kbd_port_dev); g_usb.kbd_port_dev = 0; }
    if (g_usb.mou_port_dev) { IoDeleteDevice(g_usb.mou_port_dev); g_usb.mou_port_dev = 0; }

    UNICODE_STRING csym;
    make_ustr(&csym, g_ctrl_sym_name);
    IoDeleteSymbolicLink(&csym);
    if (g_usb.ctrl_dev_obj) { IoDeleteDevice(g_usb.ctrl_dev_obj); g_usb.ctrl_dev_obj = 0; }
}

NTSTATUS DriverEntry(PVOID driver_obj, PVOID reg_path)
{
    usb_mem_zero(&g_usb, sizeof(g_usb));
    usb_mem_zero(g_hid, sizeof(g_hid));
    usb_mem_zero(g_hid_pumps, sizeof(g_hid_pumps));
    usb_mem_zero(g_msc, sizeof(g_msc));

    g_usb.driver_obj = driver_obj;
    /* Register USB8089.SYS image range into resident NT8089B.ELF diagnostic block */
    if (USB_M0_DIAG->magic == M0_DIAG_MAGIC_VAL && driver_obj) {
        USB_M0_DIAG->usb_base = *(ULONG *)((UCHAR *)driver_obj + 0x0cu);
        USB_M0_DIAG->usb_size = *(ULONG *)((UCHAR *)driver_obj + 0x10u);
    }

    g_usb.kbd_typematic.Rate  = 30u;
    g_usb.kbd_typematic.Delay = 250u;

    KeInitializeSpinLock(&g_usb.async_lock);
    KeInitializeDpc(&g_usb.isr_dpc, (PVOID)Usb8089Dpc, 0);
    KeInitializeTimer(&g_usb.reap_timer);
    KeInitializeDpc(&g_usb.reap_dpc, (PVOID)Usb8089ReapTimerDpc, 0);
    KeInitializeEvent(&g_usb.rescan_event, 0u /* NotificationEvent */, FALSE);
    KeInitializeEvent(&g_usb.enum_lock, 1u /* SynchronizationEvent */, TRUE);
    for (ULONG sl = 0u; sl < USB8089_MAX_SLOTS; ++sl)
        KeInitializeEvent(&g_msc[sl].io_lock, 1u /* SynchronizationEvent */, TRUE);

    /* 1. Control device \Device\USB8089 (\DosDevices\USB8089) */
    UNICODE_STRING u_dev, u_sym;
    make_ustr(&u_dev, g_ctrl_dev_name);
    make_ustr(&u_sym, g_ctrl_sym_name);
    NTSTATUS st = IoCreateDevice(driver_obj, 0u, &u_dev, FILE_DEVICE_UNKNOWN,
                                 0u, FALSE, &g_usb.ctrl_dev_obj);
    if (st != STATUS_SUCCESS)
        return st;
    *(ULONG *)((UCHAR *)g_usb.ctrl_dev_obj + 0x1cu) |= DO_BUFFERED_IO;
    IoCreateSymbolicLink(&u_sym, &u_dev);

    /* 2. Virtual Keyboard & Mouse Ports (\Device\KeyboardPortN, \Device\PointerPortN)
     *    registered in HARDWARE\DEVICEMAP right after i8042prt and before Kbdclass/Mouclass */
    const WCHAR *reg_buf = g_svc_reg_val;
    ULONG reg_bytes = sizeof(g_svc_reg_val);
    if (reg_path) {
        UNICODE_STRING *rp = (UNICODE_STRING *)reg_path;
        if (rp->Buffer && rp->Length >= 4u) {
            reg_buf   = rp->Buffer;
            reg_bytes = rp->Length + 2u;
        }
    }

    for (ULONG idx = 0u; idx < 4u; ++idx) {
        UNICODE_STRING u_kbd;
        make_ustr(&u_kbd, g_kbd_dev_names[idx]);
        if (IoCreateDevice(driver_obj, 0u, &u_kbd, FILE_DEVICE_KEYBOARD,
                           0u, FALSE, &g_usb.kbd_port_dev) == STATUS_SUCCESS) {
            *(ULONG *)((UCHAR *)g_usb.kbd_port_dev + 0x1cu) |= DO_BUFFERED_IO;
            RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, g_kbd_map_path,
                                  g_kbd_dev_names[idx], REG_SZ, (PVOID)reg_buf, reg_bytes);
            break;
        }
    }

    for (ULONG idx = 0u; idx < 4u; ++idx) {
        UNICODE_STRING u_mou;
        make_ustr(&u_mou, g_mou_dev_names[idx]);
        if (IoCreateDevice(driver_obj, 0u, &u_mou, FILE_DEVICE_MOUSE,
                           0u, FALSE, &g_usb.mou_port_dev) == STATUS_SUCCESS) {
            *(ULONG *)((UCHAR *)g_usb.mou_port_dev + 0x1cu) |= DO_BUFFERED_IO;
            RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, g_mou_map_path,
                                  g_mou_dev_names[idx], REG_SZ, (PVOID)reg_buf, reg_bytes);
            break;
        }
    }

    /* 3. Persistent Hotpluggable Removable Disk Devices (S:, U:, V:) */
    const WCHAR *ddevs[3] = { g_disk_dev_0, g_disk_dev_1, g_disk_dev_2 };
    const WCHAR *dsyms[3] = { g_disk_sym_0, g_disk_sym_1, g_disk_sym_2 };
    for (ULONG sl = 0u; sl < USB8089_MAX_SLOTS; ++sl) {
        UNICODE_STRING ud, us;
        make_ustr(&ud, ddevs[sl]);
        make_ustr(&us, dsyms[sl]);
        if (IoCreateDevice(driver_obj, 0u, &ud, FILE_DEVICE_DISK,
                           FILE_REMOVABLE_MEDIA, FALSE, &g_usb.disk_devs[sl]) == STATUS_SUCCESS) {
            *(ULONG *)((UCHAR *)g_usb.disk_devs[sl] + 0x1cu) |= DO_DIRECT_IO;
            IoCreateSymbolicLink(&us, &ud);
        }
    }

    /* 4. Install IRP dispatch table (DriverUnload omitted: system KeyboardPort/PointerPort bound) */
    UCHAR *drv = (UCHAR *)driver_obj;
    *(PVOID *)(drv + 0x34u) = 0;
    *(PVOID *)(drv + 0x38u + IRP_MJ_CREATE * 4u)                  = (PVOID)Usb8089CreateClose;
    *(PVOID *)(drv + 0x38u + IRP_MJ_CLOSE * 4u)                   = (PVOID)Usb8089CreateClose;
    *(PVOID *)(drv + 0x38u + IRP_MJ_READ * 4u)                    = (PVOID)Usb8089Read;
    *(PVOID *)(drv + 0x38u + IRP_MJ_WRITE * 4u)                   = (PVOID)Usb8089Write;
    *(PVOID *)(drv + 0x38u + IRP_MJ_FLUSH_BUFFERS * 4u)           = (PVOID)Usb8089FlushShutdown;
    *(PVOID *)(drv + 0x38u + IRP_MJ_DEVICE_CONTROL * 4u)          = (PVOID)Usb8089DeviceControl;
    *(PVOID *)(drv + 0x38u + IRP_MJ_INTERNAL_DEVICE_CONTROL * 4u) = (PVOID)Usb8089InternalDeviceControl;
    *(PVOID *)(drv + 0x38u + IRP_MJ_SHUTDOWN * 4u)                = (PVOID)Usb8089FlushShutdown;
    IoRegisterShutdownNotification(g_usb.ctrl_dev_obj);

    /* 5. Discover & initialize EHCI + OHCI controllers */
    usb_hcd_discover_all();

    /* 6. Start 10 ms (100 Hz) DISPATCH_LEVEL HID/Async periodic reaper */
    {
        LONGLONG rel = -100000LL;
        LARGE_INTEGER due = { (ULONG)((ULONGLONG)rel & 0xffffffffULL), (LONG)((ULONGLONG)rel >> 32) };
        KeSetTimer(&g_usb.reap_timer, due, &g_usb.reap_dpc);
    }

    /* 7. Spawn background hotplug & hub polling kernel thread (with symmetric rollback on failure) */
    HANDLE th = 0;
    NTSTATUS tst = PsCreateSystemThread(&th, 0x001fffffu, 0, 0, 0,
                                        (PVOID)Usb8089PollThread, 0);
    if (tst != STATUS_SUCCESS || !th) {
        IoUnregisterShutdownNotification(g_usb.ctrl_dev_obj);
        Usb8089Teardown();
        return (tst != STATUS_SUCCESS) ? tst : STATUS_INSUFFICIENT_RESOURCES;
    }
    (void)ObReferenceObjectByHandle(th, 0x001fffffu, 0, 0, &g_usb.poll_thread_obj, 0);
    ZwClose(th);

    return STATUS_SUCCESS;
}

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
    '\\','C','u','r','r','e','n','t','C','o','n','t','r','o','l','S','e','r','v','i','c','e','s',
    '\\','u','s','b','8','0','8','9',0
};
static const WCHAR g_dhcp_svc_key[] = {
    '\\','R','e','g','i','s','t','r','y','\\','M','a','c','h','i','n','e','\\','S','y','s','t','e','m',
    '\\','C','u','r','r','e','n','t','C','o','n','t','r','o','l','S','e','t','\\','S','e','r','v','i','c','e','s',
    '\\','D','h','c','p',0
};
static const WCHAR g_ac97_svc_key[] = {
    '\\','R','e','g','i','s','t','r','y','\\','M','a','c','h','i','n','e','\\','S','y','s','t','e','m',
    '\\','C','u','r','r','e','n','t','C','o','n','t','r','o','l','S','e','t','\\','S','e','r','v','i','c','e','s',
    '\\','c','s','5','5','3','6','a','c',0
};
static const WCHAR g_val_imgpath[]  = { 'I','m','a','g','e','P','a','t','h',0 };
static const WCHAR g_val_group[]    = { 'G','r','o','u','p',0 };
static const WCHAR g_val_start[]    = { 'S','t','a','r','t',0 };
static const WCHAR g_grp_base[]     = { 'B','a','s','e',0 };

#define make_ustr usb_make_ustr

/* Runs at Start=1 (SYSTEM_START, before SERVICES.EXE reads the SCM database):
 *   1. Decouples Services\Dhcp from Group="TDI" (setting Group="") when DHCP is installed,
 *      so 28..56s DHCPDISCOVER timeouts on unplugged NICs never stall Workstation/Spooler/
 *      Explorer/SysTray.Exe at desktop logon (Afd.sys remains in Group="TDI").
 *   2. Upgrades any pre-existing Services\cs5536ac Start=2 entry to Start=1 (Group="Base")
 *      so \Device\CS5536AC0 is ready before Winlogon/SysTray starts. */
static void usb_heal_boot_service_order(void)
{
    UNICODE_STRING uk, uv;
    OBJECT_ATTRIBUTES_USB oa;
    UCHAR kvbuf[128] __attribute__((aligned(4)));
    ULONG rlen = 0u;
    HANDLE hk = 0;

    make_ustr(&uk, g_dhcp_svc_key);
    usb_mem_zero(&oa, sizeof(oa));
    oa.Length     = sizeof(oa);
    oa.ObjectName = &uk;
    oa.Attributes = 0x40u; /* OBJ_CASE_INSENSITIVE */
    if (ZwOpenKey(&hk, 0x20019u /* KEY_READ */, &oa) == STATUS_SUCCESS && hk) {
        make_ustr(&uv, g_val_imgpath);
        if (ZwQueryValueKey(hk, &uv, 2u, kvbuf, sizeof(kvbuf), &rlen) == STATUS_SUCCESS && rlen > 14u) {
            make_ustr(&uv, g_val_group);
            rlen = 0u;
            if (ZwQueryValueKey(hk, &uv, 2u, kvbuf, sizeof(kvbuf), &rlen) == STATUS_SUCCESS &&
                rlen >= 14u && (kvbuf[12] != 0u || kvbuf[13] != 0u)) {
                WCHAR empty_w = 0u;
                RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, g_dhcp_svc_key,
                                      g_val_group, REG_SZ, &empty_w, 2u);
            }
        }
        ZwClose(hk);
        hk = 0;
    }

    make_ustr(&uk, g_ac97_svc_key);
    usb_mem_zero(&oa, sizeof(oa));
    oa.Length     = sizeof(oa);
    oa.ObjectName = &uk;
    oa.Attributes = 0x40u;
    if (ZwOpenKey(&hk, 0x20019u /* KEY_READ */, &oa) == STATUS_SUCCESS && hk) {
        make_ustr(&uv, g_val_start);
        rlen = 0u;
        if (ZwQueryValueKey(hk, &uv, 2u, kvbuf, sizeof(kvbuf), &rlen) == STATUS_SUCCESS &&
            rlen >= 16u && *(ULONG *)(kvbuf + 12u) == 2u) {
            ULONG start_sys = 1u;
            RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, g_ac97_svc_key,
                                  g_val_start, REG_DWORD, &start_sys, 4u);
            RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, g_ac97_svc_key,
                                  g_val_group, REG_SZ, (PVOID)g_grp_base, sizeof(g_grp_base));
        }
        ZwClose(hk);
    }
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
        LARGE_INTEGER li = { 0xFFD9DA60u /* -2,500,000 */, -1 };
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

/* Release any exclusive raw-volume transaction locks held by `file_obj` */
static void usb_release_file_locks(PVOID file_obj)
{
    if (!file_obj)
        return;
    for (ULONG sl = 0u; sl < USB8089_MAX_SLOTS; ++sl) {
        USB_MSC_SLOT *s = &g_msc[sl];
        usb_lock_wait(&s->io_lock);
        if (s->exclusive_owner_fo == file_obj) {
            s->exclusive_owner_fo = 0;
            s->exclusive_media_id = 0u;
            KeSetEvent(&s->vol_tx_event, IO_NO_INCREMENT, FALSE);
        }
        usb_lock_release(&s->io_lock);
    }
}

/* Management IOCTLs on \Device\USB8089 (\\.\USB8089) */
static NTSTATUS usb_ctrl_ioctl(PVOID irp)
{
    UCHAR *irp_b    = (UCHAR *)irp;
    UCHAR *stack    = *(UCHAR **)(irp_b + 0x60u);
    ULONG out_len   = *(ULONG *)(stack + 0x04u);
    ULONG in_len    = *(ULONG *)(stack + 0x08u);
    ULONG code      = *(ULONG *)(stack + 0x0cu);
    PVOID file_obj  = *(PVOID *)(stack + 0x18u);
    PVOID buf       = *(PVOID *)(irp_b + 0x0cu);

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
            si[sl].media_id        = s->media_id;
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
        NTSTATUS ej_st = usb_msc_eject_slot(sl);
        return usb_complete_irp(irp, ej_st, 0u, IO_NO_INCREMENT);
    }

    case IOCTL_USB8089_FLUSH_SLOT: {
        if (!buf || in_len < 4u)
            return usb_complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);
        ULONG sl = *(ULONG *)buf;
        ULONG req_mid = (in_len >= sizeof(USB8089_FLUSH_REQ))
                        ? ((const USB8089_FLUSH_REQ *)buf)->media_id : 0u;
        if (sl >= USB8089_MAX_SLOTS)
            return usb_complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);
        USB_MSC_SLOT *s = &g_msc[sl];
        usb_lock_wait(&s->io_lock);
        NTSTATUS fst = STATUS_SUCCESS;
        if (req_mid != 0u && (!s->dev_present || !s->media_present || s->ejected || s->media_id != req_mid)) {
            fst = STATUS_WRONG_VOLUME;
        } else if (!s->dev_present || !s->media_present || s->ejected) {
            fst = STATUS_NO_MEDIA_IN_DEVICE;
        } else {
            fst = usb_msc_sync_cache_locked(s);
        }
        usb_lock_release(&s->io_lock);
        return usb_complete_irp(irp, fst, 0u, IO_NO_INCREMENT);
    }

    case IOCTL_USB8089_VOL_LOCK: {
        if (!buf || in_len < 4u || out_len < 4u || !file_obj)
            return usb_complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);
        ULONG sl = *(ULONG *)buf;
        ULONG tmo_ms = (in_len >= sizeof(USB8089_VOL_LOCK_REQ))
                       ? ((const USB8089_VOL_LOCK_REQ *)buf)->timeout_ms : 15000u;
        if (tmo_ms == 0u) tmo_ms = 15000u;
        if (sl >= USB8089_MAX_SLOTS)
            return usb_complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);
        USB_MSC_SLOT *s = &g_msc[sl];

        ULONG waited = 0u;
        for (;;) {
            usb_lock_wait(&s->io_lock);
            if (s->exclusive_owner_fo == 0 || s->exclusive_owner_fo == file_obj) {
                NTSTATUS mst = s->media_present ? STATUS_SUCCESS : usb_msc_refresh_media_locked(sl);
                if (mst != STATUS_SUCCESS || !s->dev_present || !s->media_present || s->ejected || s->media_id == 0u) {
                    usb_lock_release(&s->io_lock);
                    return usb_complete_irp(irp, STATUS_NO_MEDIA_IN_DEVICE, 0u, IO_NO_INCREMENT);
                }
                s->exclusive_owner_fo = file_obj;
                s->exclusive_media_id = s->media_id;
                *(ULONG *)buf = s->media_id;
                KeClearEvent(&s->vol_tx_event);
                usb_lock_release(&s->io_lock);
                return usb_complete_irp(irp, STATUS_SUCCESS, 4u, IO_NO_INCREMENT);
            }
            KeClearEvent(&s->vol_tx_event);
            usb_lock_release(&s->io_lock);
            if (waited >= tmo_ms || g_usb.stop_thread)
                return usb_complete_irp(irp, STATUS_SHARING_VIOLATION, 0u, IO_NO_INCREMENT);
            LARGE_INTEGER li = { (ULONG)(0u - 200000u), -1 }; /* 20 ms slice */
            (void)KeWaitForSingleObject(&s->vol_tx_event, 0u, 0, FALSE, &li);
            waited += 20u;
        }
    }

    case IOCTL_USB8089_VOL_UNLOCK: {
        if (!buf || in_len < 4u || !file_obj)
            return usb_complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);
        ULONG sl = *(ULONG *)buf;
        if (sl >= USB8089_MAX_SLOTS)
            return usb_complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);
        USB_MSC_SLOT *s = &g_msc[sl];
        usb_lock_wait(&s->io_lock);
        if (s->exclusive_owner_fo == file_obj) {
            s->exclusive_owner_fo = 0;
            s->exclusive_media_id = 0u;
            KeSetEvent(&s->vol_tx_event, IO_NO_INCREMENT, FALSE);
        }
        usb_lock_release(&s->io_lock);
        return usb_complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);
    }

    case IOCTL_USB8089_GET_COUNTERS: {
        if (!buf || out_len < sizeof(USB8089_COUNTERS_OUT))
            return usb_complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u, IO_NO_INCREMENT);
        USB8089_COUNTERS_OUT *co = (USB8089_COUNTERS_OUT *)buf;
        usb_mem_zero(co, sizeof(*co));
        co->msc_sync_count         = g_usb.msc_sync_count;
        co->iaa_reclaim_count      = g_usb.iaa_reclaim_count;
        co->iaa_fallback_count     = g_usb.iaa_fallback_count;
        co->periodic_reclaim_count = g_usb.periodic_reclaim_count;
        co->dpc_barrier_count      = g_usb.dpc_barrier_count;
        co->set_mode_quiesce_count = g_usb.set_mode_quiesce_count;
        co->dma_pinned_count       = g_usb.dma_pinned_count;
        co->unit_attn_abort_count  = g_usb.unit_attn_abort_count;
        return usb_complete_irp(irp, STATUS_SUCCESS, sizeof(USB8089_COUNTERS_OUT), IO_NO_INCREMENT);
    }

#ifdef NT4_TEST_INJECT
    case IOCTL_USB8089_MSC_INJECT: {
        if (!buf || out_len < sizeof(USB8089_INJECT_IO))
            return usb_complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u, IO_NO_INCREMENT);
        USB8089_INJECT_IO req;
        usb_mem_zero(&req, sizeof(req));
        if (in_len >= 16u)
            usb_mem_copy(&req, buf, (in_len < sizeof(req)) ? in_len : sizeof(req));

        ULONG pipe_state_out = 0u;
        if (req.cmd == 1u) {
            g_usb.inject_mode  = req.mode;
            g_usb.inject_param = req.param;
            g_usb.inject_armed = req.count;
        } else if (req.cmd == 2u) {
            g_usb.inject_mode  = 0u;
            g_usb.inject_param = 0u;
            g_usb.inject_armed = 0u;
        } else if (req.cmd == 3u) {
            ULONG sl = req.param & 0xffu;
            ULONG swap_new = (req.param & 0x100u) ? 1u : 0u;
            if (sl < USB8089_MAX_SLOTS) {
                USB_MSC_SLOT *s = &g_msc[sl];
                usb_lock_wait(&s->io_lock);
                if (!swap_new) {
                    usb_msc_invalidate_media_locked(s, g_usb.disk_devs[sl]);
                } else if (s->dev_present) {
                    s->media_present      = 1u;
                    s->ejected            = 0u;
                    s->media_id           = usb_msc_next_media_id();
                    s->exclusive_media_id = 0u;
                    if (g_usb.disk_devs[sl])
                        *(ULONG *)((UCHAR *)g_usb.disk_devs[sl] + 0x1cu) |= DO_VERIFY_VOLUME;
                }
                usb_lock_release(&s->io_lock);
                usb_msc_sync_symlink(sl);
            }
        } else if (req.cmd == 4u) {
            /* Controlled F01 two-generation EHCI/OHCI descriptor state unit check under async_lock */
            ULONG sub = req.mode;
            ULONG hidx = req.param & 0x7u;
            if (hidx < g_usb.hc_count && g_usb.hcs[hidx].present) {
                USB_HC *hc = &g_usb.hcs[hidx];
                UCHAR oirql = 0u;
                KeAcquireSpinLock(&g_usb.async_lock, &oirql);
                if (sub == 1u && hc->type == HC_TYPE_EHCI) {
                    /* Unlink slot 10 (gen N) -> arm IAAD -> unlink slot 11 (gen N+1) while IAAD suppressed */
                    g_usb.inject_mode  = 4u;
                    g_usb.inject_armed = 1u;
                    hc->async_pipes[10].is_periodic   = 0u;
                    hc->async_pipes[10].reclaim_stamp = ++hc->async_reclaim_gen;
                    hc->async_pipes[10].in_use        = USB_PIPE_RECLAIMING;
                    usb_ehci_arm_iaa_locked(hc);
                    hc->async_pipes[11].is_periodic   = 0u;
                    hc->async_pipes[11].reclaim_stamp = ++hc->async_reclaim_gen;
                    hc->async_pipes[11].in_use        = USB_PIPE_RECLAIMING;
                    usb_reclaim_pending_pipes_locked(hc);
                    pipe_state_out = (hc->async_pipes[10].in_use & 0xfu) |
                                     ((hc->async_pipes[11].in_use & 0xfu) << 4) |
                                     ((hc->iaa_armed & 0x1u) << 8);
                } else if (sub == 2u && hc->type == HC_TYPE_EHCI) {
                    /* Deliver ONE single IAA completion: slot 10 MUST free, slot 11 MUST stay RECLAIMING! */
                    if (hc->iaa_armed) {
                        hc->iaa_armed = 0u;
                        hc->async_iaa_acked_gen = hc->iaa_target_gen;
                        g_usb.iaa_reclaim_count++;
                        if ((LONG)(hc->async_reclaim_gen - hc->async_iaa_acked_gen) > 0)
                            usb_ehci_arm_iaa_locked(hc);
                    }
                    usb_reclaim_pending_pipes_locked(hc);
                    pipe_state_out = (hc->async_pipes[10].in_use & 0xfu) |
                                     ((hc->async_pipes[11].in_use & 0xfu) << 4) |
                                     ((hc->iaa_armed & 0x1u) << 8);
                } else if (sub == 3u && hc->type == HC_TYPE_EHCI) {
                    /* Release suppression so second IAA completes slot 11 naturally */
                    g_usb.inject_mode  = 0u;
                    g_usb.inject_armed = 0u;
                    usb_reclaim_pending_pipes_locked(hc);
                    pipe_state_out = (hc->async_pipes[10].in_use & 0xfu) |
                                     ((hc->async_pipes[11].in_use & 0xfu) << 4) |
                                     ((hc->iaa_armed & 0x1u) << 8);
                } else if (sub == 4u && hc->type == HC_TYPE_OHCI) {
                    /* Unlink OHCI slot 10 while frame counter frozen (mode 5 or 6) */
                    g_usb.inject_mode  = (req.count == 6u) ? 6u : 5u;
                    g_usb.inject_armed = 1u;
                    hc->ohci_ple_stop_tick = 0u;
                    hc->async_pipes[10].is_periodic   = 1u;
                    hc->async_pipes[10].reclaim_stamp = ((OHCI_HCCA *)hc->dma_kseg1)->frame_no;
                    hc->async_pipes[10].reclaim_tick  = g_usb.reap_ticks;
                    hc->async_pipes[10].in_use        = USB_PIPE_RECLAIMING;
                    pipe_state_out = hc->async_pipes[10].in_use & 0xfu;
                } else if (sub == 5u && hc->type == HC_TYPE_OHCI) {
                    /* Query OHCI slot 10 state (optionally clearing stuck_ple if req.count==0) */
                    if (req.count == 0u) {
                        g_usb.inject_mode  = 0u;
                        g_usb.inject_armed = 0u;
                        hc->async_pipes[10].in_use = USB_PIPE_FREE;
                        hc->ohci_ple_stop_tick = 0u;
                        hc_write32(hc->mmio, OHCI_CONTROL, hc_read32(hc->mmio, OHCI_CONTROL) | OHCI_CTRL_PLE);
                    }
                    pipe_state_out = (hc->async_pipes[10].in_use & 0xfu) |
                                     ((hc->ohci_ple_stop_tick ? 1u : 0u) << 8);
                }
                KeReleaseSpinLock(&g_usb.async_lock, oirql);
            }
        } else if (req.cmd == 5u) {
            volatile ULONG *f02 = (volatile ULONG *)(uintptr_t)0xa02ff310u;
            if (req.mode != 0u) {
                f02[0] = req.mode;
                f02[1] = 0u;
                f02[2] = 0u;
            }
            pipe_state_out = (f02[1] & 0xffffu) | ((f02[2] == 0xFA110402u ? 1u : 0u) << 16);
        }

        /* Zero entire output buffer first so NO uninitialized kernel bytes ever escape! */
        USB8089_INJECT_IO *out_io = (USB8089_INJECT_IO *)buf;
        usb_mem_zero(out_io, sizeof(*out_io));
        out_io->cmd                    = req.cmd;
        out_io->mode                   = g_usb.inject_mode;
        out_io->param                  = pipe_state_out;
        out_io->count                  = g_usb.inject_armed;
        out_io->msc_sync_count         = g_usb.msc_sync_count;
        out_io->iaa_reclaim_count      = g_usb.iaa_reclaim_count;
        out_io->iaa_fallback_count     = g_usb.iaa_fallback_count;
        out_io->periodic_reclaim_count = g_usb.periodic_reclaim_count;
        if (req.cmd == 6u) {
            volatile ULONG *ql = (volatile ULONG *)(uintptr_t)0xa02ff320u;
            out_io->mode  = ql[0];
            out_io->param = (ql[1] << 28) | (ql[3] & 0x0fffffffu);
            out_io->count = ql[2];
        }
        return usb_complete_irp(irp, STATUS_SUCCESS, sizeof(USB8089_INJECT_IO), IO_NO_INCREMENT);
    }
#endif

    case IOCTL_USB8089_WAIT_VOL_CHANGE: {
        if (!buf || out_len < sizeof(USB8089_VOL_STATE))
            return usb_complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u, IO_NO_INCREMENT);
        ULONG last_seq = (in_len >= 4u) ? *(ULONG *)buf : 0xffffffffu;
        if (g_usb.vol_seq == last_seq && !g_usb.stop_thread) {
            KeClearEvent(&g_usb.vol_event);
            if (g_usb.vol_seq == last_seq && !g_usb.stop_thread) {
                LARGE_INTEGER li = { (ULONG)(0u - 5000000u), -1 }; /* 500 ms wait */
                (void)KeWaitForSingleObject(&g_usb.vol_event, 0u, 0, FALSE, &li);
            }
        }
        USB8089_VOL_STATE *vs = (USB8089_VOL_STATE *)buf;
        vs->seq          = g_usb.vol_seq;
        vs->mounted_mask = usb_msc_get_mounted_mask();
        return usb_complete_irp(irp, STATUS_SUCCESS, sizeof(USB8089_VOL_STATE), IO_NO_INCREMENT);
    }

    case IOCTL_USB8089_RAW_READ: {
        if (!buf || in_len < 16u)
            return usb_complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);
        USB8089_RAW_IO_HDR hdr;
        usb_mem_zero(&hdr, sizeof(hdr));
        usb_mem_copy(&hdr, buf, (in_len >= sizeof(hdr)) ? sizeof(hdr) : 16u);
        if (hdr.slot_index >= USB8089_MAX_SLOTS || hdr.sector_count == 0u || hdr.sector_count > 64u)
            return usb_complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);
        ULONG bytes = hdr.sector_count * 512u;
        if (out_len < bytes)
            return usb_complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u, IO_NO_INCREMENT);
        USB_MSC_SLOT *s = &g_msc[hdr.slot_index];
        usb_lock_wait(&s->io_lock);
        NTSTATUS st = STATUS_SUCCESS;
        if (hdr.media_id != 0u) {
            if (!s->dev_present || !s->media_present || s->ejected || s->media_id != hdr.media_id)
                st = STATUS_WRONG_VOLUME;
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

    case IOCTL_USB8089_RAW_WRITE: {
        if (!buf || in_len < sizeof(USB8089_RAW_IO_HDR))
            return usb_complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);
        USB8089_RAW_IO_HDR hdr;
        usb_mem_copy(&hdr, buf, sizeof(hdr));
        if (hdr.slot_index >= USB8089_MAX_SLOTS || hdr.sector_count == 0u || hdr.sector_count > 64u)
            return usb_complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);
        ULONG bytes = hdr.sector_count * 512u;
        if (in_len < sizeof(USB8089_RAW_IO_HDR) + bytes)
            return usb_complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u, IO_NO_INCREMENT);
        USB_MSC_SLOT *s = &g_msc[hdr.slot_index];
        usb_lock_wait(&s->io_lock);
        NTSTATUS st = STATUS_SUCCESS;
        if (!file_obj || s->exclusive_owner_fo != file_obj) {
            st = STATUS_ACCESS_DENIED;
        } else if (hdr.media_id == 0u || !s->dev_present || !s->media_present || s->ejected ||
                   s->media_id != hdr.media_id || s->exclusive_media_id != hdr.media_id) {
            st = STATUS_WRONG_VOLUME;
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
    (void)dev_obj;
    UCHAR *stack = *(UCHAR **)((UCHAR *)irp + 0x60u);
    UCHAR mj     = *(UCHAR *)(stack + 0x00u);
    PVOID fobj   = *(PVOID *)(stack + 0x18u);
    if (mj == IRP_MJ_CREATE && g_usb.stop_thread)
        return usb_complete_irp(irp, STATUS_DELETE_PENDING, 0u, IO_NO_INCREMENT);
    if (mj == IRP_MJ_CLOSE || mj == IRP_MJ_CLEANUP)
        usb_release_file_locks(fobj);
    return usb_complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);
}

static NTSTATUS Usb8089FlushShutdown(PVOID dev_obj, PVOID irp)
{
    if (g_usb.stop_thread)
        return usb_complete_irp(irp, STATUS_DELETE_PENDING, 0u, IO_NO_INCREMENT);
    usb_io_enter();
    UCHAR *stack  = *(UCHAR **)((UCHAR *)irp + 0x60u);
    UCHAR mj      = *(UCHAR *)(stack + 0x00u);
    UCHAR sflags  = *(UCHAR *)(stack + 0x02u);
    NTSTATUS st   = STATUS_SUCCESS;

    ULONG sl = usb_msc_find_slot_by_devobj(dev_obj);
    if (mj == IRP_MJ_FLUSH_BUFFERS && sl != 0xffu) {
        ULONG dflags = *(ULONG *)((UCHAR *)dev_obj + 0x1cu);
        USB_MSC_SLOT *s = &g_msc[sl];
        if (!s->dev_present || !s->media_present) {
            st = STATUS_NO_MEDIA_IN_DEVICE;
        } else if ((dflags & DO_VERIFY_VOLUME) && !(sflags & SL_OVERRIDE_VERIFY_VOLUME)) {
            IoSetHardErrorOrVerifyDevice(irp, dev_obj);
            st = STATUS_VERIFY_REQUIRED;
        } else {
            usb_lock_wait(&s->io_lock);
            st = usb_msc_sync_cache_locked(s);
            usb_lock_release(&s->io_lock);
        }
    } else {
        for (ULONG i = 0u; i < USB8089_MAX_SLOTS; ++i) {
            USB_MSC_SLOT *s = &g_msc[i];
            usb_lock_wait(&s->io_lock);
            if (s->dev_present && s->media_present && !s->write_protected) {
                NTSTATUS cst = usb_msc_sync_cache_locked(s);
                if (mj == IRP_MJ_FLUSH_BUFFERS && st == STATUS_SUCCESS && cst != STATUS_SUCCESS)
                    st = cst;
            }
            usb_lock_release(&s->io_lock);
        }
    }

    usb_io_leave();
    return usb_complete_irp(irp, st, 0u, IO_NO_INCREMENT);
}

static NTSTATUS Usb8089Read(PVOID dev_obj, PVOID irp)
{
    if (g_usb.stop_thread)
        return usb_complete_irp(irp, STATUS_DELETE_PENDING, 0u, IO_NO_INCREMENT);
    usb_io_enter();
    ULONG sl = usb_msc_find_slot_by_devobj(dev_obj);
    NTSTATUS st = (sl != 0xffu)
                  ? usb_msc_dispatch_rw(sl, dev_obj, irp, 0u)
                  : usb_complete_irp(irp, STATUS_INVALID_DEVICE_REQUEST, 0u, IO_NO_INCREMENT);
    usb_io_leave();
    return st;
}

static NTSTATUS Usb8089Write(PVOID dev_obj, PVOID irp)
{
    if (g_usb.stop_thread)
        return usb_complete_irp(irp, STATUS_DELETE_PENDING, 0u, IO_NO_INCREMENT);
    usb_io_enter();
    ULONG sl = usb_msc_find_slot_by_devobj(dev_obj);
    NTSTATUS st = (sl != 0xffu)
                  ? usb_msc_dispatch_rw(sl, dev_obj, irp, 1u)
                  : usb_complete_irp(irp, STATUS_INVALID_DEVICE_REQUEST, 0u, IO_NO_INCREMENT);
    usb_io_leave();
    return st;
}

static NTSTATUS Usb8089DeviceControl(PVOID dev_obj, PVOID irp)
{
    if (g_usb.stop_thread)
        return usb_complete_irp(irp, STATUS_DELETE_PENDING, 0u, IO_NO_INCREMENT);
    usb_io_enter();
    NTSTATUS st;
    if (dev_obj == g_usb.ctrl_dev_obj) {
        st = usb_ctrl_ioctl(irp);
    } else {
        ULONG sl = usb_msc_find_slot_by_devobj(dev_obj);
        if (sl != 0xffu)
            st = usb_msc_dispatch_ioctl(sl, dev_obj, irp);
        else if (dev_obj == g_usb.kbd_port_dev || dev_obj == g_usb.mou_port_dev)
            st = usb_hid_internal_ioctl(dev_obj, irp);
        else
            st = usb_complete_irp(irp, STATUS_INVALID_DEVICE_REQUEST, 0u, IO_NO_INCREMENT);
    }
    usb_io_leave();
    return st;
}

static NTSTATUS Usb8089InternalDeviceControl(PVOID dev_obj, PVOID irp)
{
    if (g_usb.stop_thread)
        return usb_complete_irp(irp, STATUS_DELETE_PENDING, 0u, IO_NO_INCREMENT);
    usb_io_enter();
    NTSTATUS st = (dev_obj == g_usb.kbd_port_dev || dev_obj == g_usb.mou_port_dev)
                  ? usb_hid_internal_ioctl(dev_obj, irp)
                  : usb_complete_irp(irp, STATUS_INVALID_DEVICE_REQUEST, 0u, IO_NO_INCREMENT);
    usb_io_leave();
    return st;
}

static void Usb8089Unload(PVOID driver_obj)
{
    (void)driver_obj;
    g_usb.stop_thread = 1u;
    if (g_usb.ctrl_dev_obj)
        IoUnregisterShutdownNotification(g_usb.ctrl_dev_obj);

    KeCancelTimer(&g_usb.reap_timer);
    KeSetEvent(&g_usb.rescan_event, IO_NO_INCREMENT, FALSE);
    KeSetEvent(&g_usb.vol_event, IO_NO_INCREMENT, FALSE);
    for (ULONG sl = 0u; sl < USB8089_MAX_SLOTS; ++sl)
        KeSetEvent(&g_msc[sl].vol_tx_event, IO_NO_INCREMENT, FALSE);
    for (ULONG h = 0u; h < g_usb.hc_count; ++h) {
        if (g_usb.hcs[h].present)
            KeSetEvent(&g_usb.hcs[h].done_event, IO_NO_INCREMENT, FALSE);
    }

    /* Wait for background PollThread to terminate completely before touching HCs/DMA */
    if (g_usb.poll_thread_obj) {
        KeWaitForSingleObject(g_usb.poll_thread_obj, 0u, 0, FALSE, 0);
        ObfDereferenceObject(g_usb.poll_thread_obj);
        g_usb.poll_thread_obj = 0;
    }

    /* Mask hardware interrupts first, then disconnect ISR vectors on all CPUs */
    for (ULONG h = 0u; h < g_usb.hc_count; ++h) {
        USB_HC *hc = &g_usb.hcs[h];
        if (!hc->present) continue;
        if (hc->type == HC_TYPE_OHCI && hc->mmio)
            hc_write32(hc->mmio, OHCI_INTRDISABLE, 0x8000007fu);
        else if (hc->type == HC_TYPE_EHCI && hc->op_base)
            hc_write32(hc->op_base, EHCI_USBINTR, 0u);
    }
    for (ULONG b = 0u; b < g_usb.irq_bind_count; ++b) {
        if (g_usb.irq_binds[b].irq_obj) {
            IoDisconnectInterrupt(g_usb.irq_binds[b].irq_obj);
            g_usb.irq_binds[b].irq_obj = 0;
        }
    }
    KeCancelTimer(&g_usb.reap_timer);

    /* Drain any queued-but-unentered processor DPCs deterministically via FIFO barrier DPC */
    usb_flush_queued_dpcs();

    /* Drain any in-flight DPCs that dropped async_lock for callbacks, and active IRP/URB callers */
    for (;;) {
        UCHAR oirql = 0u;
        KeAcquireSpinLock(&g_usb.async_lock, &oirql);
        ULONG busy = g_usb.dpc_active_count | g_usb.active_io_count;
        KeReleaseSpinLock(&g_usb.async_lock, oirql);
        if (!busy)
            break;
        usb_delay_ms(5u);
    }

    /* Stop HC DMA engines and confirm hardware halt BEFORE freeing contiguous DMA pages (NT4-F02) */
    ULONG pinned_any = 0u;
    for (ULONG h = 0u; h < g_usb.hc_count; ++h) {
        USB_HC *hc = &g_usb.hcs[h];
        if (!hc->present) continue;
        hc->operational = 0u;
        BOOLEAN halted = usb_hc_quiesce_hw(hc, TRUE);
        if (halted && !hc->dma_pinned) {
            if (hc->dma_va) {
                MmFreeContiguousMemory(hc->dma_va);
                hc->dma_va = 0;
            }
        } else {
            /* Fail-safe: controller did not prove DMA halt — keep 96 KiB DMA region pinned! */
            hc->dma_pinned = 1u;
            g_usb.dma_pinned_count++;
            pinned_any++;
        }
        if (hc->mmio) {
            MmUnmapIoSpace((PVOID)hc->mmio, hc->mmio_size);
            hc->mmio = 0;
        }
    }
    if (pinned_any && USB_M0_DIAG->magic == M0_DIAG_MAGIC_VAL) {
        USB_M0_DIAG->usb_last_err = 0xDEAD0402u;
        USB_M0_DIAG->usb_detail   = pinned_any;
    }
#ifdef NT4_TEST_INJECT
    if (pinned_any)
        *(volatile ULONG *)(uintptr_t)0xa02ff314u = pinned_any;
#endif

    const WCHAR *syms[3] = { g_disk_sym_0, g_disk_sym_1, g_disk_sym_2 };
    for (ULONG sl = 0u; sl < USB8089_MAX_SLOTS; ++sl) {
        if (g_msc[sl].sym_created) {
            UNICODE_STRING us;
            make_ustr(&us, syms[sl]);
            IoDeleteSymbolicLink(&us);
            g_msc[sl].sym_created = 0u;
        }
        if (g_usb.disk_devs[sl])
            IoDeleteDevice(g_usb.disk_devs[sl]);
    }
    if (g_usb.kbd_port_dev) IoDeleteDevice(g_usb.kbd_port_dev);
    if (g_usb.mou_port_dev) IoDeleteDevice(g_usb.mou_port_dev);

    UNICODE_STRING csym;
    make_ustr(&csym, g_ctrl_sym_name);
    IoDeleteSymbolicLink(&csym);
    if (g_usb.ctrl_dev_obj) IoDeleteDevice(g_usb.ctrl_dev_obj);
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

    usb_heal_boot_service_order();

    KeInitializeSpinLock(&g_usb.async_lock);
    KeInitializeDpc(&g_usb.isr_dpc, (PVOID)Usb8089Dpc, 0);
    KeInitializeTimer(&g_usb.reap_timer);
    KeInitializeDpc(&g_usb.reap_dpc, (PVOID)Usb8089ReapTimerDpc, 0);
    KeInitializeEvent(&g_usb.rescan_event, 0u /* NotificationEvent */, FALSE);
    KeInitializeEvent(&g_usb.enum_lock, 1u /* SynchronizationEvent */, TRUE);
    KeInitializeEvent(&g_usb.vol_event, 0u /* NotificationEvent */, FALSE);
    g_usb.vol_seq       = 1u;
    g_usb.media_seq_gen = 1u;
    for (ULONG sl = 0u; sl < USB8089_MAX_SLOTS; ++sl) {
        KeInitializeEvent(&g_msc[sl].io_lock, 1u /* SynchronizationEvent */, TRUE);
        KeInitializeEvent(&g_msc[sl].vol_tx_event, 0u /* NotificationEvent */, TRUE);
    }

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

    /* 3. Persistent Disk Device Objects (\Device\UsbCard0, UsbDisk0, UsbDisk1):
     *    - Slot 0 (S: onboard SD card reader) keeps a permanent \DosDevices\S: link;
     *    - Slots 1..2 (U:, V: external USB flash drives) mount \DosDevices\U:/V: dynamically
     *      on insertion and remove them on unplug/eject! */
    const WCHAR *ddevs[3] = { g_disk_dev_0, g_disk_dev_1, g_disk_dev_2 };
    for (ULONG sl = 0u; sl < USB8089_MAX_SLOTS; ++sl) {
        UNICODE_STRING ud;
        make_ustr(&ud, ddevs[sl]);
        if (IoCreateDevice(driver_obj, 0u, &ud, FILE_DEVICE_DISK,
                           FILE_REMOVABLE_MEDIA, FALSE, &g_usb.disk_devs[sl]) == STATUS_SUCCESS) {
            *(ULONG *)((UCHAR *)g_usb.disk_devs[sl] + 0x1cu) |= DO_DIRECT_IO;
            if (sl == 0u) {
                UNICODE_STRING us;
                make_ustr(&us, g_disk_sym_0);
                if (IoCreateSymbolicLink(&us, &ud) == STATUS_SUCCESS)
                    g_msc[0].sym_created = 1u;
            }
        }
    }

    /* 4. Install IRP dispatch table */
    UCHAR *drv = (UCHAR *)driver_obj;
    *(PVOID *)(drv + 0x34u) = (PVOID)Usb8089Unload;
    *(PVOID *)(drv + 0x38u + IRP_MJ_CREATE * 4u)                  = (PVOID)Usb8089CreateClose;
    *(PVOID *)(drv + 0x38u + IRP_MJ_CLOSE * 4u)                   = (PVOID)Usb8089CreateClose;
    *(PVOID *)(drv + 0x38u + IRP_MJ_READ * 4u)                    = (PVOID)Usb8089Read;
    *(PVOID *)(drv + 0x38u + IRP_MJ_WRITE * 4u)                   = (PVOID)Usb8089Write;
    *(PVOID *)(drv + 0x38u + IRP_MJ_FLUSH_BUFFERS * 4u)           = (PVOID)Usb8089FlushShutdown;
    *(PVOID *)(drv + 0x38u + IRP_MJ_DEVICE_CONTROL * 4u)          = (PVOID)Usb8089DeviceControl;
    *(PVOID *)(drv + 0x38u + IRP_MJ_INTERNAL_DEVICE_CONTROL * 4u) = (PVOID)Usb8089InternalDeviceControl;
    *(PVOID *)(drv + 0x38u + IRP_MJ_SHUTDOWN * 4u)                = (PVOID)Usb8089FlushShutdown;
    *(PVOID *)(drv + 0x38u + IRP_MJ_CLEANUP * 4u)                 = (PVOID)Usb8089CreateClose;
    IoRegisterShutdownNotification(g_usb.ctrl_dev_obj);

    /* 5. Discover & initialize EHCI + OHCI controllers */
    usb_hcd_discover_all();

    /* 6. Start 10 ms (100 Hz) DISPATCH_LEVEL HID/Async periodic reaper */
    {
        LARGE_INTEGER due = { 0xFFFE7960u /* -100,000 */, -1 };
        KeSetTimer(&g_usb.reap_timer, due, &g_usb.reap_dpc);
    }

    /* 7. Spawn background hotplug & hub polling kernel thread (NT4-F02: abort cleanly if unreferenced!) */
    HANDLE th = 0;
    g_usb.poll_thread_obj = 0;
    NTSTATUS th_st = PsCreateSystemThread(&th, 0x001fffffu, 0, 0, 0,
                                          (PVOID)Usb8089PollThread, 0);
    if (th_st != STATUS_SUCCESS || !th) {
        Usb8089Unload(driver_obj);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    NTSTATUS ref_st = ObReferenceObjectByHandle(th, 0x00100000u /* SYNCHRONIZE */, 0, 0,
                                                &g_usb.poll_thread_obj, 0);
#ifdef NT4_TEST_INJECT
    /* Test-only hook: resident 0xa02ff310 == 0xF0200001u forces thread ref failure once */
    if (*(volatile ULONG *)(uintptr_t)0xa02ff310u == 0xF0200001u) {
        *(volatile ULONG *)(uintptr_t)0xa02ff310u = 0u;
        if (ref_st == STATUS_SUCCESS && g_usb.poll_thread_obj) {
            ObfDereferenceObject(g_usb.poll_thread_obj);
            g_usb.poll_thread_obj = 0;
        }
        ref_st = STATUS_INSUFFICIENT_RESOURCES;
    }
#endif
    if (ref_st != STATUS_SUCCESS || !g_usb.poll_thread_obj) {
        g_usb.stop_thread = 1u;
        KeSetEvent(&g_usb.rescan_event, IO_NO_INCREMENT, FALSE);
        (void)ZwWaitForSingleObject(th, FALSE, 0);
        ZwClose(th);
        Usb8089Unload(driver_obj);
        if (USB_M0_DIAG->magic == M0_DIAG_MAGIC_VAL)
            USB_M0_DIAG->usb_last_err = 0xFA110402u;
#ifdef NT4_TEST_INJECT
        *(volatile ULONG *)(uintptr_t)0xa02ff318u = 0xFA110402u;
#endif
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    ZwClose(th);

    return STATUS_SUCCESS;
}

/* USB8089.SYS — M4.2a USB HID Keyboard & Mouse Class Driver
 * Connects alongside built-in PS/2 i8042prt via MOUCLASS/KBDCLASS ConnectMultiplePorts=1.
 *
 * Full support for 2.4GHz Wireless Keyboard+Mouse Composite Receivers:
 *   - Reads up to 512-byte multi-collection HID Report Descriptors (Mouse + Consumer + System + Kbd)
 *   - Application-Collection scoped HID 1.11 parser with Push/Pop stack & per-Report-ID bit cursors
 *   - Explicit SET_PROTOCOL(1) on composite receivers + runtime 3/4-byte Boot-Protocol auto-adapt
 *   - Multiplexed endpoint pump supporting Keyboard + Mouse on separate or shared endpoints
 *   - 3x ScrollLock hotkey to toggle/refresh the resident NT8089B.ELF SM712 diagnostic banner
 */
#ifndef USB8089_HID_H
#define USB8089_HID_H

#include "usb8089_hcd.h"

#define USB_HID_MAX_INSTANCES 12u
#define USB_HID_MAX_PUMPS     8u
#define HID_MAX_KBD_LAYOUTS   2u
#define HID_MAX_KBD_BMP_SEGS  4u

typedef struct {
    ULONG  in_use;
    ULONG  dev_idx;
    UCHAR  ifc_num;
    UCHAR  ep_in;
    UCHAR  is_mouse;         /* 0 = Keyboard, 1 = Mouse */
    UCHAR  report_id;        /* 0 if none */
    UCHAR  boot_fallback;    /* 1 if runtime auto-detected Boot fallback without Report ID */
    UCHAR  saw_report_proto; /* 1 once a valid Report-Protocol packet is received */
    /* Mouse bit-field layout */
    UCHAR  btn_bit_off;
    UCHAR  btn_bit_cnt;
    USHORT x_bit_off;
    UCHAR  x_bit_sz;
    USHORT y_bit_off;
    UCHAR  y_bit_sz;
    USHORT wheel_bit_off;
    UCHAR  wheel_bit_sz;
    /* Keyboard bit-field layout (supports both 8-bit 6KRO Array AND 1-bit NKRO Bitmap!) */
    UCHAR  kbd_has_mod;
    USHORT kbd_mod_off;
    UCHAR  kbd_mod_cnt;
    UCHAR  kbd_has_arr;
    USHORT kbd_arr_off;
    UCHAR  kbd_arr_sz;
    UCHAR  kbd_arr_cnt;
    UCHAR  kbd_num_bmp;
    USHORT kbd_bmp_off[HID_MAX_KBD_BMP_SEGS];
    USHORT kbd_bmp_cnt[HID_MAX_KBD_BMP_SEGS];
    UCHAR  kbd_bmp_umin[HID_MAX_KBD_BMP_SEGS];
    USHORT min_rep_bytes;    /* Expected minimum bytes in Report Protocol (including Report ID) */
    USHORT rdesc_len;
    UCHAR  prev_btns;
    UCHAR  prev_mods;
    UCHAR  prev_down[16];    /* 128-bit held-key state for HID Usages 0x00..0x7F */
    ULONG  pkt_count;
    ULONG  last_len;
    UCHAR  last_pkt[8];
} USB_HID_INST;

typedef struct {
    ULONG  in_use;
    ULONG  dev_idx;
    UCHAR  ifc_num;
    UCHAR  ep_in;
    UCHAR  rx_buf[64];
} USB_HID_EP_PUMP;

static USB_HID_INST    g_hid[USB_HID_MAX_INSTANCES];
static USB_HID_EP_PUMP g_hid_pumps[USB_HID_MAX_PUMPS];
static ULONG           g_scrlk_tap_cnt;
static ULONG           g_scrlk_banner_on;

/* USB HID Keyboard Usage ID (0x04..0x65) -> XT Set 1 MakeCode (bit 7 = needs KEY_E0) */
static const UCHAR g_hid_usage_to_xt[104] = {
    0x00, 0x00, 0x00, 0x00, /* 0x00..0x03 */
    0x1E, 0x30, 0x2E, 0x20, /* 0x04..0x07: a b c d */
    0x12, 0x21, 0x22, 0x23, /* 0x08..0x0B: e f g h */
    0x17, 0x24, 0x25, 0x26, /* 0x0C..0x0F: i j k l */
    0x32, 0x31, 0x18, 0x19, /* 0x10..0x13: m n o p */
    0x10, 0x13, 0x1F, 0x14, /* 0x14..0x17: q r s t */
    0x16, 0x2F, 0x11, 0x2D, /* 0x18..0x1B: u v w x */
    0x15, 0x2C, 0x02, 0x03, /* 0x1C..0x1F: y z 1 2 */
    0x04, 0x05, 0x06, 0x07, /* 0x20..0x23: 3 4 5 6 */
    0x08, 0x09, 0x0A, 0x0B, /* 0x24..0x27: 7 8 9 0 */
    0x1C, 0x01, 0x0E, 0x0F, /* 0x28..0x2B: Enter Esc Backspace Tab */
    0x39, 0x0C, 0x0D, 0x1A, /* 0x2C..0x2F: Space - = [ */
    0x1B, 0x2B, 0x2B, 0x27, /* 0x30..0x33: ] \ # ; */
    0x28, 0x29, 0x33, 0x34, /* 0x34..0x37: ' ` , . */
    0x35, 0x3A, 0x3B, 0x3C, /* 0x38..0x3B: / Caps F1 F2 */
    0x3D, 0x3E, 0x3F, 0x40, /* 0x3C..0x3F: F3 F4 F5 F6 */
    0x41, 0x42, 0x43, 0x44, /* 0x40..0x43: F7 F8 F9 F10 */
    0x57, 0x58, 0xB7, 0x46, /* 0x44..0x47: F11 F12 PrtSc(E0 37) ScrollLock */
    0x00, 0xD2, 0xC7, 0xC9, /* 0x48..0x4B: Pause Ins(E0 52) Home(E0 47) PgUp(E0 49) */
    0xD3, 0xCF, 0xD1, 0xCD, /* 0x4C..0x4F: Del(E0 53) End(E0 4F) PgDn(E0 51) Right(E0 4D) */
    0xCB, 0xD0, 0xC8, 0x45, /* 0x50..0x53: Left(E0 4B) Down(E0 50) Up(E0 48) NumLock */
    0xB5, 0x37, 0x4A, 0x4E, /* 0x54..0x57: KP/(E0 35) KP* KP- KP+ */
    0x9C, 0x4F, 0x50, 0x51, /* 0x58..0x5B: KPEnter(E0 1C) KP1 KP2 KP3 */
    0x4B, 0x4C, 0x4D, 0x47, /* 0x5C..0x5F: KP4 KP5 KP6 KP7 */
    0x48, 0x49, 0x52, 0x53, /* 0x60..0x63: KP8 KP9 KP0 KP. */
    0x56, 0xDD, 0x00, 0x00  /* 0x64..0x67: Intl\ Menu(E0 5D) */
};

/* Modifier bits 0..7 (0xE0..0xE7): LCtrl, LShift, LAlt, LGUI, RCtrl, RShift, RAlt, RGUI */
static const UCHAR g_hid_mod_to_xt[8] = {
    0x1Du, 0x2Au, 0x38u, 0xDBu, 0x9Du, 0x36u, 0xB8u, 0xDCu
};

static void usb_hid_emit_key(UCHAR code_e0, USHORT is_break)
{
    /* 3x ScrollLock MakeCode (0x46) toggles live resident ELF diagnostic overlay */
    if (!is_break && code_e0 == 0x46u) {
        g_scrlk_tap_cnt++;
        if (g_scrlk_tap_cnt >= 3u) {
            g_scrlk_tap_cnt = 0u;
            g_scrlk_banner_on ^= 1u;
            if (USB_M0_DIAG->magic == M0_DIAG_MAGIC_VAL)
                USB_M0_DIAG->manual_trigger = g_scrlk_banner_on ? 1u : 2u;
        }
    } else if (!is_break) {
        g_scrlk_tap_cnt = 0u;
    }

    if (!code_e0 || !g_usb.kbd_class_cb || !g_usb.kbd_class_dev)
        return;
    KEYBOARD_INPUT_DATA kd;
    usb_mem_zero(&kd, sizeof(kd));
    kd.UnitId   = 0u;
    kd.MakeCode = (USHORT)(code_e0 & 0x7fu);
    kd.Flags    = (is_break ? KEY_BREAK : KEY_MAKE) | ((code_e0 & 0x80u) ? KEY_E0 : 0u);
    ULONG consumed = 0u;
    g_usb.kbd_class_cb(g_usb.kbd_class_dev, &kd, &kd + 1, &consumed);
    g_usb.hid_kbd_events++;
}

static ULONG usb_hid_extract_unsigned(const UCHAR *buf, ULONG buf_bytes, USHORT bit_off, UCHAR bit_sz)
{
    if (!bit_sz || bit_sz > 16u || ((ULONG)bit_off + bit_sz) > buf_bytes * 8u)
        return 0u;
    ULONG raw = 0u;
    for (UCHAR b = 0u; b < bit_sz; ++b) {
        ULONG pos = (ULONG)bit_off + b;
        if (buf[pos >> 3] & (1u << (pos & 7u)))
            raw |= (1u << b);
    }
    return raw;
}

static LONG usb_hid_extract_signed(const UCHAR *buf, ULONG buf_bytes, USHORT bit_off, UCHAR bit_sz)
{
    if (!bit_sz || bit_sz > 16u || ((ULONG)bit_off + bit_sz) > buf_bytes * 8u)
        return 0;
    ULONG raw = usb_hid_extract_unsigned(buf, buf_bytes, bit_off, bit_sz);
    if (raw & (1u << (bit_sz - 1u)))
        raw |= (~0u << bit_sz);
    return (LONG)raw;
}

/* Spec-complete HID 1.11 Report Descriptor Parser for Composite 2.4GHz Receivers */
typedef struct {
    ULONG usage_page;
    ULONG rep_size;
    ULONG rep_count;
} HID_GLOBAL_STATE;

typedef struct {
    BOOLEAN in_use;
    UCHAR   rep_id;
    BOOLEAN has_mod;
    USHORT  mod_bit_off;
    UCHAR   mod_bit_cnt;
    BOOLEAN has_arr;
    USHORT  arr_bit_off;
    UCHAR   arr_item_sz;
    UCHAR   arr_cnt;
    UCHAR   num_bmp;
    USHORT  bmp_bit_off[HID_MAX_KBD_BMP_SEGS];
    USHORT  bmp_bit_cnt[HID_MAX_KBD_BMP_SEGS];
    UCHAR   bmp_umin[HID_MAX_KBD_BMP_SEGS];
    USHORT  total_bits;
} HID_KBD_LAYOUT;

typedef struct {
    BOOLEAN        has_kbd;
    ULONG          num_kbd;
    HID_KBD_LAYOUT kbd[HID_MAX_KBD_LAYOUTS];
    BOOLEAN        has_mouse;
    UCHAR          mou_rep_id;
    UCHAR          btn_bit_off;
    UCHAR          btn_bit_cnt;
    USHORT         x_bit_off;
    UCHAR          x_bit_sz;
    USHORT         y_bit_off;
    UCHAR          y_bit_sz;
    USHORT         wheel_bit_off;
    UCHAR          wheel_bit_sz;
    USHORT         mou_total_bits;
} HID_PARSED_LAYOUT;

static HID_KBD_LAYOUT *usb_hid_get_kbd_layout(HID_PARSED_LAYOUT *out, UCHAR rep_id)
{
    for (ULONG i = 0u; i < out->num_kbd; ++i) {
        if (out->kbd[i].in_use && out->kbd[i].rep_id == rep_id)
            return &out->kbd[i];
    }
    if (out->num_kbd < HID_MAX_KBD_LAYOUTS) {
        HID_KBD_LAYOUT *kl = &out->kbd[out->num_kbd++];
        usb_mem_zero(kl, sizeof(*kl));
        kl->in_use = TRUE;
        kl->rep_id = rep_id;
        return kl;
    }
    return 0;
}

static void usb_hid_parse_descriptor(const UCHAR *rd, ULONG rd_len, HID_PARSED_LAYOUT *out)
{
    usb_mem_zero(out, sizeof(*out));

    HID_GLOBAL_STATE g = { 0u, 0u, 0u };
    HID_GLOBAL_STATE g_stack[4];
    ULONG g_sp = 0u;

    UCHAR  cur_rep_id = 0u;
    USHORT rep_bits[16]; /* Per-Report-ID bit cursor (IDs 0..15) */
    usb_mem_zero(rep_bits, sizeof(rep_bits));

    ULONG  usages[32];
    ULONG  n_usages = 0u;
    BOOLEAN have_umin = FALSE, have_umax = FALSE;
    ULONG  umin = 0u, umax = 0u;

    ULONG  col_depth = 0u;
    UCHAR  app_kind  = 0u; /* 1 = Mouse/Pointer, 2 = Keyboard/Keypad, 0 = Other */
    BOOLEAN found_xy = FALSE;

    ULONG i = 0u;
    while (i < rd_len) {
        UCHAR b = rd[i++];
        if (b == 0xfeu) { /* Long item */
            if (i + 2u > rd_len) break;
            i += 2u + rd[i];
            continue;
        }
        UCHAR sz = b & 3u;
        if (sz == 3u) sz = 4u;
        if (i + sz > rd_len) break;

        ULONG val = 0u;
        for (UCHAR k = 0u; k < sz; ++k)
            val |= ((ULONG)rd[i + k]) << (k * 8u);
        i += sz;

        UCHAR tag_type = b & 0xfcu;
        switch (tag_type) {
        /* Global items */
        case 0x04u: g.usage_page = val; break;
        case 0x74u: g.rep_size   = val; break;
        case 0x94u: g.rep_count  = val; break;
        case 0x84u: cur_rep_id   = (UCHAR)val; break;
        case 0xa4u: /* Push */
            if (g_sp < 4u) usb_mem_copy(&g_stack[g_sp++], &g, sizeof(g));
            break;
        case 0xb4u: /* Pop */
            if (g_sp > 0u) usb_mem_copy(&g, &g_stack[--g_sp], sizeof(g));
            break;

        /* Local items */
        case 0x08u: /* Usage */
            if (n_usages < 32u)
                usages[n_usages++] = (sz == 4u) ? (val & 0xffffu) : val;
            break;
        case 0x18u: /* Usage Minimum */
            umin = (sz == 4u) ? (val & 0xffffu) : val;
            have_umin = TRUE;
            break;
        case 0x28u: /* Usage Maximum */
            umax = (sz == 4u) ? (val & 0xffffu) : val;
            have_umax = TRUE;
            break;

        /* Main items */
        case 0xa0u: { /* Collection */
            ULONG top_u = n_usages ? usages[0] : (have_umin ? umin : 0u);
            if (col_depth == 0u) {
                if (g.usage_page == 0x01u && (top_u == 0x02u || top_u == 0x01u))
                    app_kind = 1u; /* Mouse / Pointer Application */
                else if (g.usage_page == 0x01u && (top_u == 0x06u || top_u == 0x07u))
                    app_kind = 2u; /* Keyboard / Keypad Application */
                else
                    app_kind = 0u; /* Consumer / System / Vendor */
            }
            col_depth++;
            n_usages = 0u; have_umin = have_umax = FALSE;
            break;
        }
        case 0xc0u: /* End Collection */
            if (col_depth > 0u) col_depth--;
            if (col_depth == 0u) app_kind = 0u;
            n_usages = 0u; have_umin = have_umax = FALSE;
            break;

        case 0x80u: { /* Input */
            ULONG first_u = have_umin ? umin : (n_usages ? usages[0] : 0u);
            if (have_umin && have_umax && umax >= umin) {
                for (ULONG u = umin; u <= umax && n_usages < 32u; ++u)
                    usages[n_usages++] = u;
            }
            UCHAR rid_slot = (cur_rep_id < 16u) ? cur_rep_id : 15u;
            USHORT bit_pos = rep_bits[rid_slot];
            ULONG is_const = (val & 0x01u) ? 1u : 0u;
            ULONG is_var   = (val & 0x02u) ? 1u : 0u;
            ULONG is_rel   = (val & 0x04u) ? 1u : 0u;

            if (app_kind == 2u && !is_const && g.usage_page == 0x07u && g.rep_count > 0u) {
                HID_KBD_LAYOUT *kl = usb_hid_get_kbd_layout(out, cur_rep_id);
                if (kl) {
                    if (is_var && g.rep_size == 1u) {
                        if (first_u >= 0xE0u && first_u <= 0xE7u && !kl->has_mod) {
                            kl->has_mod     = TRUE;
                            kl->mod_bit_off = bit_pos;
                            kl->mod_bit_cnt = (UCHAR)((g.rep_count > 8u) ? 8u : g.rep_count);
                        } else if (g.rep_count >= 4u && kl->num_bmp < HID_MAX_KBD_BMP_SEGS) {
                            UCHAR sidx = kl->num_bmp++;
                            kl->bmp_bit_off[sidx] = bit_pos;
                            kl->bmp_bit_cnt[sidx] = (USHORT)((g.rep_count > 240u) ? 240u : g.rep_count);
                            kl->bmp_umin[sidx]    = (UCHAR)(first_u & 0xffu);
                            out->has_kbd          = TRUE;
                        }
                    } else if (!is_var && (g.rep_size == 8u || g.rep_size == 16u)) {
                        if (!kl->has_arr) {
                            kl->has_arr     = TRUE;
                            kl->arr_bit_off = bit_pos;
                            kl->arr_item_sz = (UCHAR)g.rep_size;
                            kl->arr_cnt     = (UCHAR)((g.rep_count > 10u) ? 10u : g.rep_count);
                            out->has_kbd    = TRUE;
                        }
                    }
                }
            } else if (app_kind == 1u && !is_const) {
                if (!found_xy || cur_rep_id == out->mou_rep_id) {
                    if (g.usage_page == 0x09u && out->btn_bit_cnt == 0u && g.rep_size == 1u) {
                        out->btn_bit_off = (UCHAR)bit_pos;
                        out->btn_bit_cnt = (UCHAR)((g.rep_count > 8u) ? 8u : g.rep_count);
                        out->mou_rep_id  = cur_rep_id;
                    } else if (g.usage_page == 0x01u && is_rel && g.rep_size >= 8u && g.rep_size <= 16u) {
                        for (ULONG idx = 0u; idx < g.rep_count; ++idx) {
                            ULONG u = (idx < n_usages) ? usages[idx] : (n_usages ? usages[n_usages - 1u] : 0u);
                            USHORT boff = (USHORT)(bit_pos + idx * g.rep_size);
                            if (u == 0x30u) {
                                out->x_bit_off  = boff;
                                out->x_bit_sz   = (UCHAR)g.rep_size;
                                out->mou_rep_id = cur_rep_id;
                                found_xy        = TRUE;
                            } else if (u == 0x31u) {
                                out->y_bit_off  = boff;
                                out->y_bit_sz   = (UCHAR)g.rep_size;
                                out->mou_rep_id = cur_rep_id;
                                found_xy        = TRUE;
                            } else if (u == 0x38u) {
                                out->wheel_bit_off = boff;
                                out->wheel_bit_sz  = (UCHAR)g.rep_size;
                            }
                        }
                    }
                }
            }

            rep_bits[rid_slot] = (USHORT)(bit_pos + g.rep_size * g.rep_count);
            if (app_kind == 2u) {
                for (ULONG k = 0u; k < out->num_kbd; ++k) {
                    if (out->kbd[k].in_use && out->kbd[k].rep_id == cur_rep_id)
                        out->kbd[k].total_bits = rep_bits[rid_slot];
                }
            } else if (app_kind == 1u && (!found_xy || cur_rep_id == out->mou_rep_id)) {
                out->mou_total_bits = rep_bits[rid_slot];
            }

            n_usages = 0u; have_umin = have_umax = FALSE;
            break;
        }
        case 0x90u: /* Output */
        case 0xb0u: /* Feature */
            n_usages = 0u; have_umin = have_umax = FALSE;
            break;
        default:
            break;
        }
    }

    if (found_xy && out->x_bit_sz >= 8u && out->y_bit_sz >= 8u)
        out->has_mouse = TRUE;
}

static void usb_hid_handle_instance(USB_HID_INST *inst, const UCHAR *raw_pkt, ULONG actual_len)
{
    if (actual_len == 0u)
        return;

    const UCHAR *pkt = raw_pkt;
    ULONG plen = actual_len;

    if (inst->is_mouse) {
        if (!g_usb.mou_class_cb || !g_usb.mou_class_dev)
            return;

        UCHAR btns = 0u;
        LONG  dx = 0, dy = 0, wheel = 0;

        /* Dual-Protocol Auto-Adapt:
         * Some 2.4GHz composite dongles advertise Report IDs in their descriptor (min_rep_bytes >= 5)
         * yet transmit 3-byte or 4-byte Boot Protocol [btns, int8 dx, int8 dy, (int8 wheel)] if
         * PMON or another interface switched the chip into Boot Protocol. */
        BOOLEAN use_boot_decode = FALSE;
        if (inst->report_id != 0u) {
            if (pkt[0] == inst->report_id && plen >= inst->min_rep_bytes) {
                inst->saw_report_proto = 1u;
                inst->boot_fallback    = 0u;
                pkt++;
                plen--;
            } else if (!inst->saw_report_proto &&
                       (actual_len == 3u || actual_len == 4u) &&
                       inst->min_rep_bytes > actual_len &&
                       (pkt[0] & 0xf8u) == 0u &&
                       (inst->boot_fallback || pkt[0] == 0u)) {
                /* Report ID 0 is forbidden in USB HID: pkt[0]==0 on a 3/4-byte packet
                 * unambiguously proves the receiver is transmitting Boot Mouse packets
                 * without Report IDs (never confuses Consumer/System Report IDs >= 1). */
                use_boot_decode = TRUE;
                inst->boot_fallback = 1u;
            } else {
                return; /* Non-mouse Report ID (e.g. Consumer/System media key on same endpoint) */
            }
        }

        inst->pkt_count++;
        inst->last_len = actual_len;
        usb_mem_zero(inst->last_pkt, sizeof(inst->last_pkt));
        usb_mem_copy(inst->last_pkt, raw_pkt, (actual_len > 8u) ? 8u : actual_len);

        if (use_boot_decode) {
            btns  = pkt[0] & 0x07u;
            dx    = (LONG)(CHAR)pkt[1];
            dy    = (LONG)(CHAR)pkt[2];
            wheel = (actual_len >= 4u) ? (LONG)(CHAR)pkt[3] : 0;
        } else {
            if (plen < 3u)
                return;
            btns  = (UCHAR)(usb_hid_extract_unsigned(pkt, plen, inst->btn_bit_off,
                                                     inst->btn_bit_cnt ? inst->btn_bit_cnt : 3u) & 0x07u);
            dx    = usb_hid_extract_signed(pkt, plen, inst->x_bit_off, inst->x_bit_sz);
            dy    = usb_hid_extract_signed(pkt, plen, inst->y_bit_off, inst->y_bit_sz);
            wheel = inst->wheel_bit_sz ? usb_hid_extract_signed(pkt, plen, inst->wheel_bit_off, inst->wheel_bit_sz) : 0;
        }

        USHORT bflags = 0u;
        UCHAR diff = btns ^ inst->prev_btns;
        if (diff & 0x01u) bflags |= (btns & 0x01u) ? MOUSE_LEFT_BUTTON_DOWN   : MOUSE_LEFT_BUTTON_UP;
        if (diff & 0x02u) bflags |= (btns & 0x02u) ? MOUSE_RIGHT_BUTTON_DOWN  : MOUSE_RIGHT_BUTTON_UP;
        if (diff & 0x04u) bflags |= (btns & 0x04u) ? MOUSE_MIDDLE_BUTTON_DOWN : MOUSE_MIDDLE_BUTTON_UP;
        inst->prev_btns = btns;

        if (bflags == 0u && dx == 0 && dy == 0 && wheel == 0)
            return;

        MOUSE_INPUT_DATA md;
        usb_mem_zero(&md, sizeof(md));
        md.UnitId      = 0u;
        md.Flags       = 0u; /* MOUSE_MOVE_RELATIVE */
        md.ButtonFlags = bflags | ((wheel != 0) ? MOUSE_WHEEL : 0u);
        md.ButtonData  = (USHORT)(SHORT)(wheel * 120);
        md.LastX       = dx;
        md.LastY       = dy;

        ULONG consumed = 0u;
        g_usb.mou_class_cb(g_usb.mou_class_dev, &md, &md + 1, &consumed);
        g_usb.hid_mou_events++;
    } else {
        if (inst->report_id != 0u) {
            if (pkt[0] != inst->report_id || plen < 3u)
                return;
            inst->saw_report_proto = 1u;
            pkt++;
            plen--;
        } else if (plen < 3u) {
            return;
        }

        inst->pkt_count++;
        inst->last_len = actual_len;
        usb_mem_zero(inst->last_pkt, sizeof(inst->last_pkt));
        usb_mem_copy(inst->last_pkt, raw_pkt, (actual_len > 8u) ? 8u : actual_len);

        UCHAR mods = 0u;
        if (inst->kbd_has_mod) {
            mods = (UCHAR)(usb_hid_extract_unsigned(pkt, plen, inst->kbd_mod_off, inst->kbd_mod_cnt) & 0xffu);
        }

        UCHAR now_down[16];
        usb_mem_zero(now_down, sizeof(now_down));

        /* 1. Extract NKRO 1-bit-per-key Variable Bitmap segments (e.g. 2.4GHz Report Protocol) */
        for (UCHAR s = 0u; s < inst->kbd_num_bmp; ++s) {
            USHORT boff = inst->kbd_bmp_off[s];
            USHORT bcnt = inst->kbd_bmp_cnt[s];
            UCHAR  bmin = inst->kbd_bmp_umin[s];
            for (USHORT k = 0u; k < bcnt; ++k) {
                ULONG pos = (ULONG)boff + k;
                if ((pos >> 3) >= plen)
                    break;
                if (pkt[pos >> 3] & (1u << (pos & 7u))) {
                    ULONG u = (ULONG)bmin + k;
                    if (u >= 0xE0u && u <= 0xE7u)
                        mods |= (UCHAR)(1u << (u - 0xE0u));
                    else if (u >= 0x04u && u < 104u)
                        now_down[u >> 3] |= (UCHAR)(1u << (u & 7u));
                }
            }
        }

        /* 2. Extract 8-bit/16-bit Keycode Array (standard 6KRO Boot/Report Protocol) */
        if (inst->kbd_has_arr && inst->kbd_arr_sz >= 8u) {
            /* Ignore ErrorRollOver phantom report (first 3 array slots == 0x01) */
            if (inst->kbd_arr_cnt >= 3u) {
                ULONG k0 = usb_hid_extract_unsigned(pkt, plen, inst->kbd_arr_off, inst->kbd_arr_sz);
                ULONG k1 = usb_hid_extract_unsigned(pkt, plen, (USHORT)(inst->kbd_arr_off + inst->kbd_arr_sz), inst->kbd_arr_sz);
                ULONG k2 = usb_hid_extract_unsigned(pkt, plen, (USHORT)(inst->kbd_arr_off + 2u * inst->kbd_arr_sz), inst->kbd_arr_sz);
                if (k0 == 1u && k1 == 1u && k2 == 1u)
                    return;
            }
            for (UCHAR j = 0u; j < inst->kbd_arr_cnt; ++j) {
                USHORT aoff = (USHORT)(inst->kbd_arr_off + (USHORT)j * inst->kbd_arr_sz);
                if (((ULONG)aoff + inst->kbd_arr_sz) > plen * 8u)
                    break;
                ULONG u = usb_hid_extract_unsigned(pkt, plen, aoff, inst->kbd_arr_sz);
                if (u >= 0x04u && u < 104u)
                    now_down[u >> 3] |= (UCHAR)(1u << (u & 7u));
            }
        }

        /* 3. Emit modifier transitions */
        UCHAR mdiff = mods ^ inst->prev_mods;
        for (ULONG b = 0u; b < 8u; ++b) {
            if (mdiff & (1u << b))
                usb_hid_emit_key(g_hid_mod_to_xt[b], (mods & (1u << b)) ? 0u : 1u);
        }
        inst->prev_mods = mods;

        /* 4. Emit key releases first, then key presses */
        for (ULONG u = 4u; u < 104u; ++u) {
            UCHAR mask = (UCHAR)(1u << (u & 7u));
            if ((inst->prev_down[u >> 3] & mask) && !(now_down[u >> 3] & mask))
                usb_hid_emit_key(g_hid_usage_to_xt[u], 1u);
        }
        for (ULONG u = 4u; u < 104u; ++u) {
            UCHAR mask = (UCHAR)(1u << (u & 7u));
            if (!(inst->prev_down[u >> 3] & mask) && (now_down[u >> 3] & mask))
                usb_hid_emit_key(g_hid_usage_to_xt[u], 0u);
        }
        usb_mem_copy(inst->prev_down, now_down, sizeof(now_down));
    }
}

static void usb_hid_pump_cb(PVOID ctx, NTSTATUS status, ULONG actual_len)
{
    USB_HID_EP_PUMP *pump = (USB_HID_EP_PUMP *)ctx;
    if (status != STATUS_SUCCESS || !pump || !pump->in_use || actual_len == 0u)
        return;

    for (ULONG s = 0u; s < USB_HID_MAX_INSTANCES; ++s) {
        USB_HID_INST *inst = &g_hid[s];
        if (inst->in_use && inst->dev_idx == pump->dev_idx && inst->ep_in == pump->ep_in)
            usb_hid_handle_instance(inst, pump->rx_buf, actual_len);
    }
}

static USB_HID_INST *usb_hid_alloc_inst(ULONG dev_idx, UCHAR ifc_num, UCHAR ep_in, UCHAR is_mouse)
{
    for (ULONG s = 0u; s < USB_HID_MAX_INSTANCES; ++s) {
        if (!g_hid[s].in_use) {
            USB_HID_INST *inst = &g_hid[s];
            usb_mem_zero(inst, sizeof(*inst));
            inst->in_use   = 1u;
            inst->dev_idx  = dev_idx;
            inst->ifc_num  = ifc_num;
            inst->ep_in    = ep_in;
            inst->is_mouse = is_mouse;
            return inst;
        }
    }
    return 0;
}

static void usb_hid_on_device_attach(ULONG dev_idx)
{
    USB_DEV *dev = &g_usb.devs[dev_idx];

    for (ULONG i = 0u; i < dev->num_ifcs; ++i) {
        USB_IFC_DESC_PARSED *ifc = &dev->ifcs[i];
        if (ifc->ifc_class != 0x03u || !ifc->ep_in)
            continue;

        UCHAR boot_kbd = (ifc->ifc_subclass == 1u && ifc->ifc_proto == 1u) ? 1u : 0u;
        UCHAR boot_mou = (ifc->ifc_proto == 2u) ? 1u : 0u;

        /* Read full HID Report Descriptor (up to 512 bytes) */
        UCHAR rdesc[512];
        ULONG ract = 0u;
        ULONG ask_len = (ifc->hid_desc_len >= 16u && ifc->hid_desc_len <= sizeof(rdesc))
                        ? ifc->hid_desc_len : sizeof(rdesc);
        usb_mem_zero(rdesc, sizeof(rdesc));

        HID_PARSED_LAYOUT lay;
        usb_mem_zero(&lay, sizeof(lay));
        if (usb_hc_control_msg(dev, 0x81u, USB_REQ_GET_DESCRIPTOR,
                               (USHORT)(USB_DT_HID_REPORT << 8), ifc->ifc_num,
                               rdesc, ask_len, &ract) == STATUS_SUCCESS && ract >= 16u) {
            usb_hid_parse_descriptor(rdesc, ract, &lay);
        }

        UCHAR want_kbd = (boot_kbd || lay.has_kbd) ? 1u : 0u;
        UCHAR want_mou = (boot_mou || lay.has_mouse) ? 1u : 0u;
        if (!want_kbd && !want_mou)
            continue;

        /* Protocol selection:
         * Use Report Protocol (1) whenever Report Descriptor parsing succeeded (both Keyboard
         * and Mouse layouts are now parsed down to exact Array & NKRO Bitmap bit offsets!),
         * and fall back to Boot Protocol (0) only if Report Descriptor reading failed. */
        usb_hc_control_msg(dev, 0x21u, 0x0Au /* SET_IDLE */, 0u, ifc->ifc_num, 0, 0u, 0);
        if (lay.has_mouse || lay.has_kbd) {
            usb_hc_control_msg(dev, 0x21u, 0x0Bu /* SET_PROTOCOL */, 1u /* Report */, ifc->ifc_num, 0, 0u, 0);
        } else {
            usb_hc_control_msg(dev, 0x21u, 0x0Bu /* SET_PROTOCOL */, 0u /* Boot */, ifc->ifc_num, 0, 0u, 0);
        }

        ULONG bound_any = 0u;
        ULONG max_rep_bytes = 8u;
        if (want_kbd) {
            if (lay.has_kbd && lay.num_kbd > 0u) {
                for (ULONG k = 0u; k < lay.num_kbd; ++k) {
                    HID_KBD_LAYOUT *kl = &lay.kbd[k];
                    if (!kl->in_use || (!kl->has_arr && !kl->num_bmp))
                        continue;
                    USB_HID_INST *ki = usb_hid_alloc_inst(dev_idx, ifc->ifc_num, ifc->ep_in, 0u);
                    if (!ki) break;
                    ki->report_id   = kl->rep_id;
                    ki->rdesc_len   = (USHORT)ract;
                    ki->kbd_has_mod = kl->has_mod;
                    ki->kbd_mod_off = kl->mod_bit_off;
                    ki->kbd_mod_cnt = kl->mod_bit_cnt;
                    ki->kbd_has_arr = kl->has_arr;
                    ki->kbd_arr_off = kl->arr_bit_off;
                    ki->kbd_arr_sz  = kl->arr_item_sz;
                    ki->kbd_arr_cnt = kl->arr_cnt;
                    ki->kbd_num_bmp = kl->num_bmp;
                    for (UCHAR s = 0u; s < kl->num_bmp; ++s) {
                        ki->kbd_bmp_off[s]  = kl->bmp_bit_off[s];
                        ki->kbd_bmp_cnt[s]  = kl->bmp_bit_cnt[s];
                        ki->kbd_bmp_umin[s] = kl->bmp_umin[s];
                    }
                    ULONG rbytes = (kl->rep_id ? 1u : 0u) + ((kl->total_bits + 7u) >> 3);
                    ki->min_rep_bytes = (USHORT)rbytes;
                    if (rbytes > max_rep_bytes) max_rep_bytes = rbytes;
                    bound_any = 1u;
                }
            } else {
                /* Pure Boot Keyboard 8-byte fallback: [mods@0:8, rsvd@8:8, 6x8b array@16] */
                USB_HID_INST *ki = usb_hid_alloc_inst(dev_idx, ifc->ifc_num, ifc->ep_in, 0u);
                if (ki) {
                    ki->report_id     = 0u;
                    ki->rdesc_len     = (USHORT)ract;
                    ki->kbd_has_mod   = 1u;
                    ki->kbd_mod_off   = 0u;
                    ki->kbd_mod_cnt   = 8u;
                    ki->kbd_has_arr   = 1u;
                    ki->kbd_arr_off   = 16u;
                    ki->kbd_arr_sz    = 8u;
                    ki->kbd_arr_cnt   = 6u;
                    ki->min_rep_bytes = 8u;
                    bound_any         = 1u;
                }
            }
            if (bound_any) {
                if (!dev->driver_role) dev->driver_role = 2u;
                if (!dev->product[0]) usb_mem_copy(dev->product, "USB HID Keyboard", 17u);
            }
        }

        if (want_mou) {
            USB_HID_INST *mi = usb_hid_alloc_inst(dev_idx, ifc->ifc_num, ifc->ep_in, 1u);
            if (mi) {
                mi->rdesc_len = (USHORT)ract;
                if (lay.has_mouse) {
                    mi->report_id     = lay.mou_rep_id;
                    mi->btn_bit_off   = lay.btn_bit_off;
                    mi->btn_bit_cnt   = lay.btn_bit_cnt ? lay.btn_bit_cnt : 3u;
                    mi->x_bit_off     = lay.x_bit_off;
                    mi->x_bit_sz      = lay.x_bit_sz;
                    mi->y_bit_off     = lay.y_bit_off;
                    mi->y_bit_sz      = lay.y_bit_sz;
                    mi->wheel_bit_off = lay.wheel_bit_off;
                    mi->wheel_bit_sz  = lay.wheel_bit_sz;
                    USHORT end_xy = (mi->x_bit_off + mi->x_bit_sz > mi->y_bit_off + mi->y_bit_sz)
                                    ? (mi->x_bit_off + mi->x_bit_sz)
                                    : (mi->y_bit_off + mi->y_bit_sz);
                    mi->min_rep_bytes = (USHORT)((mi->report_id ? 1u : 0u) + ((end_xy + 7u) >> 3));
                    ULONG mtotal = (mi->report_id ? 1u : 0u) + ((lay.mou_total_bits + 7u) >> 3);
                    if (mtotal > max_rep_bytes) max_rep_bytes = mtotal;
                } else {
                    /* Pure Boot Protocol fallback (never partially mutated) */
                    mi->report_id     = 0u;
                    mi->btn_bit_off   = 0u;
                    mi->btn_bit_cnt   = 3u;
                    mi->x_bit_off     = 8u;
                    mi->x_bit_sz      = 8u;
                    mi->y_bit_off     = 16u;
                    mi->y_bit_sz      = 8u;
                    mi->wheel_bit_off = 24u;
                    mi->wheel_bit_sz  = 8u;
                    mi->min_rep_bytes = 3u;
                }
                if (!dev->driver_role || dev->driver_role == 2u)
                    dev->driver_role = (dev->driver_role == 2u) ? 2u : 3u;
                if (!dev->product[0]) usb_mem_copy(dev->product, "USB HID Mouse", 14u);
                bound_any = 1u;
            }
        }

        if (!bound_any)
            continue;

        /* Start one periodic Interrupt IN pump per unique (dev_idx, ep_in), up to 64B */
        ULONG already_pumped = 0u;
        for (ULONG p = 0u; p < USB_HID_MAX_PUMPS; ++p) {
            if (g_hid_pumps[p].in_use && g_hid_pumps[p].dev_idx == dev_idx &&
                g_hid_pumps[p].ep_in == ifc->ep_in) {
                already_pumped = 1u;
                break;
            }
        }
        if (!already_pumped) {
            for (ULONG p = 0u; p < USB_HID_MAX_PUMPS; ++p) {
                if (!g_hid_pumps[p].in_use) {
                    USB_HID_EP_PUMP *pump = &g_hid_pumps[p];
                    usb_mem_zero(pump, sizeof(*pump));
                    pump->in_use  = 1u;
                    pump->dev_idx = dev_idx;
                    pump->ifc_num = ifc->ifc_num;
                    pump->ep_in   = ifc->ep_in;
                    ULONG req_len = ifc->ep_in_mps ? ifc->ep_in_mps : 8u;
                    if (max_rep_bytes > req_len) req_len = max_rep_bytes;
                    if (req_len > 64u) req_len = 64u;
                    if (usb_async_pipe_start(dev, ifc->ep_in, ifc->ep_in_mps, 1u,
                                             pump->rx_buf, req_len, usb_hid_pump_cb, pump) != STATUS_SUCCESS) {
                        pump->in_use = 0u;
                    }
                    break;
                }
            }
        }
    }
}

static void usb_hid_on_device_detach(ULONG dev_idx)
{
    for (ULONG p = 0u; p < USB_HID_MAX_PUMPS; ++p) {
        if (g_hid_pumps[p].in_use && g_hid_pumps[p].dev_idx == dev_idx)
            g_hid_pumps[p].in_use = 0u;
    }
    for (ULONG s = 0u; s < USB_HID_MAX_INSTANCES; ++s) {
        USB_HID_INST *inst = &g_hid[s];
        if (!inst->in_use || inst->dev_idx != dev_idx)
            continue;
        if (!inst->is_mouse) {
            for (ULONG b = 0u; b < 8u; ++b) {
                if (inst->prev_mods & (1u << b))
                    usb_hid_emit_key(g_hid_mod_to_xt[b], 1u);
            }
            for (ULONG u = 4u; u < 104u; ++u) {
                if (inst->prev_down[u >> 3] & (1u << (u & 7u)))
                    usb_hid_emit_key(g_hid_usage_to_xt[u], 1u);
            }
        }
        inst->in_use = 0u;
    }
}

static NTSTATUS usb_hid_internal_ioctl(PVOID dev_obj, PVOID irp)
{
    UCHAR *irp_b  = (UCHAR *)irp;
    UCHAR *stack  = *(UCHAR **)(irp_b + 0x60u);
    ULONG out_len = *(ULONG *)(stack + 0x04u);
    ULONG in_len  = *(ULONG *)(stack + 0x08u);
    ULONG code    = *(ULONG *)(stack + 0x0cu);
    PVOID sys_buf = *(PVOID *)(irp_b + 0x0cu);
    PVOID type3   = *(PVOID *)(stack + 0x10u);

    if (dev_obj == g_usb.mou_port_dev) {
        switch (code) {
        case IOCTL_INTERNAL_MOUSE_CONNECT: {
            if (in_len < sizeof(CONNECT_DATA) || !type3)
                return usb_complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);
            if (g_usb.mou_class_cb)
                return usb_complete_irp(irp, STATUS_SHARING_VIOLATION, 0u, IO_NO_INCREMENT);
            CONNECT_DATA *cd = (CONNECT_DATA *)type3;
            g_usb.mou_class_dev = cd->ClassDeviceObject;
            g_usb.mou_class_cb  = (PSERVICE_CALLBACK_ROUTINE)cd->ClassService;
            return usb_complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);
        }
        case IOCTL_INTERNAL_MOUSE_DISCONNECT:
            g_usb.mou_class_cb  = 0;
            g_usb.mou_class_dev = 0;
            return usb_complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);
        case IOCTL_INTERNAL_MOUSE_ENABLE:
            g_usb.mou_enabled = 1u;
            return usb_complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);
        case IOCTL_INTERNAL_MOUSE_DISABLE:
            g_usb.mou_enabled = 0u;
            return usb_complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);
        case IOCTL_MOUSE_QUERY_ATTRIBUTES: {
            if (out_len < sizeof(MOUSE_ATTRIBUTES) || !sys_buf)
                return usb_complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u, IO_NO_INCREMENT);
            MOUSE_ATTRIBUTES *ma = (MOUSE_ATTRIBUTES *)sys_buf;
            usb_mem_zero(ma, sizeof(*ma));
            ma->MouseIdentifier      = 0x0020u; /* WHEELMOUSE_I8042_HARDWARE (verified in NT 4.0 I8042PRT.SYS) */
            ma->NumberOfButtons      = 3u;
            ma->SampleRate           = 100u;
            ma->InputDataQueueLength = 100u;
            return usb_complete_irp(irp, STATUS_SUCCESS, sizeof(MOUSE_ATTRIBUTES), IO_NO_INCREMENT);
        }
        default:
            return usb_complete_irp(irp, STATUS_INVALID_DEVICE_REQUEST, 0u, IO_NO_INCREMENT);
        }
    }

    if (dev_obj == g_usb.kbd_port_dev) {
        switch (code) {
        case IOCTL_INTERNAL_KEYBOARD_CONNECT: {
            if (in_len < sizeof(CONNECT_DATA) || !type3)
                return usb_complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);
            if (g_usb.kbd_class_cb)
                return usb_complete_irp(irp, STATUS_SHARING_VIOLATION, 0u, IO_NO_INCREMENT);
            CONNECT_DATA *cd = (CONNECT_DATA *)type3;
            g_usb.kbd_class_dev = cd->ClassDeviceObject;
            g_usb.kbd_class_cb  = (PSERVICE_CALLBACK_ROUTINE)cd->ClassService;
            return usb_complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);
        }
        case IOCTL_INTERNAL_KEYBOARD_DISCONNECT:
            g_usb.kbd_class_cb  = 0;
            g_usb.kbd_class_dev = 0;
            return usb_complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);
        case IOCTL_INTERNAL_KEYBOARD_ENABLE:
            g_usb.kbd_enabled = 1u;
            return usb_complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);
        case IOCTL_INTERNAL_KEYBOARD_DISABLE:
            g_usb.kbd_enabled = 0u;
            return usb_complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);
        case IOCTL_KEYBOARD_QUERY_ATTRIBUTES: {
            if (out_len < sizeof(KEYBOARD_ATTRIBUTES) || !sys_buf)
                return usb_complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u, IO_NO_INCREMENT);
            KEYBOARD_ATTRIBUTES *ka = (KEYBOARD_ATTRIBUTES *)sys_buf;
            usb_mem_zero(ka, sizeof(*ka));
            ka->KeyboardIdentifier.Type    = 4u;
            ka->KeyboardIdentifier.Version = 0u;
            ka->KeyboardMode               = 1u;
            ka->NumberOfFunctionKeys       = 12u;
            ka->NumberOfIndicators         = 3u;
            ka->NumberOfKeysTotal          = 101u;
            ka->InputDataQueueLength       = 100u;
            ka->KeyRepeatMinimum.Rate      = 2u;
            ka->KeyRepeatMinimum.Delay     = 250u;
            ka->KeyRepeatMaximum.Rate      = 30u;
            ka->KeyRepeatMaximum.Delay     = 1000u;
            return usb_complete_irp(irp, STATUS_SUCCESS, sizeof(KEYBOARD_ATTRIBUTES), IO_NO_INCREMENT);
        }
        case IOCTL_KEYBOARD_QUERY_INDICATORS: {
            if (out_len < sizeof(KEYBOARD_INDICATOR_PARAMETERS) || !sys_buf)
                return usb_complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u, IO_NO_INCREMENT);
            KEYBOARD_INDICATOR_PARAMETERS *kp = (KEYBOARD_INDICATOR_PARAMETERS *)sys_buf;
            kp->UnitId   = 0u;
            kp->LedFlags = g_usb.kbd_leds;
            return usb_complete_irp(irp, STATUS_SUCCESS, sizeof(*kp), IO_NO_INCREMENT);
        }
        case IOCTL_KEYBOARD_SET_INDICATORS: {
            if (in_len >= sizeof(KEYBOARD_INDICATOR_PARAMETERS) && sys_buf)
                g_usb.kbd_leds = ((KEYBOARD_INDICATOR_PARAMETERS *)sys_buf)->LedFlags;
            return usb_complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);
        }
        case IOCTL_KEYBOARD_QUERY_TYPEMATIC: {
            if (out_len < sizeof(KEYBOARD_TYPEMATIC_PARAMETERS) || !sys_buf)
                return usb_complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u, IO_NO_INCREMENT);
            usb_mem_copy(sys_buf, &g_usb.kbd_typematic, sizeof(KEYBOARD_TYPEMATIC_PARAMETERS));
            return usb_complete_irp(irp, STATUS_SUCCESS, sizeof(KEYBOARD_TYPEMATIC_PARAMETERS), IO_NO_INCREMENT);
        }
        case IOCTL_KEYBOARD_SET_TYPEMATIC: {
            if (in_len >= sizeof(KEYBOARD_TYPEMATIC_PARAMETERS) && sys_buf)
                usb_mem_copy(&g_usb.kbd_typematic, sys_buf, sizeof(KEYBOARD_TYPEMATIC_PARAMETERS));
            return usb_complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);
        }
        case IOCTL_KEYBOARD_QUERY_INDICATOR_TRANSLATION: {
            if (out_len < 16u || !sys_buf)
                return usb_complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u, IO_NO_INCREMENT);
            USHORT *tr = (USHORT *)sys_buf;
            tr[0] = 3u; tr[1] = 0u;
            tr[2] = 0x3Au; tr[3] = 4u; /* CapsLock */
            tr[4] = 0x45u; tr[5] = 2u; /* NumLock */
            tr[6] = 0x46u; tr[7] = 1u; /* ScrollLock */
            return usb_complete_irp(irp, STATUS_SUCCESS, 16u, IO_NO_INCREMENT);
        }
        default:
            return usb_complete_irp(irp, STATUS_INVALID_DEVICE_REQUEST, 0u, IO_NO_INCREMENT);
        }
    }

    return usb_complete_irp(irp, STATUS_INVALID_DEVICE_REQUEST, 0u, IO_NO_INCREMENT);
}

#endif /* USB8089_HID_H */

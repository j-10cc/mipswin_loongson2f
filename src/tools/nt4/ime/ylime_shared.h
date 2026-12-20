/*
 * ylime_shared.h - Shared memory protocol between YLIME.EXE, YLIMEHK.DLL, and external IMM32 clients
 * Strict freestanding NT 4.0 MIPS C (no libgcc, no struct assignment).
 */
#ifndef YLIME_SHARED_H
#define YLIME_SHARED_H

#define YLIME_SHM_MAGIC   0x594C494Du /* 'YLIM' */
#define YLIME_SHM_VERSION 2u

/* Custom window messages sent between YLIMEHK.DLL, Explorer tray, and YLIME.EXE */
#define WM_YLIME_KEY      0x8001u /* wParam = vk, lParam = kflags (bit0=shift, bit1=ctrl, bit2=alt, bit3=caps, bit4=numlock) */
#define WM_YLIME_SYNC     0x8002u /* notify YLIME.EXE to refresh caret/status */
#define WM_YLIME_COMMIT   0x8003u /* posted to target window if needed */
#define WM_YLIME_TRAY     0x8004u /* Shell_NotifyIconW tray callback message */
#define WM_YLIME_CANCEL   0x8005u /* posted by YLIMEHK CBT/KBD hook when focus leaves active composition target */

/* Flags in YlImeShm.flags */
#define YLIME_FLAG_OPEN       0x0001u /* 1 = Chinese mode, 0 = English mode */
#define YLIME_FLAG_FULLWIDTH  0x0002u /* 1 = Full-width ASCII, 0 = Half-width */
#define YLIME_FLAG_CN_PUNCT   0x0004u /* 1 = Chinese punctuation, 0 = ASCII */
#define YLIME_FLAG_COMPOSING  0x0008u /* 1 = actively composing Pinyin */

/* Modifier bits in WM_YLIME_KEY lParam */
#define YLIME_KFLAG_SHIFT     0x0001u
#define YLIME_KFLAG_CTRL      0x0002u
#define YLIME_KFLAG_ALT       0x0004u
#define YLIME_KFLAG_CAPS      0x0008u
#define YLIME_KFLAG_NUMLOCK   0x0010u

/* Return-value flag for YlImeCommitWide when an ANSI DBCS lead byte was posted but its trail byte failed */
#define YLIME_COMMIT_PARTIAL_DBCS 0x80000000u

/* Returns 1 if (vk, shift_down) is handled by Chinese punctuation when idle & CN_PUNCT is enabled */
static inline int yl_is_cn_punct_vk(unsigned int vk, int shift_down)
{
    if (vk == 0xBCu /* ,< */ || vk == 0xBEu /* .> */ || vk == 0xBAu /* ;: */ ||
        vk == 0xBFu /* /? */ || vk == 0xDEu /* '" */) {
        return 1;
    }
    if (!shift_down && (vk == 0xDBu /* [ */ || vk == 0xDDu /* ] */ || vk == 0xDCu /* \ */)) {
        return 1;
    }
    if (shift_down && (vk == '1' || vk == '4' || vk == '6' || vk == '9' || vk == '0')) {
        return 1;
    }
    return 0;
}

/* Maps an idle (non-composing) virtual key to printable ASCII 0x20..0x7E for Full-Width conversion,
 * or returns 0 if the key is not a direct printable ASCII key (e.g. unshifted lowercase a-z starts Pinyin). */
static inline unsigned char yl_vk_to_fullwidth_ascii(unsigned int vk, int shift_down, int caps_on, int numlock_on)
{
    if (vk == 0x20u /* VK_SPACE */) {
        return shift_down ? 0u : (unsigned char)' ';
    }
    if (vk >= 'A' && vk <= 'Z') {
        /* Unshifted a-z with CapsLock OFF enters Pinyin composition; Shift or CapsLock emits full-width letter */
        if (!shift_down && !caps_on) return 0u;
        int upper = (shift_down ^ caps_on) ? 1 : 0;
        return (unsigned char)((upper ? 'A' : 'a') + (vk - 'A'));
    }
    if (vk >= '0' && vk <= '9') {
        static const char k_shift_num[10] = { ')', '!', '@', '#', '$', '%', '^', '&', '*', '(' };
        return shift_down ? (unsigned char)k_shift_num[vk - '0'] : (unsigned char)vk;
    }
    if (vk >= 0x60u && vk <= 0x69u /* VK_NUMPAD0..9 */) {
        return (numlock_on && !shift_down) ? (unsigned char)('0' + (vk - 0x60u)) : 0u;
    }
    if (vk == 0x6Au /* VK_MULTIPLY */) return (unsigned char)'*';
    if (vk == 0x6Bu /* VK_ADD */)      return (unsigned char)'+';
    if (vk == 0x6Du /* VK_SUBTRACT */) return (unsigned char)'-';
    if (vk == 0x6Eu /* VK_DECIMAL */)  return (numlock_on && !shift_down) ? (unsigned char)'.' : 0u;
    if (vk == 0x6Fu /* VK_DIVIDE */)   return (unsigned char)'/';

    switch (vk) {
    case 0xBAu: return (unsigned char)(shift_down ? ':' : ';');
    case 0xBBu: return (unsigned char)(shift_down ? '+' : '=');
    case 0xBCu: return (unsigned char)(shift_down ? '<' : ',');
    case 0xBDu: return (unsigned char)(shift_down ? '_' : '-');
    case 0xBEu: return (unsigned char)(shift_down ? '>' : '.');
    case 0xBFu: return (unsigned char)(shift_down ? '?' : '/');
    case 0xC0u: return (unsigned char)(shift_down ? '~' : '`');
    case 0xDBu: return (unsigned char)(shift_down ? '{' : '[');
    case 0xDCu: return (unsigned char)(shift_down ? '|' : '\\');
    case 0xDDu: return (unsigned char)(shift_down ? '}' : ']');
    case 0xDEu: return (unsigned char)(shift_down ? '"' : '\'');
    default:    return 0u;
    }
}

static inline unsigned short yl_ascii_to_fullwidth_w(unsigned char ch)
{
    if (ch == ' ') return 0x3000u;
    if (ch >= 0x21u && ch <= 0x7Eu) return (unsigned short)(0xFEE0u + (unsigned short)ch);
    return (unsigned short)ch;
}

typedef struct {
    unsigned int magic;
    unsigned int version;
    unsigned int hwnd_ime;      /* YLIME.EXE floating status window handle */
    unsigned int hwnd_cand;     /* YLIME.EXE candidate window handle */
    unsigned int hwnd_menu;     /* YLIME.EXE right-click popup menu handle */
    unsigned int ime_tid;       /* YLIME.EXE UI thread ID */
    unsigned int hhk_kbd;       /* global WH_KEYBOARD hook handle */
    unsigned int hhk_cbt;       /* global WH_CBT hook handle */
    unsigned int flags;         /* YLIME_FLAG_* */

    /* Updated by YLIMEHK.DLL inside the foreground target process */
    unsigned int target_top_hwnd;
    unsigned int target_hwnd;
    unsigned int target_tid;
    unsigned int target_is_unicode;
    int          caret_x;       /* screen X of caret */
    int          caret_y;       /* screen Y of caret */

    /* Active composition target bound by YLIME.EXE & guarded synchronously by WH_CBT */
    unsigned int comp_top_hwnd;
    unsigned int comp_hwnd;
    unsigned int comp_tid;
    unsigned int comp_invalidated;
    unsigned int restoring_focus;

    /* Live focus/activation observed across desktop threads */
    unsigned int observed_fg_hwnd;
    unsigned int observed_focus_hwnd;
    unsigned int observed_tid;

    /* Updated by external IMM32 clients (when an app calls ImmSetCompositionWindow / ImmSetOpenStatus) */
    unsigned int imm_hwnd;
    unsigned int imm_active;
    int          imm_caret_x;
    int          imm_caret_y;
    unsigned int imm_seq;       /* incremented when result_w is updated */

    /* Preedit & commit buffers (UTF-16LE) */
    unsigned int comp_len;
    unsigned short comp_w[64];
    unsigned int result_len;
    unsigned short result_w[64];
} YlImeShm;

#endif /* YLIME_SHARED_H */

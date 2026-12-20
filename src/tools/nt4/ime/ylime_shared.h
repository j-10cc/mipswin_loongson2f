/*
 * ylime_shared.h - Shared memory protocol between YLIME.EXE, YLIMEHK.DLL, and external IMM32 clients
 * Strict freestanding NT 4.0 MIPS C (no libgcc, no struct assignment).
 */
#ifndef YLIME_SHARED_H
#define YLIME_SHARED_H

#define YLIME_SHM_MAGIC   0x594C494Du /* 'YLIM' */
#define YLIME_SHM_VERSION 1u

/* Custom window messages sent between YLIMEHK.DLL and YLIME.EXE */
#define WM_YLIME_KEY      0x8001u /* wParam = vk, lParam = flags (bit0=shift, bit1=ctrl, bit2=alt, bit16=composing) */
#define WM_YLIME_SYNC     0x8002u /* notify YLIME.EXE to refresh caret/status */
#define WM_YLIME_COMMIT   0x8003u /* posted to target window if needed */

/* Flags in YlImeShm.flags */
#define YLIME_FLAG_OPEN       0x0001u /* 1 = Chinese mode, 0 = English mode */
#define YLIME_FLAG_FULLWIDTH  0x0002u /* 1 = Full-width ASCII, 0 = Half-width */
#define YLIME_FLAG_CN_PUNCT   0x0004u /* 1 = Chinese punctuation, 0 = ASCII */
#define YLIME_FLAG_COMPOSING  0x0008u /* 1 = actively composing Pinyin */

/* Return-value flag for YlImeCommitWide when an ANSI DBCS lead byte was posted but its trail byte failed */
#define YLIME_COMMIT_PARTIAL_DBCS 0x80000000u

typedef struct {
    unsigned int magic;
    unsigned int version;
    unsigned int hwnd_ime;      /* YLIME.EXE hidden/status window handle */
    unsigned int hwnd_cand;     /* YLIME.EXE candidate window handle */
    unsigned int flags;         /* YLIME_FLAG_* */

    /* Updated by YLIMEHK.DLL inside the foreground target process */
    unsigned int target_hwnd;
    unsigned int target_tid;
    unsigned int target_is_unicode;
    int          caret_x;       /* screen X of caret */
    int          caret_y;       /* screen Y of caret */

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

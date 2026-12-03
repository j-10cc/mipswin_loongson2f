/* Yeeloong 8089B SM712 Shadow-RAM Display Driver (SM712FB.DLL) for NT 4.0 MIPS.
 *
 * Root-cause fix for real Loongson-2F + Bonito64 + SM712 hardware GUI freeze:
 *   NT 4.0's MIPS III WIN32K.SYS and NTOSKRNL!RtlMoveMemory execute 64-bit and
 *   unaligned load/store instructions (ld, sd, ldl, ldr, sdl, sdr) directly on
 *   GDI bitmap surfaces (especially software cursor save/restore on mouse move
 *   and dialog SaveBits). Across Bonito64 onto the legacy 32-bit PCI SM712
 *   framebuffer (0x14000000), 64-bit/unaligned MMIO reads & writes stall the
 *   PCI bridge and permanently freeze the CPU BIU (stopping even IP7).
 *
 * Architecture:
 *   1. Delegates PDEV / mode / palette / dither setup to Microsoft's native
 *      framebuf.dll via EngLoadImage(L"framebuf.dll").
 *   2. Replaces the hardware-VRAM bitmap with a cached System-RAM shadow bitmap
 *      (psoShadow, STYPE_BITMAP) + a device-managed surface (hsurfDev,
 *      STYPE_DEVICE) hooking all GDI drawing entry points.
 *   3. WIN32K.SYS executes 100% of reads and 64-bit/unaligned writes in cached
 *      System RAM; dirty rectangles are pushed to SM712 VRAM exclusively via
 *      4-byte aligned 32-bit `sw` stores (zero VRAM reads, zero 64-bit MMIO).
 */
#include <stdint.h>

typedef int32_t  LONG;
typedef uint32_t ULONG;
typedef uint32_t FLONG;
typedef uint32_t ROP4;
typedef uint32_t MIX;
typedef int32_t  BOOL;
typedef void    *HANDLE;
typedef void    *DHPDEV;
typedef void    *HDEV;
typedef void    *DHSURF;
typedef void    *HSURF;
typedef void    *HBITMAP;

typedef struct { LONG cx, cy; } SIZEL;
typedef struct { LONG x, y; } POINTL;
typedef struct { LONG left, top, right, bottom; } RECTL;
typedef struct { LONG xLeft, yTop, xRight, yBottom; } RECTFX;

typedef struct {
    ULONG iFunc;
    void *pfn;
} DRVFN;

typedef struct {
    ULONG  iDriverVersion;
    ULONG  c;
    DRVFN *pdrvfn;
} DRVENABLEDATA;

typedef struct {
    DHSURF   dhsurf;
    HSURF    hsurf;
    DHPDEV   dhpdev;
    HDEV     hdev;
    SIZEL    sizlBitmap;
    ULONG    cjBits;
    void    *pvBits;
    void    *pvScan0;
    LONG     lDelta;
    ULONG    iUniq;
    ULONG    iBitmapFormat;
    uint16_t iType;
    uint16_t fjBitmap;
} SURFOBJ;

typedef struct {
    ULONG   iUniq;
    RECTL   rclBounds;
    uint8_t iDComplexity;
    uint8_t iFComplexity;
    uint8_t iMode;
    uint8_t fjOptions;
} CLIPOBJ;

typedef struct {
    ULONG cGlyphs;
    FLONG flAccel;
    ULONG ulCharInc;
    RECTL rclBkGround;
} STROBJ;

/* WIN32K.SYS imports */
extern HANDLE   EngLoadImage(const uint16_t *pwszDriver);
extern void     EngUnloadImage(HANDLE hModule);
extern void    *EngAllocMem(ULONG flags, ULONG cj, ULONG tag);
extern void     EngFreeMem(void *pv);
extern HBITMAP  EngCreateBitmap(LONG cx, LONG cy, LONG lDelta, ULONG iFormat, FLONG fl, void *pvBits);
extern HSURF    EngCreateDeviceSurface(DHSURF dhsurf, LONG cx, LONG cy, ULONG iFormat);
extern BOOL     EngAssociateSurface(HSURF hsurf, HDEV hdev, FLONG flHooks);
extern SURFOBJ *EngLockSurface(HSURF hsurf);
extern void     EngUnlockSurface(SURFOBJ *pso);
extern BOOL     EngDeleteSurface(HSURF hsurf);

extern BOOL EngBitBlt(SURFOBJ *psoTrg, SURFOBJ *psoSrc, SURFOBJ *psoMask, CLIPOBJ *pco,
                      void *pxlo, RECTL *prclTrg, POINTL *pptlSrc, POINTL *pptlMask,
                      void *pbo, POINTL *pptlBrush, ROP4 rop4);
extern BOOL EngCopyBits(SURFOBJ *psoDst, SURFOBJ *psoSrc, CLIPOBJ *pco, void *pxlo,
                        RECTL *prclDst, POINTL *pptlSrc);
extern BOOL EngTextOut(SURFOBJ *pso, STROBJ *pstro, void *pfo, CLIPOBJ *pco,
                       RECTL *prclExtra, RECTL *prclOpaque, void *pboFore,
                       void *pboOpaque, POINTL *pptlOrg, MIX mix);
extern BOOL EngPaint(SURFOBJ *pso, CLIPOBJ *pco, void *pbo, POINTL *pptlBrushOrg, MIX mix);
extern BOOL EngStrokePath(SURFOBJ *pso, void *ppo, CLIPOBJ *pco, void *pxo, void *pbo,
                          POINTL *pptlBrushOrg, void *plineattrs, MIX mix);
extern void PATHOBJ_vGetBounds(void *ppo, RECTFX *prectfx);

/* winddi.h constants (binary-verified against NT 4.0 MIPS WIN32K.SYS, FRAMEBUF.DLL & VGA.DLL) */
enum {
    DDI_DRIVER_VERSION_NT4    = 0x00020000u,
    BMF_16BPP                 = 4u,
    BMF_TOPDOWN               = 1u,
    STYPE_DEVICE              = 1u,
    FL_ZERO_MEMORY            = 1u,

    INDEX_DrvEnablePDEV       = 0u,
    INDEX_DrvCompletePDEV     = 1u,
    INDEX_DrvDisablePDEV      = 2u,
    INDEX_DrvEnableSurface    = 3u,
    INDEX_DrvDisableSurface   = 4u,
    INDEX_DrvAssertMode       = 5u,
    INDEX_DrvDisableDriver    = 8u,
    INDEX_DrvDitherColor      = 13u,
    INDEX_DrvStrokePath       = 14u,
    INDEX_DrvPaint            = 17u,
    INDEX_DrvBitBlt           = 18u,
    INDEX_DrvCopyBits         = 19u,
    INDEX_DrvSetPalette       = 22u,
    INDEX_DrvTextOut          = 23u,
    INDEX_DrvGetModes         = 41u,

    HOOK_BITBLT               = 0x0001u,
    HOOK_TEXTOUT              = 0x0008u,
    HOOK_PAINT                = 0x0010u,
    HOOK_STROKEPATH           = 0x0020u,
    HOOK_COPYBITS             = 0x0400u,

    SM712_HOOKS = HOOK_BITBLT | HOOK_TEXTOUT | HOOK_PAINT |
                  HOOK_STROKEPATH | HOOK_COPYBITS,
};

typedef BOOL   (*pfn_DrvEnableDriver)(ULONG, ULONG, DRVENABLEDATA *);
typedef DHPDEV (*pfn_DrvEnablePDEV)(void *, void *, ULONG, HSURF *, ULONG, ULONG *,
                                    ULONG, void *, HDEV, void *, HANDLE);
typedef void   (*pfn_DrvCompletePDEV)(DHPDEV, HDEV);
typedef void   (*pfn_DrvDisablePDEV)(DHPDEV);
typedef HSURF  (*pfn_DrvEnableSurface)(DHPDEV);
typedef void   (*pfn_DrvDisableSurface)(DHPDEV);
typedef BOOL   (*pfn_DrvAssertMode)(DHPDEV, BOOL);
typedef ULONG  (*pfn_DrvGetModes)(HANDLE, ULONG, void *);
typedef BOOL   (*pfn_DrvSetPalette)(DHPDEV, void *, FLONG, ULONG, ULONG);
typedef ULONG  (*pfn_DrvDitherColor)(DHPDEV, ULONG, ULONG, ULONG *);

typedef struct {
    DHPDEV             dhpdev;
    HSURF              hsurfDev;
    HBITMAP            hbmShadow;
    SURFOBJ           *psoShadow;
    volatile uint32_t *hw_vram;
    LONG               cx;
    LONG               cy;
    LONG               lDelta;
} SM712_SURF;

static HANDLE                g_hFramebuf;
static pfn_DrvEnablePDEV     g_fb_EnablePDEV;
static pfn_DrvCompletePDEV   g_fb_CompletePDEV;
static pfn_DrvDisablePDEV    g_fb_DisablePDEV;
static pfn_DrvEnableSurface  g_fb_EnableSurface;
static pfn_DrvDisableSurface g_fb_DisableSurface;
static pfn_DrvAssertMode     g_fb_AssertMode;
static pfn_DrvGetModes       g_fb_GetModes;
static pfn_DrvSetPalette     g_fb_SetPalette;
static pfn_DrvDitherColor    g_fb_DitherColor;

static SM712_SURF *g_slots[4];
static uint16_t g_w_framebuf_dll[] = {
    'f','r','a','m','e','b','u','f','.','d','l','l',0
};

static void set_rect(RECTL *r, LONG left, LONG top, LONG right, LONG bottom)
{
    r->left   = left;
    r->top    = top;
    r->right  = right;
    r->bottom = bottom;
}

static BOOL ensure_framebuf(void)
{
    if (g_fb_EnablePDEV)
        return 1;

    /* EngLoadImage returns WIN32K LDEV*; LDEV[2] (+0x08) is SYSTEM_GDI_DRIVER_INFORMATION*,
     * and SYSTEM_GDI_DRIVER_INFORMATION[4] (+0x10) is EntryPoint (DrvEnableDriver).
     * Do NOT call EngFindImageProcAddress on framebuf.dll: WIN32K+0x0c3834 dereferences
     * ExportSectionPointer+0x20 before checking "DrvEnableDriver", and framebuf.dll has no .edata. */
    HANDLE h = EngLoadImage(g_w_framebuf_dll);
    if (!h)
        return 0;

    void **pldev = (void **)h;
    void **pGdiInfo = (void **)pldev[2];
    pfn_DrvEnableDriver fnEnable = pGdiInfo ? (pfn_DrvEnableDriver)pGdiInfo[4] : 0;
    DRVENABLEDATA ded;
    ded.iDriverVersion = 0;
    ded.c = 0;
    ded.pdrvfn = 0;
    if (!fnEnable || !fnEnable(DDI_DRIVER_VERSION_NT4, sizeof(ded), &ded) || !ded.pdrvfn) {
        EngUnloadImage(h);
        return 0;
    }

    for (ULONG i = 0; i < ded.c; ++i) {
        void *p = ded.pdrvfn[i].pfn;
        switch (ded.pdrvfn[i].iFunc) {
        case INDEX_DrvEnablePDEV:     g_fb_EnablePDEV     = (pfn_DrvEnablePDEV)p; break;
        case INDEX_DrvCompletePDEV:   g_fb_CompletePDEV   = (pfn_DrvCompletePDEV)p; break;
        case INDEX_DrvDisablePDEV:    g_fb_DisablePDEV    = (pfn_DrvDisablePDEV)p; break;
        case INDEX_DrvEnableSurface:  g_fb_EnableSurface  = (pfn_DrvEnableSurface)p; break;
        case INDEX_DrvDisableSurface: g_fb_DisableSurface = (pfn_DrvDisableSurface)p; break;
        case INDEX_DrvAssertMode:     g_fb_AssertMode     = (pfn_DrvAssertMode)p; break;
        case INDEX_DrvGetModes:       g_fb_GetModes       = (pfn_DrvGetModes)p; break;
        case INDEX_DrvSetPalette:     g_fb_SetPalette     = (pfn_DrvSetPalette)p; break;
        case INDEX_DrvDitherColor:    g_fb_DitherColor    = (pfn_DrvDitherColor)p; break;
        default: break;
        }
    }

    if (!g_fb_EnablePDEV || !g_fb_EnableSurface || !g_fb_DisableSurface) {
        EngUnloadImage(h);
        g_fb_EnablePDEV = 0;
        return 0;
    }
    g_hFramebuf = h;
    return 1;
}

static SM712_SURF *surf_from_pso(SURFOBJ *pso)
{
    if (pso && pso->iType == STYPE_DEVICE && pso->dhsurf)
        return (SM712_SURF *)pso->dhsurf;
    return 0;
}

static SURFOBJ *shadow_or_orig(SURFOBJ *pso)
{
    SM712_SURF *sc = surf_from_pso(pso);
    return sc ? sc->psoShadow : pso;
}

/* Strictly 32-bit aligned `sw`-only blit from cached System RAM shadow to SM712 PCI VRAM.
 * Zero PCI reads, zero 64-bit ld/sd, zero unaligned ldl/ldr/sdl/sdr/lwl/lwr/swl/swr! */
static void sm712_blit_rect(SM712_SURF *sc, const RECTL *r)
{
    if (!sc || !sc->hw_vram || !sc->psoShadow || !sc->psoShadow->pvScan0 || !r)
        return;

    LONG x0 = r->left <= r->right ? r->left : r->right;
    LONG x1 = r->left <= r->right ? r->right : r->left;
    LONG y0 = r->top <= r->bottom ? r->top : r->bottom;
    LONG y1 = r->top <= r->bottom ? r->bottom : r->top;

    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > sc->cx) x1 = sc->cx;
    if (y1 > sc->cy) y1 = sc->cy;
    if (x0 >= x1 || y0 >= y1)
        return;

    const uint32_t w0 = (uint32_t)x0 >> 1;
    const uint32_t w1 = ((uint32_t)x1 + 1u) >> 1;
    const uint32_t words_per_row = (uint32_t)sc->lDelta >> 2;
    const uint32_t *src_base = (const uint32_t *)sc->psoShadow->pvScan0;
    volatile uint32_t *dst_base = sc->hw_vram;

    for (LONG y = y0; y < y1; ++y) {
        const uint32_t off = (uint32_t)y * words_per_row + w0;
        const uint32_t *src = src_base + off;
        volatile uint32_t *dst = dst_base + off;
        for (uint32_t n = w1 - w0; n != 0u; --n) {
            uint32_t px = *src++;
            *dst++ = px;
            __asm__ volatile("" ::: "memory");
        }
    }
    __asm__ volatile("sync" ::: "memory");
}

static void sm712_blit_path(SM712_SURF *sc, void *ppo, CLIPOBJ *pco)
{
    if (!sc)
        return;
    RECTL r;
    set_rect(&r, 0, 0, sc->cx, sc->cy);
    if (ppo) {
        RECTFX fx;
        fx.xLeft = 0;
        fx.yTop = 0;
        fx.xRight = 0;
        fx.yBottom = 0;
        PATHOBJ_vGetBounds(ppo, &fx);
        r.left   = (fx.xLeft >> 4) - 4;
        r.top    = (fx.yTop >> 4) - 4;
        r.right  = ((fx.xRight + 15) >> 4) + 4;
        r.bottom = ((fx.yBottom + 15) >> 4) + 4;
    }
    if (pco) {
        if (pco->rclBounds.left > r.left)     r.left   = pco->rclBounds.left;
        if (pco->rclBounds.top > r.top)       r.top    = pco->rclBounds.top;
        if (pco->rclBounds.right < r.right)   r.right  = pco->rclBounds.right;
        if (pco->rclBounds.bottom < r.bottom) r.bottom = pco->rclBounds.bottom;
    }
    sm712_blit_rect(sc, &r);
}

static ULONG Sm712DrvGetModes(HANDLE hDriver, ULONG cjSize, void *pdm)
{
    if (!ensure_framebuf() || !g_fb_GetModes)
        return 0;
    return g_fb_GetModes(hDriver, cjSize, pdm);
}

static DHPDEV Sm712DrvEnablePDEV(void *pdm, void *pwszLogAddr, ULONG cPat, HSURF *phsurfPat,
                                 ULONG cjCaps, ULONG *pdevcaps, ULONG cjDevInfo, void *pdi,
                                 HDEV hdev, void *pwszDevName, HANDLE hDriver)
{
    if (!ensure_framebuf() || !g_fb_EnablePDEV)
        return 0;
    return g_fb_EnablePDEV(pdm, pwszLogAddr, cPat, phsurfPat, cjCaps, pdevcaps,
                           cjDevInfo, pdi, hdev, pwszDevName, hDriver);
}

static void Sm712DrvCompletePDEV(DHPDEV dhpdev, HDEV hdev)
{
    if (g_fb_CompletePDEV)
        g_fb_CompletePDEV(dhpdev, hdev);
}

static void Sm712DrvDisablePDEV(DHPDEV dhpdev)
{
    if (g_fb_DisablePDEV)
        g_fb_DisablePDEV(dhpdev);
}

static BOOL Sm712DrvSetPalette(DHPDEV dhpdev, void *ppalo, FLONG fl, ULONG iStart, ULONG cColors)
{
    if (!g_fb_SetPalette)
        return 1;
    return g_fb_SetPalette(dhpdev, ppalo, fl, iStart, cColors);
}

static ULONG Sm712DrvDitherColor(DHPDEV dhpdev, ULONG iMode, ULONG rgb, ULONG *pul)
{
    if (!g_fb_DitherColor)
        return 0;
    return g_fb_DitherColor(dhpdev, iMode, rgb, pul);
}

static HSURF Sm712DrvEnableSurface(DHPDEV dhpdev)
{
    if (!ensure_framebuf() || !g_fb_EnableSurface || !dhpdev)
        return 0;

    HSURF hbmOrig = g_fb_EnableSurface(dhpdev);
    if (!hbmOrig)
        return 0;

    uint32_t *p = (uint32_t *)dhpdev;
    HDEV hdevEng = (HDEV)(uintptr_t)p[1];
    volatile uint32_t *hw_vram = (volatile uint32_t *)(uintptr_t)p[4];
    LONG cx = (LONG)p[5];
    LONG cy = (LONG)p[6];
    LONG lDelta = (LONG)p[8];

    /* Delete raw PCI-VRAM bitmap immediately so WIN32K never accesses 0x14000000 directly. */
    EngDeleteSurface(hbmOrig);
    p[2] = 0;

    SM712_SURF *sc = (SM712_SURF *)EngAllocMem(FL_ZERO_MEMORY, sizeof(SM712_SURF), 0x32313753u);
    if (!sc)
        return 0;

    sc->dhpdev    = dhpdev;
    sc->hw_vram   = hw_vram;
    sc->cx        = cx;
    sc->cy        = cy;
    sc->lDelta    = lDelta;
    sc->hbmShadow = EngCreateBitmap(cx, cy, lDelta, BMF_16BPP, BMF_TOPDOWN, 0);
    if (!sc->hbmShadow) {
        EngFreeMem(sc);
        return 0;
    }

    sc->psoShadow = EngLockSurface((HSURF)sc->hbmShadow);
    if (!sc->psoShadow || !sc->psoShadow->pvScan0) {
        if (sc->psoShadow)
            EngUnlockSurface(sc->psoShadow);
        EngDeleteSurface((HSURF)sc->hbmShadow);
        EngFreeMem(sc);
        return 0;
    }

    sc->hsurfDev = EngCreateDeviceSurface((DHSURF)sc, cx, cy, BMF_16BPP);
    if (!sc->hsurfDev || !EngAssociateSurface(sc->hsurfDev, hdevEng, SM712_HOOKS)) {
        if (sc->hsurfDev)
            EngDeleteSurface(sc->hsurfDev);
        EngUnlockSurface(sc->psoShadow);
        EngDeleteSurface((HSURF)sc->hbmShadow);
        EngFreeMem(sc);
        return 0;
    }

    p[2] = (uint32_t)(uintptr_t)sc->hsurfDev;
    for (unsigned i = 0; i < 4u; ++i) {
        if (!g_slots[i]) {
            g_slots[i] = sc;
            break;
        }
    }
    return sc->hsurfDev;
}

static void Sm712DrvDisableSurface(DHPDEV dhpdev)
{
    SM712_SURF *sc = 0;
    for (unsigned i = 0; i < 4u; ++i) {
        if (g_slots[i] && g_slots[i]->dhpdev == dhpdev) {
            sc = g_slots[i];
            g_slots[i] = 0;
            break;
        }
    }
    if (g_fb_DisableSurface && dhpdev)
        g_fb_DisableSurface(dhpdev);
    if (sc) {
        if (sc->psoShadow)
            EngUnlockSurface(sc->psoShadow);
        if (sc->hbmShadow)
            EngDeleteSurface((HSURF)sc->hbmShadow);
        EngFreeMem(sc);
    }
}

static BOOL Sm712DrvAssertMode(DHPDEV dhpdev, BOOL bEnable)
{
    if (!g_fb_AssertMode)
        return 0;
    BOOL ok = g_fb_AssertMode(dhpdev, bEnable);
    if (ok && bEnable) {
        for (unsigned i = 0; i < 4u; ++i) {
            if (g_slots[i] && g_slots[i]->dhpdev == dhpdev) {
                RECTL full;
                set_rect(&full, 0, 0, g_slots[i]->cx, g_slots[i]->cy);
                sm712_blit_rect(g_slots[i], &full);
                break;
            }
        }
    }
    return ok;
}

static void Sm712DrvDisableDriver(void)
{
    if (g_hFramebuf) {
        EngUnloadImage(g_hFramebuf);
        g_hFramebuf = 0;
    }
    g_fb_EnablePDEV = 0;
}

static BOOL Sm712DrvCopyBits(SURFOBJ *psoDst, SURFOBJ *psoSrc, CLIPOBJ *pco,
                             void *pxlo, RECTL *prclDst, POINTL *pptlSrc)
{
    SM712_SURF *scDst = surf_from_pso(psoDst);
    BOOL ok = EngCopyBits(shadow_or_orig(psoDst), shadow_or_orig(psoSrc),
                          pco, pxlo, prclDst, pptlSrc);
    if (ok && scDst)
        sm712_blit_rect(scDst, prclDst);
    return ok;
}

static BOOL Sm712DrvBitBlt(SURFOBJ *psoTrg, SURFOBJ *psoSrc, SURFOBJ *psoMask, CLIPOBJ *pco,
                           void *pxlo, RECTL *prclTrg, POINTL *pptlSrc, POINTL *pptlMask,
                           void *pbo, POINTL *pptlBrush, ROP4 rop4)
{
    SM712_SURF *scTrg = surf_from_pso(psoTrg);
    BOOL ok = EngBitBlt(shadow_or_orig(psoTrg), shadow_or_orig(psoSrc), psoMask, pco,
                        pxlo, prclTrg, pptlSrc, pptlMask, pbo, pptlBrush, rop4);
    if (ok && scTrg)
        sm712_blit_rect(scTrg, prclTrg);
    return ok;
}

static BOOL Sm712DrvTextOut(SURFOBJ *pso, STROBJ *pstro, void *pfo, CLIPOBJ *pco,
                            RECTL *prclExtra, RECTL *prclOpaque, void *pboFore,
                            void *pboOpaque, POINTL *pptlOrg, MIX mix)
{
    SM712_SURF *sc = surf_from_pso(pso);
    BOOL ok = EngTextOut(shadow_or_orig(pso), pstro, pfo, pco, prclExtra, prclOpaque,
                         pboFore, pboOpaque, pptlOrg, mix);
    if (ok && sc) {
        if (prclOpaque)
            sm712_blit_rect(sc, prclOpaque);
        if (pstro)
            sm712_blit_rect(sc, &pstro->rclBkGround);
        if (prclExtra) {
            const RECTL *er = prclExtra;
            while (er->left != er->right || er->top != er->bottom) {
                sm712_blit_rect(sc, er);
                ++er;
            }
        }
        if (!prclOpaque && !pstro) {
            RECTL full;
            set_rect(&full, 0, 0, sc->cx, sc->cy);
            sm712_blit_rect(sc, pco ? &pco->rclBounds : &full);
        }
    }
    return ok;
}

static BOOL Sm712DrvPaint(SURFOBJ *pso, CLIPOBJ *pco, void *pbo, POINTL *pptlBrushOrg, MIX mix)
{
    SM712_SURF *sc = surf_from_pso(pso);
    BOOL ok = EngPaint(shadow_or_orig(pso), pco, pbo, pptlBrushOrg, mix);
    if (ok && sc) {
        RECTL full;
        set_rect(&full, 0, 0, sc->cx, sc->cy);
        sm712_blit_rect(sc, pco ? &pco->rclBounds : &full);
    }
    return ok;
}

static BOOL Sm712DrvStrokePath(SURFOBJ *pso, void *ppo, CLIPOBJ *pco, void *pxo, void *pbo,
                               POINTL *pptlBrushOrg, void *plineattrs, MIX mix)
{
    SM712_SURF *sc = surf_from_pso(pso);
    BOOL ok = EngStrokePath(shadow_or_orig(pso), ppo, pco, pxo, pbo,
                            pptlBrushOrg, plineattrs, mix);
    if (ok && sc)
        sm712_blit_path(sc, ppo, pco);
    return ok;
}

static DRVFN g_drvfn[] = {
    { INDEX_DrvEnablePDEV,     (void *)Sm712DrvEnablePDEV },
    { INDEX_DrvCompletePDEV,   (void *)Sm712DrvCompletePDEV },
    { INDEX_DrvDisablePDEV,    (void *)Sm712DrvDisablePDEV },
    { INDEX_DrvEnableSurface,  (void *)Sm712DrvEnableSurface },
    { INDEX_DrvDisableSurface, (void *)Sm712DrvDisableSurface },
    { INDEX_DrvAssertMode,     (void *)Sm712DrvAssertMode },
    { INDEX_DrvDisableDriver,  (void *)Sm712DrvDisableDriver },
    { INDEX_DrvGetModes,       (void *)Sm712DrvGetModes },
    { INDEX_DrvSetPalette,     (void *)Sm712DrvSetPalette },
    { INDEX_DrvDitherColor,    (void *)Sm712DrvDitherColor },
    { INDEX_DrvStrokePath,     (void *)Sm712DrvStrokePath },
    { INDEX_DrvPaint,          (void *)Sm712DrvPaint },
    { INDEX_DrvBitBlt,         (void *)Sm712DrvBitBlt },
    { INDEX_DrvCopyBits,       (void *)Sm712DrvCopyBits },
    { INDEX_DrvTextOut,        (void *)Sm712DrvTextOut },
};

BOOL DrvEnableDriver(ULONG iEngineVersion, ULONG cj, DRVENABLEDATA *pded)
{
    (void)iEngineVersion;
    if (!pded)
        return 0;
    if (cj >= 12u)
        pded->pdrvfn = g_drvfn;
    if (cj >= 8u)
        pded->c = (ULONG)(sizeof(g_drvfn) / sizeof(g_drvfn[0]));
    if (cj >= 4u)
        pded->iDriverVersion = DDI_DRIVER_VERSION_NT4;
    return 1;
}

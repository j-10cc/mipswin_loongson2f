#!/usr/bin/env python3
from __future__ import annotations
"""Generates host-clang wrappers in a temp build dir directly from live nt-toolchain/ sources
(changing only MIPS inline `cache`/`sync`/`mtc0` asm & fixed KSEG1 MMIO constants to host hooks)
so G2 C harnesses execute the exact production C functions without polluting nt-toolchain/.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
NT = ROOT / "src" / "nt-toolchain"


def strip_mips_asm(src: str) -> str:
    return re.sub(
        r"__asm__\s+volatile\s*\([^;]*?\)\s*;",
        "__sync_synchronize();",
        src,
        flags=re.DOTALL,
    )


def main() -> None:
    out_dir = Path(sys.argv[1])
    out_dir.mkdir(parents=True, exist_ok=True)

    # 1. USB8089 headers + usb8089.c
    defs = strip_mips_asm((NT / "usb8089_defs.h").read_text())
    defs = defs.replace(
        "#define USB_M0_DIAG ((USB_M0_DIAG_SHARED *)(uintptr_t)M0_DIAG_KSEG1_BASE)",
        "extern USB_M0_DIAG_SHARED g_host_m0_diag;\n#define USB_M0_DIAG (&g_host_m0_diag)",
    )
    (out_dir / "usb8089_defs.h").write_text(defs)

    hcd = strip_mips_asm((NT / "usb8089_hcd.h").read_text())
    hcd, n_irq = re.subn(
        r"static inline ULONG usb_irq_save_disable\(void\).*?static inline void usb_irq_restore\(ULONG sr\)\s*\{.*?\}",
        """extern ULONG host_usb_irq_save_disable(void);
extern void  host_usb_irq_restore(ULONG sr);
static inline ULONG usb_irq_save_disable(void) { return host_usb_irq_save_disable(); }
static inline void  usb_irq_restore(ULONG sr)  { host_usb_irq_restore(sr); }""",
        hcd,
        count=1,
        flags=re.DOTALL,
    )
    assert n_irq == 1, "Could not hook usb_irq_save_disable/restore in usb8089_hcd.h"
    hcd = re.sub(
        r"static inline void hc_write32\(volatile UCHAR \*base, ULONG off, ULONG val\)\s*\{.*?\}",
        """extern void host_hc_write32(volatile UCHAR *base, ULONG off, ULONG val);
static inline void hc_write32(volatile UCHAR *base, ULONG off, ULONG val) { host_hc_write32(base, off, val); }""",
        hcd,
        flags=re.DOTALL,
    )
    hcd = hcd.replace(
        "(*(const volatile ULONG *)(uintptr_t)0xbfe00010u)",
        "g_host_bonito_pcimap_cfg",
    )
    hcd = hcd.replace(
        "hc->dma_kseg1  = (UCHAR *)(uintptr_t)(0xa0000000u | dp.LowPart);",
        "hc->dma_kseg1  = (UCHAR *)dma_va;",
    )
    hcd = hcd.replace(
        "ULONG ka = (0x80000000u | phys) + off;",
        "ULONG ka = (0x80000000u | phys) + off; (void)ka;",
    )
    (out_dir / "usb8089_hcd.h").write_text(hcd)

    hid = strip_mips_asm((NT / "usb8089_hid.h").read_text())
    (out_dir / "usb8089_hid.h").write_text(hid)

    msc = strip_mips_asm((NT / "usb8089_msc.h").read_text())
    msc = msc.replace("ULONG diag_i = 4u;", "ULONG diag_i = 4u; (void)diag_i;")
    (out_dir / "usb8089_msc.h").write_text(msc)

    usb_c = strip_mips_asm((NT / "usb8089.c").read_text())
    # Rename DriverEntry in usb8089.c so host 64-bit doesn't trip over 32-bit DriverObject+0x38 table
    usb_c = usb_c.replace("NTSTATUS DriverEntry(", "NTSTATUS Usb8089DriverEntry_Unused(")
    (out_dir / "usb8089_host.inc").write_text(usb_c)

    # 2. CS5536AC.SYS kernel driver (cs5536ac.c) with ACC I/O port recorder hooks
    ac_c = strip_mips_asm((NT / "cs5536ac.c").read_text())
    ac_c, nrep = re.subn(
        r"static UCHAR acc_in8\(CS5536_AC_DEV \*d, ULONG reg\).*?static void acc_out32\(CS5536_AC_DEV \*d, ULONG reg, ULONG val\)\s*\{.*?\}",
        """extern UCHAR  host_acc_in8(void *d, ULONG off);
extern void   host_acc_out8(void *d, ULONG off, UCHAR v);
extern USHORT host_acc_in16(void *d, ULONG off);
extern void   host_acc_out16(void *d, ULONG off, USHORT v);
extern ULONG  host_acc_in32(void *d, ULONG off);
extern void   host_acc_out32(void *d, ULONG off, ULONG v);
#define acc_in8(d, off)       host_acc_in8((d), (off))
#define acc_out8(d, off, v)   host_acc_out8((d), (off), (v))
#define acc_in16(d, off)      host_acc_in16((d), (off))
#define acc_out16(d, off, v)  host_acc_out16((d), (off), (v))
#define acc_in32(d, off)      host_acc_in32((d), (off))
#define acc_out32(d, off, v)  host_acc_out32((d), (off), (v))""",
        ac_c,
        count=1,
        flags=re.DOTALL,
    )
    assert nrep == 1, "Could not hook acc_in*/acc_out* in cs5536ac.c"
    ac_c = ac_c.replace("ULONG ka = (0x80000000u | dma_phys.LowPart) + off;",
                        "ULONG ka = (0x80000000u | dma_phys.LowPart) + off; (void)ka;")
    ac_c = ac_c.replace("NTSTATUS DriverEntry(", "NTSTATUS Cs5536DriverEntry_Unused(")
    (out_dir / "cs5536ac_host.inc").write_text(ac_c)

    # 3. Extract exact GTK/RSC functions from nt-toolchain/rtl8187b.c for RR10 direct testing
    rtl = (NT / "rtl8187b.c").read_text()
    m = re.search(
        r"(static void wifi_seed_gtk_rsc\(.*?return extracted;\n\})",
        rtl,
        flags=re.DOTALL,
    )
    assert m, "Could not locate wifi_seed_gtk_rsc..wifi_extract_gtk_kde in rtl8187b.c"
    (out_dir / "rtl8187b_gtk_host.inc").write_text(m.group(1) + "\n")


if __name__ == "__main__":
    main()

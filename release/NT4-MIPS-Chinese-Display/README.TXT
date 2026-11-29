NT4 MIPS Chinese Display 0.1
==========================

Validated on English NT4 Workstation MIPS under QEMU Magnum: Unicode and
explicit CP936 rendering, original Notepad Unicode text, reboot persistence,
and removal. Physical 8089B hardware has not been tested with NT4.

Target: English Windows NT Workstation 4.0, MIPS R4000 PE32.
This is a display support package. The Windows interface stays English.
No IME, UI translations, system binary patches, ACP/OEMCP changes, global
font fallback, or automatic GBK detection are included.

Install as Administrator from a command prompt in this directory:
  ZHSETUP install
  (restart Windows)
  ZHSETUP status
  ZHTEST

ZHTEST must show three readable Chinese lines, CP936 roundtrip PASS and
both font faces selected PASS. The English system UI must remain English.
The test also writes %TEMP%\NT4ZH-TEST.TXT. API success is not a substitute
for looking at the actual characters.

Unicode applications can select SimSun or NSimSun and draw with TextOutW.
GBK applications must explicitly decode CP936 to Unicode. Existing ANSI
programs that use the default Western code page will not gain Chinese
support from this package. The included TEST-U.TXT is UTF-16LE with BOM;
TEST-GBK.TXT needs an application that explicitly selects CP936.
On the ISO image these filenames are TEST_U.TXT and TEST_GBK.TXT.
In original NT4 Notepad: open TEST-U.TXT, choose Edit > Set Font, then SimSun.

The original Chinese NT4 SimSun v2.00 TTC failed to load on this English
MIPS system. This package extracts its two faces as standalone SIMSUN.TTF
and NSIMSUN.TTF. All font table bytes are preserved except the required
head.checkSumAdjustment field. Glyphs, hinting and mappings are unchanged.

Removal:
  Close ZHTEST and other applications using these fonts.
  ZHSETUP remove
  If a file is in use, restart Windows and run ZHSETUP remove again.
  Restart once more before checking the removed state.

Changes:
  %WinDir%\Fonts\YLCHS01.TTF  (SimSun v2.00)
  %WinDir%\Fonts\YLCHS02.TTF  (NSimSun v2.00)
  %SystemRoot%\System32\c_936.nls
  HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Fonts:
    "NT4 Chinese Display 0.1 SimSun (TrueType)" = "YLCHS01.TTF"
    "NT4 Chinese Display 0.1 NSimSun (TrueType)" = "YLCHS02.TTF"
  HKLM\SYSTEM\CurrentControlSet\Control\Nls\CodePage:
    "936" = "c_936.nls"
  %WinDir%\NT4ZH01.DAT records which items this installer created.

Identical pre-existing files/mappings are reused and preserved on removal.
Conflicting content is refused. Do not delete the transaction state file.
Only files created by this installer have their CD-ROM read-only flag
cleared. Uninstall first removes all owned mappings, then attempts every
owned file. A cached CP936 table may remain in use until the next restart.
For an interrupted transaction, run remove before install. If a copy was
interrupted or an owned file was modified, remove refuses to delete it.
Inspect the named target and restore the exact original package payload
before retrying remove; do not discard the state file to force installation.
This initial version has no in-place upgrade operation.
If the earlier TTC preview was installed, remove it with its original
ZHSETUP before installing this build. Its state format differs.

Payload provenance and SHA256 values are in MANIFEST.JSON. The Microsoft
font/NLS assets retain their original ownership; this package does not
grant a license to redistribute them. The build scripts are in tools/nt4.

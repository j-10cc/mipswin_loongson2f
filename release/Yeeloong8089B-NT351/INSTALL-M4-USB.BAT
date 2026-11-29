@echo off
echo Installing M4 USB 1.1/2.0 Stack (USB8089.SYS + USBCTL.EXE)...
copy /y M4_USB\USB8089.SYS %SystemRoot%\System32\drivers\USB8089.SYS
copy /y M4_USB\USBCTL.EXE  C:\USBCTL.EXE
regedit /s M4_USB\USB8089.REG
echo.
echo Done! Please also update NT8089B.ELF on partition 1 (adds CS5536 USB header cache),
echo then reboot Windows NT 3.51.
echo After reboot:
echo   C:\USBCTL.EXE status
echo   S: = Onboard Realtek 0bda:0158 SD Card Reader (FAT16 native / FAT32 via usbctl)
echo   U: = External USB Flash Drive #0
echo   V: = External USB Flash Drive #1

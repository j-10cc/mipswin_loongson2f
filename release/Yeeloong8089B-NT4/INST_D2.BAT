@echo off
echo ------------------------------------------------------------------------
echo Installing Yeeloong 8089B NT 4.0 USB 1.1/2.0 Stack (D2: HID + Storage)
echo ------------------------------------------------------------------------
pushd "%~dp0"
copy /b USB\USB8089.SYS %SystemRoot%\System32\drivers\USB8089.SYS
copy /b USB\USBCTL.EXE  %SystemRoot%\System32\USBCTL.EXE
if exist %SystemRoot%\System32\USBMON.OLD del /f /q %SystemRoot%\System32\USBMON.OLD
if exist %SystemRoot%\System32\USBMON.EXE ren %SystemRoot%\System32\USBMON.EXE USBMON.OLD
copy /b USB\USBMON.EXE  %SystemRoot%\System32\USBMON.EXE
start /wait regedit /s USB\USB8089.REG
start %SystemRoot%\System32\USBMON.EXE
popd

echo.
echo [OK] USB8089.SYS + USBCTL.EXE + USBMON.EXE staged!
echo   1. Reboot Windows NT 4.0 if installing USB8089 for the first time.
echo   2. Drive letter mapping:
echo        S:      = Onboard Realtek 0bda:0158 SD Card Reader (resident slot)
echo        U: / V: = External USB Flash Drives (appear on plug-in, vanish on unplug/eject)
echo   3. Verification commands:
echo        usbctl status
echo        usbctl ls u:
echo        usbctl eject u:


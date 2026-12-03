@echo off
echo ------------------------------------------------------------------------
echo Installing Yeeloong 8089B NT 4.0 Base Drivers (D1: Audio + Power/EC)
echo ------------------------------------------------------------------------
pushd "%~dp0"
if exist %SystemRoot%\System32\CS5536AC.OLD del /f /q %SystemRoot%\System32\CS5536AC.OLD
if exist %SystemRoot%\System32\CS5536AC.DLL ren %SystemRoot%\System32\CS5536AC.DLL CS5536AC.OLD
copy /b AUDIO\CS5536AC.SYS %SystemRoot%\System32\drivers\CS5536AC.SYS
copy /b AUDIO\CS5536AC.DLL %SystemRoot%\System32\CS5536AC.DLL
copy /b AUDIO\ACTEST.EXE   %SystemRoot%\System32\ACTEST.EXE
copy /b AUDIO\WAVTEST.EXE  %SystemRoot%\System32\WAVTEST.EXE
copy /b POWER\YLPOWER.SYS  %SystemRoot%\System32\drivers\YLPOWER.SYS
copy /b POWER\ECCTL.EXE    %SystemRoot%\System32\ECCTL.EXE
start /wait regedit /s AUDIO\CS5536AC.REG
start /wait regedit /s POWER\YLPOWER.REG
popd

echo.
echo [OK] Audio (WaveOut + WaveIn + Mixer + GM MIDI) and Power/EC staged!
echo   1. For Wired Ethernet (RTL8139):
echo      Open Control Panel ^> Network ^> Adapters ^> Add ^> Have Disk...
echo      and select the RTL8139 subfolder of this package.
echo   2. Reboot Windows NT 4.0 to activate updated drivers and taskbar volume icon.
echo   3. Verification commands after reboot:
echo        ecctl status
echo        ecctl cache
echo        wavtest
echo        wavtest midi
echo        wavtest loopback
echo        sndvol32
echo        sndrec32


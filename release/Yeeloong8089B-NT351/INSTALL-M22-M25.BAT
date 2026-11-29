@echo off
echo Installing M2.2 Audio (CS5536AC.SYS + CS5536AC.DLL) and M2.5 Power (YLPOWER.SYS + ECCTL.EXE)...
copy /y M2_Audio_CS5536AC\CS5536AC.SYS %SystemRoot%\System32\drivers\CS5536AC.SYS
copy /y M2_Audio_CS5536AC\CS5536AC.DLL %SystemRoot%\System32\CS5536AC.DLL
copy /y M2_Audio_CS5536AC\ACTEST.EXE   C:\ACTEST.EXE
copy /y M2_Audio_CS5536AC\WAVTEST.EXE  C:\WAVTEST.EXE
copy /y M25_Power_KB3310B\YLPOWER.SYS  %SystemRoot%\System32\drivers\YLPOWER.SYS
copy /y M25_Power_KB3310B\ECCTL.EXE    C:\ECCTL.EXE
regedit /s M2_Audio_CS5536AC\CS5536AC.REG
regedit /s M25_Power_KB3310B\YLPOWER.REG
echo.
echo Done! Please also replace NT8089B.ELF on partition 1, then reboot Windows NT.
echo After reboot, test with:
echo   C:\WAVTEST.EXE
echo   C:\ECCTL.EXE status
echo   C:\ECCTL.EXE bright 4
echo   C:\ECCTL.EXE dump f4d0 32
echo   C:\ECCTL.EXE dump f780 32

@echo off
echo ------------------------------------------------------------------------
echo Installing Yeeloong 8089B NT 4.0 Wireless LAN Utility (D3: RTL8187B)
echo ------------------------------------------------------------------------
pushd "%~dp0"
copy /b WIFI\WIFICTL.EXE %SystemRoot%\System32\WIFICTL.EXE
if exist %SystemRoot%\System32\drivers\RTL8187B.SYS copy /b WIFI\RTL8187B.SYS %SystemRoot%\System32\drivers\RTL8187B.SYS
popd

echo.
echo [OK] WIFICTL.EXE staged into %SystemRoot%\System32!
echo   1. Ensure D2 USB stack (INST_D2.BAT) is already installed.
echo   2. Open Control Panel -^> Network -^> Adapters -^> Add -^> Have Disk...
echo      Point to the WIFI folder (e.g. C:\DRVNT4\WIFI) and select:
echo        Realtek RTL8187B 802.11b/g WPA2 Wireless LAN (8089B)
echo   3. Configure TCP/IP (DHCP or Static IP), finish Network Setup, and Reboot.
echo   4. After reboot, connect to WPA2-PSK / WEP / Open Wi-Fi in Command Prompt:
echo        wifictl status
echo        wifictl scan
echo        wifictl connect YourSSID YourPassphrase
echo        wifictl save


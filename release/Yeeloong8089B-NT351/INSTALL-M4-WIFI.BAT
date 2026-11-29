@echo off
echo Installing M4.3 Onboard Realtek RTL8187B USB Wi-Fi Stack...
copy /y M4_USB\USB8089.SYS %SystemRoot%\System32\drivers\USB8089.SYS
copy /y M4_USB\USBCTL.EXE  C:\USBCTL.EXE
regedit /s M4_USB\USB8089.REG
if not exist C:\WIFI mkdir C:\WIFI
copy /y M4_WiFi_RTL8187B\RTL8187B.SYS %SystemRoot%\System32\drivers\RTL8187B.SYS
copy /y M4_WiFi_RTL8187B\OEMNADWL.INF %SystemRoot%\System32\OEMNADWL.INF
copy /y M4_WiFi_RTL8187B\RTL8187B.SYS C:\WIFI\RTL8187B.SYS
copy /y M4_WiFi_RTL8187B\OEMSETUP.INF C:\WIFI\OEMSETUP.INF
copy /y M4_WiFi_RTL8187B\WIFICTL.EXE  C:\WIFICTL.EXE
echo.
echo Files copied! Next steps to bind TCP/IP (if installing for the first time):
echo   1. Open Control Panel -^> Network -^> Add Adapter
echo   2. Select "Realtek RTL8187B Wireless LAN (8089B)" (or "<Other>" -^> C:\WIFI)
echo   3. Choose DHCP or static IP, click OK, and reboot Windows NT 3.51.
echo.
echo After reboot, manage Wi-Fi from Command Prompt:
echo   C:\WIFICTL.EXE status
echo   C:\WIFICTL.EXE scan
echo   C:\WIFICTL.EXE connect <SSID> <WPA2_Passphrase>
echo   C:\WIFICTL.EXE save

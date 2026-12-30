// Wi-Fi for the DeskMascot (optional). Copy this file to arduino_secrets.h in the sketch's folder
// (Arduino IDE: the "..." menu at the top right of the tabs, New Tab, arduino_secrets.h) and fill it in.
// The UNO R4 WiFi can't use Wi-Fi and Bluetooth at the same time:
//   USE_WIFI 1  - joins this network; ClaudeVoice reaches it without the cable; the phone page can't connect.
//   USE_WIFI 0  - Bluetooth: the phone page (chat, code, reset) works; ClaudeVoice needs the USB cable.
//
// Works with: a phone or laptop hotspot (set to 2.4 GHz), home Wi-Fi (WPA2 with a password).
// Doesn't work with: networks that need a username as well (WPA2-Enterprise, eduroam) or a login web page.
#define USE_WIFI 1
#define WIFI_NAME ""
#define WIFI_PASS ""

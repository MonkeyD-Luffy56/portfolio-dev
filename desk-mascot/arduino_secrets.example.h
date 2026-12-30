// Wi-Fi for the DeskMascot (optional). Copy this file to arduino_secrets.h in the sketch's folder
// (Arduino IDE: the "..." menu at the top right of the tabs, New Tab, arduino_secrets.h) and fill it in.
// With a name set, the board joins this network instead of using Bluetooth (the UNO R4 WiFi can't do both),
// and ClaudeVoice finds it by Wi-Fi (see the README). Leave the name empty, or delete the file, for Bluetooth.
//
// Works with: a phone or laptop hotspot, home Wi-Fi (WPA2 with a password).
// Doesn't work with: networks that need a username as well (WPA2-Enterprise, eduroam) or a login web page.
#define WIFI_NAME ""
#define WIFI_PASS ""

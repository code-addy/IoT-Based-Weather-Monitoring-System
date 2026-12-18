// ====================================================================
// secrets.h - Your private Wi-Fi credentials (gitignored; see secrets.h.example)
// ====================================================================
// Instructions:
// 1. Copy this file and rename it to 'secrets.h' in the same folder.
// 2. Replace "YOUR_WIFI_SSID_HERE" and "YOUR_WIFI_PASSWORD_HERE" with your
//    2.4 GHz Wi-Fi network credentials (router or smartphone hotspot).
// 3. Change the fallback access-point password (8+ characters).
// 4. NEVER commit your real secrets.h file (it is listed in .gitignore).
//
// How the board uses these:
// - Station mode (normal): the board joins SECRET_SSID. Open the IP address
//   printed on the Serial Monitor from any device on the same network.
// - Fallback access point: if the router cannot be joined within ~20 s at
//   boot, the board creates its own network SECRET_AP_SSID. Join it and open
//   http://192.168.4.1 (the exact IP is printed on the Serial Monitor).
//   Reboot the board to try the router again.
// ====================================================================

#ifndef SECRETS_H
#define SECRETS_H


// Fallback access point created by the board (WPA2 password: 8-63 characters)
const char SECRET_AP_SSID[] = "Weather Monitoring System";
const char SECRET_AP_PASS[] = "123123123";

#endif // SECRETS_H

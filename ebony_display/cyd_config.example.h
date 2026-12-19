// CYD ebony display configuration template.
//
// Copy this file to cyd_config.h and set ebony's Wi-Fi password (from ebony's ebony_config.h).
// cyd_config.h is not committed (.gitignore), so the password stays private.
#pragma once

#define EBONY_WIFI_SSID     "ccs32ebony"
#define EBONY_WIFI_PASSWORD ""            // at least 8 characters, same as ebony's WIFI_AP_PASSWORD
#define EBONY_HOST          "192.168.4.1"
#define EBONY_PORT          80
#define EBONY_WS_PATH       "/ws"

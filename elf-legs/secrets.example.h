// WiFi credentials and the main board's MAC, template.
// Copy this file to secrets.h (same folder) and fill it in.
// secrets.h is in .gitignore, so your real password never gets committed.
// The ESP32 only supports 2.4 GHz networks.

// Same network as the main board (elf/secrets.h). The legs board only joins it to land on the
// router's WiFi channel, which ESP-NOW needs. It sends nothing over WiFi itself.
#define WIFI_SSID     "your-network-name"
#define WIFI_PASSWORD "your-wifi-password"

// MAC address of the main board, printed at its boot as "ESP-NOW: this board's MAC ...".
// Frames from any other sender are ignored.
#define MAIN_MAC {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF}

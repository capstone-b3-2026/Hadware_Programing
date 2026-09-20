#pragma once

// Pastikan hanya satu role yang dipilih melalui platformio.ini.
#if (defined(NODE_ROLE_TRACKER) + defined(NODE_ROLE_RELAY) + defined(NODE_ROLE_BASE)) != 1
#error "Role node belum dipilih"
#endif

#if defined(NODE_ROLE_TRACKER) && !defined(NODE_ID)
#error "Tracker wajib memiliki NODE_ID"
#endif

#if defined(NODE_ROLE_RELAY) && !defined(RELAY_ID)
#error "Relay wajib memiliki RELAY_ID"
#endif

// Kedua ESP32 wajib memakai konfigurasi radio yang sama. Frekuensi ini harus
// sesuai dengan tipe modul LoRa dan aturan frekuensi di lokasi penggunaan.
#define LORA_FREQUENCY_HZ 923000000L
#define LORA_SYNC_WORD 0x34
#define LORA_SPREADING_FACTOR 7
#define LORA_SIGNAL_BANDWIDTH 125000L
#define LORA_CODING_RATE_DENOMINATOR 5
#define LORA_PREAMBLE_LENGTH 8
#define LORA_TX_POWER_DBM 17

// Sambungan LoRa SX1276/SX1278 ke ESP32 Dev Module (VSPI).
#define LORA_SCK_PIN 18
#define LORA_MISO_PIN 19
#define LORA_MOSI_PIN 23
#define LORA_SS_PIN 5
#define LORA_RST_PIN 14
#define LORA_DIO0_PIN 26

// GPS hanya dipakai oleh node tracker. GPS TX masuk ke ESP32 RX2.
#define GPS_RX_PIN 16
#define GPS_TX_PIN 17
#define GPS_BAUD_RATE 9600
#define GPS_MAX_FIX_AGE_MS 10000UL

#define LORA_SEND_INTERVAL_MS 5000UL
#define LORA_ACK_TIMEOUT_MS 6000UL
#define LORA_TIMING_REPORT_DELAY_MS 30UL

// Relay menunggu ACK langsung dari base sebelum meneruskan paket.
#define RELAY_FORWARD_DELAY_MS 600UL
#define RELAY_ACK_FORWARD_DELAY_MS 30UL
#define RELAY_CACHE_TTL_MS 30000UL
#define RELAY_CACHE_SIZE 8

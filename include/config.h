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

// Modul LoRa EBYTE E220-900T22D (chip LLCC68/SX1262), komunikasi UART transparan
// (bukan SPI). Ketiga node wajib memakai kanal dan pengaturan yang sama.
// LORA_CHANNEL menentukan frekuensi aktual; cek nilai yang tercetak di Serial
// Monitor saat boot dan sesuaikan dengan aturan pita frekuensi di lokasi pemakaian.
#define LORA_CHANNEL 70
#define LORA_ADDRESS_HIGH 0x00
#define LORA_ADDRESS_LOW 0x00
#define LORA_TX_POWER POWER_17
#define LORA_UART_BAUD_RATE UART_BPS_RATE_9600

// Sambungan UART modul E220 ke ESP32 Dev Module. Dipetakan ke UART1 lewat GPIO
// matrix ESP32 sehingga bisa memakai pin GPIO apa saja (bukan pin UART1 default).
// Board pendaki dan board base/relay adalah board fisik yang berbeda dengan
// susunan pin berbeda, jadi nomor GPIO LoRa-nya juga berbeda (lihat README).
#if defined(NODE_ROLE_TRACKER)
// Board pendaki: LoRa dipasang di sisi kanan board (label D35/D32/D34/D25/D33).
#define LORA_TX_PIN 32   // ESP32 TX -> pin RXD modul E220
#define LORA_RX_PIN 35   // ESP32 RX <- pin TXD modul E220 (input-only, cukup untuk RX)
#define LORA_AUX_PIN 34  // input-only, cukup untuk pin status
#define LORA_M0_PIN 25
#define LORA_M1_PIN 33
#else
// Board base/relay: LoRa dipasang di kolom yang sejajar dengan 3V3
// (label D16/D17/D5/D18/D19 - board ini tidak memakai label RX2/TX2).
#define LORA_TX_PIN 5    // ESP32 TX (label D5) -> pin RXD modul E220
#define LORA_RX_PIN 18   // ESP32 RX (label D18) <- pin TXD modul E220
#define LORA_AUX_PIN 19
#define LORA_M0_PIN 16
#define LORA_M1_PIN 17
#endif

// Waktu tunggu setelah byte pertama tiba di UART agar seluruh paket selesai
// diterima sebelum dibaca. Perlu diuji ulang bila LORA_CHANNEL/air data rate diganti.
#define LORA_RECEIVE_SETTLE_MS 100UL

// GPS hanya dipakai oleh node tracker (board pendaki), lewat UART2 bawaan ESP32
// (label silkscreen "RX2"/"TX2" di kebanyakan board). GPS_TX_PIN opsional/jarang
// dipakai dan boleh dibiarkan tidak disambung kabel.
#define GPS_RX_PIN 16
#define GPS_TX_PIN 17
#define GPS_BAUD_RATE 9600
#define GPS_MAX_FIX_AGE_MS 10000UL

// Layar OLED I2C (mis. SSD1306 128x64) hanya dipakai oleh node tracker (board
// pendaki). Dipetakan ke pin bebas (bukan default GPIO21/22).
#define OLED_SDA_PIN 22
#define OLED_SCL_PIN 23
#define OLED_I2C_ADDRESS 0x3C
#define OLED_SCREEN_WIDTH 128
#define OLED_SCREEN_HEIGHT 64

#define LORA_SEND_INTERVAL_MS 5000UL
#define LORA_ACK_TIMEOUT_MS 6000UL
#define LORA_TIMING_REPORT_DELAY_MS 30UL

// Relay menunggu ACK langsung dari base sebelum meneruskan paket. Nilai ini
// mungkin perlu diperbesar karena UART+LoRa E220 lebih lambat dari SPI SX127x lama.
#define RELAY_FORWARD_DELAY_MS 600UL
#define RELAY_ACK_FORWARD_DELAY_MS 30UL
#define RELAY_CACHE_TTL_MS 30000UL
#define RELAY_CACHE_SIZE 8

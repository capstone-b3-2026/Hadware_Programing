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
#define LORA_UART_BAUD_RATE UART_BPS_RATE_9600
// Daya pancar (POWER_22 = 22 dBm, maksimum modul ini) di-hardcode langsung di
// initializeLoRa() masing-masing file .cpp, bukan lewat macro di sini - semua
// varian yang aktif (pendaki_optimized/base_optimized/pendaki_real/base_real/
// relay) sekarang sama-sama pakai daya maksimum.

// Sambungan UART modul E220 ke ESP32 Dev Module. Dipetakan ke UART1 lewat GPIO
// matrix ESP32 sehingga bisa memakai pin GPIO apa saja (bukan pin UART1 default).
// Board pendaki dan board base/relay adalah board fisik yang berbeda dengan
// susunan pin berbeda, jadi nomor GPIO LoRa-nya juga berbeda (lihat README).
#if defined(NODE_ROLE_TRACKER)
// Board pendaki: LoRa dipasang di sisi kanan board (label D32/D34/D35/D33/D25).
// D34/D35 sengaja dipakai untuk TXD/AUX (keduanya cuma perlu jadi input) karena
// GPIO34/35 di ESP32 memang input-only - tidak bisa dipakai untuk M0/M1 yang
// wajib bisa di-drive sebagai output oleh firmware.
#define LORA_TX_PIN 32   // ESP32 TX (label D32) -> pin RXD modul E220
#define LORA_RX_PIN 34   // ESP32 RX (label D34, input-only) <- pin TXD modul E220
#define LORA_AUX_PIN 35  // label D35, input-only
#define LORA_M0_PIN 33   // label D33
#define LORA_M1_PIN 25   // label D25
#else
// Board base/relay: LoRa dipasang di kolom yang sejajar dengan 3V3
// (label D16/D17/D5/D18/D19 - board ini tidak memakai label RX2/TX2).
#define LORA_TX_PIN 5    // ESP32 TX (label D5) -> pin RXD modul E220
#define LORA_RX_PIN 18   // ESP32 RX (label D18) <- pin TXD modul E220
#define LORA_AUX_PIN 19
#define LORA_M0_PIN 16
#define LORA_M1_PIN 17
#endif

// Batas waktu tunggu byte SISA satu paket setelah byte pertamanya terdeteksi
// di UART (bukan delay tetap) - lihat receiveBinaryPacket() di pendaki_optimized.cpp/
// base_optimized.cpp/pendaki_real.cpp/base_real.cpp/relay.cpp. Perlu diuji
// ulang bila LORA_CHANNEL/air data rate diganti.
#define LORA_RECEIVE_SETTLE_MS 100UL

// Jeda MINIMAL yang sengaja diberi pendaki setelah tiap pengiriman, sebelum
// mengirim paket berikutnya (lihat transmitGpsData() di pendaki_optimized.cpp,
// dipakai mode fire-and-forget saja). Kirim benar-benar tanpa jeda (0) membuat modul
// E220 tidak sempat menaruh byte RSSI dengan benar di penerima (RSSI jadi
// nilai sampah, lihat README bagian "Mode kirim"). Mulai dari nilai ini dan
// turunkan sedikit-sedikit sambil pantau kolom RSSI di CSV/peta - begitu
// RSSI mulai tidak masuk akal lagi (mis. di luar -30 s/d -130 dBm), naikkan
// lagi ke nilai terakhir yang masih valid. Itulah kecepatan kirim maksimum
// yang realistis (RSSI tetap terpercaya), beda dari LORA_RECEIVE_SETTLE_MS
// yang mengatur sisi baca di base/relay.
#define LORA_MIN_SEND_GAP_MS 300UL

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

// --- Relay ---
// Relay menunggu ACK langsung dari base sebelum meneruskan paket.
// relay.cpp (versi sederhana, untuk uji bersama _optimized) memakai nilai tetap:
#define RELAY_FORWARD_DELAY_MS 600UL
#define RELAY_ACK_FORWARD_DELAY_MS 30UL
#define RELAY_CACHE_TTL_MS 30000UL
#define RELAY_CACHE_SIZE 8

// --- Hanya relay_optimized.cpp ---
// Tidak ada macro sendiri: relay_optimized memakai LORA_MIN_SEND_GAP_MS (di atas)
// sebagai jeda sebelum meneruskan paket, sama seperti pendaki_optimized menjaga
// jeda antar-kirim. Salinan relay yang menyusul paket asli terlalu rapat membuat
// byte RSSI di base rusak. Cache dedup memakai RELAY_CACHE_TTL_MS / RELAY_CACHE_SIZE.

// --- Hanya relay_real.cpp ---
// Waktu forward = RELAY_FORWARD_DELAY_MS + acak 0..RELAY_FORWARD_JITTER_MS, supaya
// dua relay yang mendengar paket yang sama tidak memancar bersamaan dan saling
// menabrak. Ulangan ACK relay juga diacak 0..RELAY_ACK_JITTER_MS dengan alasan sama.
// Cache dedup harus muat semua paket yang masih "hidup": (jumlah pendaki) x
// (TTL / interval kirim). 32 entri x 15 dtk cukup untuk ~10 pendaki di interval
// 5 dtk; kalau penuh, entri yang sudah selesai diusir lebih dulu.
#define RELAY_FORWARD_JITTER_MS 400UL
#define RELAY_ACK_JITTER_MS 150UL
#define RELAY_REAL_CACHE_TTL_MS 15000UL
#define RELAY_REAL_CACHE_SIZE 32

// --- Dipakai HANYA oleh varian "_real" (pendaki_real.cpp/base_real.cpp) dan relay ---
// Mode fire-and-forget (pendaki_optimized.cpp/base_optimized.cpp) sengaja
// tidak memakai nilai-nilai ini karena tidak ada ACK/interval tetap sama
// sekali di mode itu. Lihat MODE_OPTIMIZED_VS_REAL.md bagian "Logika mode real".
#define LORA_SEND_INTERVAL_MS 5000UL      // jarak antar-pengiriman GPS pendaki (rata-rata)
#define LORA_SEND_JITTER_PERCENT 20UL     // interval diacak +-20% supaya beberapa pendaki tidak selalu bertabrakan
#define LORA_ACK_TIMEOUT_MS 4500UL        // batas tunggu ACK; kasus terburuk 2 relay ~3,6 dtk (estimasi, cek RTT di lapangan)
#define LORA_RETRY_MIN_MS 1500UL          // jeda coba-ulang cepat setelah ACK tidak datang
#define LORA_RETRY_MAX_MS 3500UL
#define LORA_FAST_RETRY_COUNT 2           // berapa kali coba ulang cepat berturut-turut sebelum kembali ke interval normal (hemat baterai kalau memang di luar jangkauan)
#define LORA_TIMING_REPORT_DELAY_MS 30UL  // jeda kecil sebelum kirim laporan RTT
// Listen Before Talk: modul mendengar kanal dulu sebelum memancar. Mengurangi
// tabrakan antar pendaki/relay/ACK. Belum diuji di hardware - kalau kirim jadi
// aneh/lambat saat uji lapangan, set ke 0.
#define LORA_ENABLE_LBT 1

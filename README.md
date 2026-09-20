# ESP32 LoRa GPS dengan Base dan Relay Otomatis

Workspace PlatformIO ini menyediakan tiga firmware:

- **pendaki**: ESP32 + GPS + LoRa, Node ID 1;
- **base**: ESP32 + LoRa, menerima dan mencatat telemetri;
- **relay**: ESP32 + LoRa, Relay ID 101, untuk memperpanjang jangkauan.

Saat ini, jika baru tersedia dua ESP32, gunakan firmware **pendaki** dan **base**. Firmware **relay** sudah disiapkan untuk ESP32 ketiga nanti.

## Cara kerja pemilihan jalur

1. Pendaki mengirim data GPS secara normal.
2. Jika base menerima langsung, base segera mengirim ACK.
3. Relay mendengar paket yang sama tetapi menunggu 600 ms.
4. Jika relay mendengar ACK base, relay membatalkan forwarding.
5. Jika ACK tidak terdengar, relay meneruskan paket ke base.
6. ACK dan laporan RTT dikembalikan melalui jalur relay.

Pemilihan langsung/relay berlangsung otomatis dan tidak memerlukan tombol atau pengaturan pada pendaki. Paket menyimpan daftar Relay ID yang dilalui. Implementasi mendukung jalur berantai hingga empat relay.

## Wiring LoRa pada pendaki, relay, dan base

Konfigurasi ditujukan untuk ESP32 Dev Module/DevKit dan LoRa SX1276/SX1278.

| Pin LoRa | ESP32 | Fungsi |
|---|---:|---|
| VCC / 3.3V | 3V3 | Catu daya 3.3 V |
| GND | GND | Ground bersama |
| SCK | GPIO 18 | SPI clock |
| MISO | GPIO 19 | LoRa ke ESP32 |
| MOSI | GPIO 23 | ESP32 ke LoRa |
| NSS / CS | GPIO 5 | SPI chip select |
| RST / RESET | GPIO 14 | Reset LoRa |
| DIO0 / G0 | GPIO 26 | Interrupt paket |

Jangan memberi LoRa tegangan 5 V. Gunakan catu 3.3 V yang stabil, satukan GND, dan pasang antena yang sesuai sebelum menyalakan pemancar.

## Wiring GPS pada node pendaki

| Pin GPS | ESP32 pendaki | Keterangan |
|---|---:|---|
| TX | GPIO 16 / RX2 | Data GPS ke ESP32 |
| RX | GPIO 17 / TX2 | Opsional |
| GND | GND | Ground bersama |
| VCC | Sesuai spesifikasi GPS | Periksa label modul |

ESP32 tidak tahan sinyal logika 5 V. GPS dikonfigurasi pada 9600 baud. Pengambilan posisi pertama sebaiknya dilakukan di area terbuka.

## Konfigurasi radio

Nilai radio berada di `include/config.h` dan wajib sama pada semua node:

- frekuensi 923 MHz;
- spreading factor 7;
- bandwidth 125 kHz;
- coding rate 4/5;
- sync word `0x34`;
- daya pancar 17 dBm.

Sesuaikan `LORA_FREQUENCY_HZ` dengan band yang tertulis pada modul dan aturan yang berlaku di lokasi penggunaan.

## Build

Build semua firmware:

```text
pio run
```

Build satu peran:

```text
pio run -e pendaki
pio run -e relay
pio run -e base
```

## Flash perangkat

Untuk dua ESP32 yang tersedia sekarang:

1. ESP32 dengan GPS: **Project Tasks > pendaki > Upload**.
2. ESP32 base station: **Project Tasks > base > Upload**.

Ketika ESP32 ketiga tersedia:

3. ESP32 relay: **Project Tasks > relay > Upload**.

Perintah terminal alternatif:

```text
pio run -e pendaki --target upload
pio run -e base --target upload
pio run -e relay --target upload
```

## Tampilan real-time di base

Hubungkan base melalui USB, tekan `Ctrl+Shift+P`, lalu pilih:

```text
Tasks: Run Task > Open Base Live Monitor
```

Contoh penerimaan langsung:

```text
========== Pendaki A [ID 1] | PAKET #12 ==========
Jalur            : LANGSUNG (0 relay)
RSSI             : -72 dBm
SNR              : 8.50 dB
```

Contoh melalui relay:

```text
========== Pendaki A [ID 1] | PAKET #13 ==========
Jalur            : R101 (1 relay)
RSSI             : -84 dBm
SNR              : 5.25 dB
```

Base juga menampilkan koordinat, tautan Google Maps, waktu GPS, ketinggian, kecepatan, satelit, HDOP, packet loss, RTT, dan estimasi waktu satu arah.

## Menyimpan data CSV

Tutup Serial Monitor terlebih dahulu, kemudian jalankan:

```text
Tasks: Run Task > Start LoRa CSV Logger
```

Logger menampilkan ringkasan `LIVE` sekaligus menyimpan satu baris per paket ke folder `data`. File bernama seperti `lora_log_20260920_153000.csv`.

Kolom CSV mencakup:

- Node ID dan nama pendaki;
- jalur `LANGSUNG` atau daftar relay seperti `R101>R102`;
- jumlah hop relay;
- waktu PC dan GPS;
- koordinat, ketinggian, kecepatan, satelit, dan HDOP;
- RSSI, SNR, packet loss, RTT, dan estimasi waktu satu arah.

Serial Monitor dan CSV Logger tidak boleh dijalankan bersamaan karena satu port COM hanya dapat dibuka oleh satu program.

## Catatan pengukuran waktu

Jam `millis()` antar-ESP32 tidak tersinkronisasi. Tracker menghitung round-trip time dari pengiriman data sampai ACK diterima, lalu mengirim hasilnya ke base. Waktu satu arah ditampilkan sebagai perkiraan `RTT / 2`.

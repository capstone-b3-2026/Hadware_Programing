# ESP32 LoRa GPS dengan Base dan Relay Otomatis

Workspace PlatformIO ini menyediakan tiga firmware:

- **pendaki**: ESP32 + GPS + LoRa + layar OLED kecil, Node ID 1;
- **base**: ESP32 + LoRa, menerima dan mencatat telemetri;
- **relay**: ESP32 + LoRa, Relay ID 101, untuk memperpanjang jangkauan.

Modul LoRa yang dipakai: **EBYTE E220-900T22D** (UART, chip LLCC68/SX1262) — lihat bagian wiring di bawah untuk detail pin.

Saat ini, jika baru tersedia dua ESP32, gunakan firmware **pendaki** dan **base**. Firmware **relay** sudah disiapkan untuk ESP32 ketiga nanti.

## Cara menjalankan semuanya (ringkasan cepat)

Urutan lengkap dari nol sampai peta live jalan. Detail tiap langkah ada di section masing-masing lebih bawah.

### 1. Sambungkan hardware
Kabel-kabel modul LoRa/GPS/OLED ke tiap ESP32 sesuai tabel di bagian **"Wiring LoRa dan sensor pada ESP32"** di bawah. Board pendaki dan board base adalah dua board fisik berbeda dengan pin berbeda — jangan tertukar tabelnya.

- **Pendaki**: bisa dinyalakan lepas (baterai/power bank), tidak perlu tersambung ke PC.
- **Base**: harus tersambung ke PC lewat USB (untuk membaca data & menjalankan peta live).

### 2. Siapkan tool di PC (sekali saja)
- Install [PlatformIO](https://platformio.org/) (lewat ekstensi VS Code atau CLI).
- Install pyserial untuk Python yang akan dipakai menjalankan `serial_logger.py`:
  ```
  python -m pip install -r tools/requirements.txt
  ```
  (Kalau muncul error "PySerial belum terpasang" nanti, ulangi langkah ini menggunakan `python` yang sama persis dengan yang dipakai menjalankan script.)

### 3. Build & flash firmware (sekali per board, ulangi hanya kalau kode firmware berubah)
```
pio run -e pendaki --target upload --upload-port COMx   # ganti COMx sesuai port ESP32 pendaki
pio run -e base --target upload --upload-port COMy      # ganti COMy sesuai port ESP32 base
```
Cek port yang aktif dengan `pio device list` kalau belum tahu nomor COM-nya. Kalau proses upload berhenti dengan pesan "Wrong boot mode" / gagal connect, tahan tombol **BOOT** di board itu (dan tap **EN/RESET** sekali sambil masih ditahan) baru ulangi perintah upload-nya — lihat bagian **Flash perangkat** di bawah untuk detail.

### 4. Jalankan CSV Logger + peta live (ulangi tiap kali mau memantau)
Sambungkan board **base** ke PC, lalu di terminal:
```
python tools/serial_logger.py --port COMy
```
Terminal akan mencetak alamat seperti `Peta live: http://127.0.0.1:8765/`. Buka alamat itu di browser mana saja — otomatis update sendiri, tidak perlu pilih file apa pun. Data juga otomatis tersimpan sebagai CSV di folder `data/`.

Berhenti dengan `Ctrl+C` di terminal itu. Jangan jalankan Serial Monitor lain ke port yang sama secara bersamaan (satu port COM cuma bisa dipakai satu program).

### 5. (Opsional) Lihat log mentah tanpa CSV/peta
Kalau cuma mau lihat log teks biasa tanpa CSV atau peta, pakai Serial Monitor biasa — lihat bagian **Tampilan real-time di base** di bawah.

## Cara kerja pemilihan jalur

1. Pendaki mengirim data GPS secara normal.
2. Jika base menerima langsung, base segera mengirim ACK.
3. Relay mendengar paket yang sama tetapi menunggu 600 ms.
4. Jika relay mendengar ACK base, relay membatalkan forwarding.
5. Jika ACK tidak terdengar, relay meneruskan paket ke base.
6. ACK dan laporan RTT dikembalikan melalui jalur relay.

Pemilihan langsung/relay berlangsung otomatis dan tidak memerlukan tombol atau pengaturan pada pendaki. Paket menyimpan daftar Relay ID yang dilalui. Implementasi mendukung jalur berantai hingga empat relay.

## Wiring LoRa dan sensor pada ESP32

Modul LoRa yang dipakai adalah **EBYTE E220-900T22D** (chip LLCC68/SX1262), komunikasi **UART** (bukan SPI), dengan 2 pin mode (M0, M1) dan 1 pin status (AUX).

**Board pendaki dan board base/relay adalah dua board fisik yang berbeda** (silkscreen/susunan pin beda), jadi pin LoRa-nya juga sengaja dibuat berbeda di `include/config.h` supaya masing-masing cocok dengan kolom yang sejajar 3V3/muat di satu sisi board itu. Firmware `platformio.ini` sudah otomatis memilih set pin yang benar sesuai role (`pendaki` vs `base`/`relay`) — tidak perlu diubah manual, cukup pastikan wiring fisiknya mengikuti tabel di section board masing-masing di bawah.

Firmware mengatur M0/M1/AUX otomatis lewat library `EByte_LoRa_E220_Series_Library` — tidak perlu jumper/saklar manual.

### LoRa tetap butuh VCC dan GND sendiri walau ESP32 sudah tersambung USB-C?

Ya, wajib tetap disambung. Kabel USB-C hanya memberi daya ke board ESP32 itu sendiri; tegangan itu baru tersedia keluar lewat pin **3V3**. Modul E220 adalah chip terpisah yang **tidak** ikut mendapat daya otomatis hanya karena ESP32 menyala — 3V3 dan GND ESP32 harus tetap dikabel manual ke VCC dan GND modul, kalau tidak firmware akan terus mencetak "GAGAL: modul LoRa tidak merespons".

### Board pendaki (yang punya label RX2/TX2/RX0/TX0 — dua sisi dipakai)

Board ini dipakai untuk node pendaki (tracker), dan boleh memakai **kedua sisi** karena butuh paling banyak pin (LoRa + GPS + OLED). Sisi kiri board (label): `3V3, GND, D15, D2, D4, RX2, TX2, D5, D18, D19, D21, RX0, TX0, D22, D23`. Sisi kanan (label): `VIN, GND, D13, D12, D14, D27, D26, D25, D33, D32, D35, D34, VN, VP, EN`.

**LoRa (sisi kanan board pendaki):**

| Pin modul E220 | Label di board pendaki | = GPIO |
|---|---|---|
| VCC | 3V3 (sisi kiri) | — |
| GND | GND (sisi mana saja) | — |
| TXD | **D35** | GPIO35 |
| RXD | **D32** | GPIO32 |
| AUX | **D34** | GPIO34 |
| M0 | **D25** | GPIO25 |
| M1 | **D33** | GPIO33 |

**GPS (sisi kiri board pendaki, pakai UART2 bawaan):**

| Pin GPS | Label di board pendaki | Penjelasan |
|---|---|---|
| TX | **RX2** (= GPIO16) | GPS → ESP32. **Wajib disambung.** |
| RX | **TX2** (= GPIO17) | ESP32 → GPS. **Opsional, boleh tidak disambung** — firmware tidak pernah kirim apa pun ke GPS. |
| GND | GND | Satu jalur ground. |
| VCC | sesuai spesifikasi modul | Cek label modul: 3.3 V atau 5 V. |

ESP32 tidak tahan sinyal 5 V. Jika GPS berkomunikasi di level 5 V, pasang level shifter pada jalur TX GPS sebelum masuk ke pin RX2.

**Layar OLED I2C (sisi kiri board pendaki):**

| Pin layar | Label di board pendaki | = GPIO |
|---|---|---|
| GND | GND | — |
| VDD/VCC | 3V3 | — |
| SDA | **D22** | GPIO22 |
| SCL | **D23** | GPIO23 |

Layar menampilkan nomor paket terkirim, koordinat/status GPS, satelit+HDOP, dan hasil ACK terakhir (RTT, RSSI, jalur). Alamat I2C default `0x3C` (`OLED_I2C_ADDRESS` di `config.h`, coba `0x3D` kalau tidak menyala). Bersifat aksesori — kalau tidak terdeteksi, firmware tetap jalan tanpa layar.

### Board base (hanya satu sisi, sejajar 3V3)

Board ini dipakai untuk node base, dan **hanya memakai satu kolom pin yang sama dengan 3V3** (base cuma butuh LoRa, tidak butuh GPS/layar, jadi cukup satu sisi). Di kolom ini nomor GPIO-nya **beda dari board pendaki** — board base bukan board yang sama fisiknya.

| Pin modul E220 | Label di kolom 3V3 | = GPIO |
|---|---|---|
| VCC | 3V3 (paling atas) | — |
| GND | GND (di kolom yang sama) | — |
| TXD | **D18** | GPIO18 |
| RXD | **D5** | GPIO5 |
| AUX | **D19** | GPIO19 |
| M0 | **D16** | GPIO16 |
| M1 | **D17** | GPIO17 |

Board ini beda fisik dari board pendaki, jadi GPIO LoRa-nya juga beda (18/5/19/16/17 di sini, vs 35/32/34/25/33 di board pendaki) — firmware `base` di `platformio.ini` sudah otomatis memakai set pin yang benar untuk board ini. Node base disambungkan ke PC lewat USB untuk Serial Monitor/CSV Logger.

### Node relay (ESP32 + LoRa)

Firmware `relay` memakai set pin GPIO yang sama dengan `base` (TXD→D18, RXD→D5, AUX→D19, M0→D16, M1→D17 di kolom sejajar 3V3), dengan asumsi board relay nanti sejenis dengan board base. Kalau ternyata board relay fisiknya beda (mis. sama seperti board pendaki, yang labelnya RX2/TX2), pin di `include/config.h` bagian `#else` (blok base/relay) perlu disesuaikan lagi. Relay tidak butuh GPS, layar, maupun koneksi USB permanen setelah firmware ter-upload — cukup catu daya (baterai/power bank) dan antena LoRa.

## Konfigurasi radio

Nilai radio berada di `include/config.h` dan wajib sama pada semua node:

- kanal `LORA_CHANNEL` (menentukan frekuensi aktual — nilai sebenarnya tercetak di Serial Monitor saat boot, mis. `868.125MHz`, sesuaikan sampai jatuh di pita frekuensi yang diizinkan di lokasi pemakaian, mis. 920-925 MHz untuk Indonesia);
- baud UART ke modul: 9600 bps;
- air data rate: 2.4 kbps (`AIR_DATA_RATE_010_24`, prioritas jangkauan di atas kecepatan);
- daya pancar 17 dBm (`POWER_17`, opsi lain 22/13/10 dBm).

Sesuaikan `LORA_CHANNEL` dan `LORA_TX_POWER` di `include/config.h` dengan aturan pita frekuensi dan daya pancar yang berlaku di lokasi penggunaan.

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
```

Contoh melalui relay:

```text
========== Pendaki A [ID 1] | PAKET #13 ==========
Jalur            : R101 (1 relay)
RSSI             : -84 dBm
```

Catatan: modul E220 (LLCC68/SX1262) hanya mengeluarkan nilai RSSI, tidak ada SNR seperti modul SX127x lama.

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
- RSSI, packet loss, RTT, dan estimasi waktu satu arah;
- `inter_arrival_ms`: jarak waktu antar-paket yang sampai di base (selisih `base_received_uptime_ms` dengan paket sebelumnya dari node yang sama). Ini dihitung murni dari jam base sendiri, **tidak butuh RTT/ACK**, jadi cocok untuk mengukur throughput riil LoRa (mis. saat menguji kirim tanpa jeda).

Serial Monitor dan CSV Logger tidak boleh dijalankan bersamaan karena satu port COM hanya dapat dibuka oleh satu program.

## Peta live sederhana

`serial_logger.py` sekaligus menjalankan web server lokal kecil (bawaan Python, tanpa dependensi tambahan) yang menyajikan halaman peta `tools/map_viewer.html` dan endpoint `/data.json` berisi seluruh riwayat paket yang sudah diterima.

Cara pakai:

1. Jalankan **CSV Logger** seperti biasa (`Tasks: Run Task > Start LoRa CSV Logger`, atau `python tools/serial_logger.py`).
2. Begitu jalan, terminal akan mencetak alamat seperti `Peta live: http://127.0.0.1:8765/`.
3. Buka alamat itu di browser mana saja (tidak perlu Chrome/Edge khusus, tidak perlu pilih file apa pun) — halaman otomatis memuat ulang data setiap 2 detik selama `serial_logger.py` masih berjalan.
4. Peta menampilkan jejak jalur tiap pendaki (garis + titik warna berbeda per node), dan sidebar kanan menampilkan info paket terakhir (RSSI, satelit, jalur, waktu) per node. Klik marker atau kartu di sidebar untuk zoom ke titik terakhir node itu.

Status di pojok kanan atas halaman menunjukkan apakah koneksi ke `serial_logger.py` sehat (🟢) atau terputus (🔴, misalnya karena scriptnya sudah dihentikan). Port web bisa diganti lewat `--web-port` (mis. `python tools/serial_logger.py --web-port 9000`), atau dimatikan dengan `--web-port 0`. Butuh koneksi internet hanya untuk memuat tile peta OpenStreetMap; data GPS-nya sendiri tidak pernah dikirim ke server mana pun, semua diproses di komputer sendiri.

## Catatan pengukuran waktu

Jam `millis()` antar-ESP32 tidak tersinkronisasi. Tracker menghitung round-trip time dari pengiriman data sampai ACK diterima, lalu mengirim hasilnya ke base. Waktu satu arah ditampilkan sebagai perkiraan `RTT / 2`.

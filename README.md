# ESP32 LoRa GPS dengan Base dan Relay Otomatis

Workspace PlatformIO ini menyediakan tiga role, masing-masing dengan dua varian firmware (`_optimized` dan `_real`, lihat "Struktur kode" di bawah):

- **pendaki**: ESP32 + GPS + LoRa + layar OLED kecil, Node ID 1;
- **base**: ESP32 + LoRa, menerima dan mencatat telemetri;
- **relay**: ESP32 + LoRa, Relay ID 101, untuk memperpanjang jangkauan.

Modul LoRa yang dipakai: **EBYTE E220-900T22D** (UART, chip LLCC68/SX1262) — lihat bagian wiring di bawah untuk detail pin.

Saat ini, jika baru tersedia dua ESP32, gunakan firmware **pendaki_optimized** dan **base_optimized** (default). Untuk ESP32 ketiga sebagai relay, pilih `relay_optimized` (bersama tier optimized) atau `relay_real` (bersama tier real); `relay` adalah versi sederhana lama.

> Pernah mengalami masalah serupa (upload gagal, RSSI aneh, paket rusak, dll)? Cek [`TROUBLESHOOTING.md`](TROUBLESHOOTING.md) — riwayat lengkap semua masalah yang pernah ditemukan di project ini beserta solusinya, dan tabel parameter optimal hasil pengujian nyata.
>
> Bingung beda `_optimized` vs `_real`? Cek [`MODE_OPTIMIZED_VS_REAL.md`](MODE_OPTIMIZED_VS_REAL.md) — perbandingan lengkap kedua mode, termasuk dampaknya ke tampilan peta live.
>
> Mau tuning parameter (jangkauan, baterai, timing)? Cek [`PARAMETERS.md`](PARAMETERS.md) — penjelasan tiap parameter dan rekomendasi tuning.

## Struktur kode

Tiap role punya file `.cpp` sendiri di `src/`, bukan satu file besar dengan `#ifdef` — supaya masing-masing bisa dibaca dari atas ke bawah tanpa perlu memilah bagian mana yang relevan:

| File | Environment PlatformIO | Isi |
|---|---|---|
| `src/pendaki_optimized.cpp` | `pendaki_optimized` | **Default saat ini.** Tracker fire-and-forget, tanpa ACK, daya pancar maksimum (`POWER_22`), Serial dipangkas 1 baris dan layar cuma update tiap 5 paket — untuk uji throughput maksimum. |
| `src/pendaki_real.cpp` | `pendaki_real` | **Belum di-flash.** ACK+RTT aktif, interval kirim berkala, daya pancar maksimum (`POWER_22`) — untuk pemakaian lapangan sungguhan. Lihat "Mode real" di bawah. |
| `src/base_optimized.cpp` | `base_optimized` | **Default saat ini.** Penerima fire-and-forget, tidak pernah kirim ACK, daya pancar maksimum (`POWER_22`), cetak cuma 1 baris ringkas + `CSV_DATA` — untuk uji throughput maksimum. |
| `src/base_real.cpp` | `base_real` | **Belum di-flash.** Mengirim ACK + menerima laporan RTT, daya pancar maksimum (`POWER_22`). Lihat "Mode real" di bawah. |
| `src/relay_optimized.cpp` | `relay_optimized` | Relay untuk tier optimized: tiap paket data baru diteruskan setelah jeda `LORA_MIN_SEND_GAP_MS` (300 ms, sama dengan pendaki_optimized), tanpa menunggu ACK. Daya `POWER_22`. |
| `src/relay.cpp` | `relay` | Relay versi sederhana lama: tunggu 600 ms, forward kalau tidak ada ACK. Dengan `base_optimized` (tanpa ACK) ia meneruskan semua paket. Dipertahankan apa adanya; ini yang ter-flash di board relay sekarang. |
| `src/relay_real.cpp` | `relay_real` | **Belum di-flash.** Logika untuk pegunungan: forward berjitter, batal kalau relay lain sudah meneruskan, cache lebih besar, LBT. Pasangan `pendaki_real` + `base_real`. Lihat `MODE_OPTIMIZED_VS_REAL.md`. |

Semua file punya beberapa fungsi kecil yang sama persis (`initializeLoRa`, `sendBinaryPacket`, `receiveBinaryPacket`, dll) — sengaja diduplikasi di tiap file alih-alih dijadikan satu header bersama, supaya tiap file benar-benar berdiri sendiri dan tidak perlu buka file lain untuk memahami satu role. `include/config.h` dan `include/protocol.h` tetap satu file bersama karena isinya murni konstanta/struct data, bukan logika.

**Kapan pakai versi yang mana?**
- **`_optimized`** (default sekarang) — pemakaian normal saat ini, sekaligus menguji batas kecepatan LoRa (kirim tanpa jeda selain `LORA_MIN_SEND_GAP_MS`). Cocok untuk mengukur throughput maksimum sebelum pindah ke pemakaian lapangan sungguhan.
- **`_real`** — pemakaian lapangan sungguhan setelah pengujian NLOS/terrain dengan mode fire-and-forget selesai. Lihat bagian "Mode real" di bawah.

## Cara menjalankan semuanya (ringkasan cepat)

Urutan lengkap dari nol sampai peta live jalan. Detail tiap langkah ada di section masing-masing lebih bawah.

### 1. Sambungkan hardware
Kabel-kabel modul LoRa/GPS/OLED ke tiap ESP32 sesuai tabel di bagian **"Wiring LoRa dan sensor pada ESP32"** di bawah. Board pendaki (USB-C, tanpa tekan BOOT) dan board base (micro-USB, perlu tekan BOOT) pakai tabel yang berbeda — cocokkan dulu board mana yang mau dipasangi peran apa sebelum mulai ngabel.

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
pio run -e pendaki_optimized --target upload --upload-port COMx   # ganti COMx sesuai port ESP32 pendaki
pio run -e base_optimized --target upload --upload-port COMy      # ganti COMy sesuai port ESP32 base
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

## Mode kirim: fire-and-forget (tanpa ACK)

Firmware saat ini **tidak memakai ACK/handshake sama sekali** — pendaki mengirim paket GPS terus-menerus, tanpa menunggu balasan apa pun dari base, supaya bisa dipakai menguji kekuatan/throughput LoRa apa adanya. Base menerima dan mencatat apa pun yang sampai; kalau ada paket yang hilang di tengah jalan (mis. paket #2 tidak sampai tapi #4 sampai), base tetap mencatat paket yang sampai dan menghitung jumlah yang hilang lewat nomor urut (`missing_since_previous` di CSV) — tidak ada retry atau permintaan kirim ulang.

Konsekuensinya:
- Tidak ada lagi RTT atau estimasi waktu satu arah (butuh ACK untuk itu, lihat bagian "Catatan pengukuran waktu" di bawah).
- Relay yang cocok untuk mode ini adalah `relay_optimized`, yang meneruskan tiap paket baru tanpa menunggu ACK (karena base tidak pernah mengirim ACK). Relay berbasis ACK (`relay`, `relay_real`) baru berfungsi sebagaimana mestinya dengan `base_real`.

Paket tetap menyimpan daftar Relay ID yang dilalui di struktur datanya (mendukung jalur berantai hingga empat relay) untuk pemakaian di masa depan.

### Kenapa ada jeda kecil (`LORA_MIN_SEND_GAP_MS`), bukan benar-benar nol?

Kirim betul-betul tanpa jeda sama sekali (0 ms) sudah dicoba — hasilnya paket GPS tetap sampai, tapi **RSSI jadi angka yang mustahil secara fisik** (mis. -207 dBm, padahal modul E220 secara fisik paling lemah cuma bisa mendeteksi sampai sekitar -148 dBm). Ini karena modul tidak sempat menaruh byte RSSI yang benar di sisi penerima kalau langsung disusul paket berikutnya.

`LORA_MIN_SEND_GAP_MS` di `include/config.h` memberi jeda kecil setelah tiap kirim — jauh lebih cepat dari interval lama (5000 ms), tapi cukup untuk modul menaruh RSSI dengan benar.

**Hasil pengujian di hardware ini** (kanal 70, air data rate 2.4 kbps, jarak sangat dekat/sebangku): ada ambang yang cukup tajam antara nilai yang gagal dan yang selalu berhasil —

| `LORA_MIN_SEND_GAP_MS` | RSSI valid |
|---|---|
| 0 ms | ~0% (selalu rusak) |
| 150 ms | ~34% |
| 220 ms | ~58% |
| 240 ms | ~71% |
| **260 ms** | **100%** |
| 300 ms | 100% |
| 500-1000 ms | 100% |

Nilai final yang dipakai: **300 ms** (bukan 260 ms persis) — sengaja diambil sedikit di atas titik ambang (260 ms) supaya ada margin aman terhadap variasi kondisi nyata (suhu, tegangan baterai, dll) yang bisa menggeser titik ambang itu sedikit. Ini kira-kira **17x lebih cepat** dari interval lama (5000 ms).

Kalau mau menguji ulang di hardware/kondisi lain (kanal, jarak, atau air data rate beda), ulangi metodenya:

1. Ubah `LORA_MIN_SEND_GAP_MS` di `config.h`, build ulang, flash ke pendaki saja (base tidak perlu diubah).
2. Pantau kolom `rssi_dbm` di CSV/peta selama minimal 20-30 paket (sampel kecil bisa menyesatkan). RSSI valid itu **negatif**, kira-kira -1 s/d -148 dBm — bukan patokan "-30 s/d -130" yang kaku, karena jarak sangat dekat bisa menghasilkan RSSI sekuat -6 dBm yang tetap sah, bukan rusak.
3. Kalau muncul angka positif ratusan (mis. -180 ke bawah / jauh di luar -148), itu tandanya byte RSSI rusak — naikkan nilainya.
4. Cari ambang naik-turun seperti tabel di atas, lalu pakai nilai dengan margin aman di atasnya (jangan pas di garis batas).

**Catatan penting dari proses debugging ini:** RSSI yang rusak bisa juga disebabkan **kabel yang kurang kencang** (terutama pin AUX) — itu ditemukan dan diperbaiki duluan sebelum tabel di atas didapat. Kalau di percobaanmu RSSI rusak terus di semua nilai jeda (termasuk yang besar seperti 1000 ms), cek dulu semua sambungan kabel modul LoRa sebelum menyimpulkan dari jeda kirim.

## Mode real (ACK aktif, untuk pemakaian lapangan sungguhan)

Mode fire-and-forget di atas dibuat khusus untuk **mengukur kekuatan/throughput maksimum LoRa** — bukan untuk dipakai mendaki sungguhan (boros baterai karena kirim GPS terus-menerus, dan tidak ada usaha kirim ulang kalau paket hilang karena terhalang terrain/vegetasi di lapangan). Untuk itu disiapkan varian **`pendaki_real.cpp`** dan **`base_real.cpp`**.

**Beda dari mode fire-and-forget:**

| | Fire-and-forget (`pendaki_optimized`/`base_optimized`) | Real (`pendaki_real`/`base_real`) |
|---|---|---|
| ACK dari base | Tidak ada | Ada — pendaki menunggu ACK tiap kirim |
| RTT | Tidak diukur | Diukur & dilaporkan balik ke base (`CSV_TIMING`) |
| Jadwal kirim | Sekencang mungkin (jeda minimal `LORA_MIN_SEND_GAP_MS`) | Berkala tiap `LORA_SEND_INTERVAL_MS` (default 5000 ms) — lebih hemat baterai |
| Daya pancar | `POWER_22` (22 dBm, maksimum modul) | `POWER_22` (22 dBm, maksimum modul) — untuk jangkauan lewat NLOS |
| Relay yang dipakai | `relay_optimized` (forward langsung, tanpa ACK) | `relay_real` (tunggu ACK base, forward berjitter) |
| Pembacaan paket | Ukuran tetap (cuma pernah terima 1 jenis paket) | Ukuran dibaca dari field `totalSize` di header — perlu karena bisa terima Data **atau** Ack **atau** Timing yang ukurannya beda-beda |

**⚠️ Belum di-flash ke hardware mana pun.** Sesuai rencana pengujian: kekuatan sinyal di kondisi NLOS (non-line-of-sight — terhalang bukit, lereng, vegetasi lebat) perlu diuji dulu pakai mode fire-and-forget yang sudah terverifikasi jalan, baru mode real ini dipasang untuk pemakaian sungguhan. Build-nya sudah diverifikasi kompilasi lewat `pio run -e pendaki_real -e base_real` (tanpa `--target upload`).

**Cara pakai nanti (setelah pengujian NLOS selesai):**
```
pio run -e pendaki_real --target upload --upload-port COMx
pio run -e base_real --target upload --upload-port COMy
```

**Keterbatasan yang perlu diketahui:**
- `tools/serial_logger.py` saat ini **tidak lagi mem-parsing baris `CSV_TIMING`** (dihapus saat mode fire-and-forget dibuat, karena waktu itu tidak ada RTT sama sekali). Kalau pakai `base_real`, laporan RTT tetap tercetak ke Serial Monitor (`Timing ... RTT ... ms`) tapi **tidak otomatis masuk ke file CSV atau peta live**. Kalau RTT perlu tercatat di CSV/peta untuk analisis lapangan, `serial_logger.py` perlu diperbarui lagi untuk menerima `CSV_TIMING` — beri tahu saya kalau ini dibutuhkan.
- Nilai `LORA_MIN_SEND_GAP_MS=300ms` yang dioptimalkan di atas **tidak dipakai** di mode real (mode real pakai `LORA_SEND_INTERVAL_MS` yang jauh lebih longgar), jadi RSSI di mode real seharusnya sudah valid tanpa perlu tuning tambahan — tapi tetap perlu diverifikasi sekali di lapangan.

## Wiring LoRa dan sensor pada ESP32

Modul LoRa yang dipakai adalah **EBYTE E220-900T22D** (chip LLCC68/SX1262), komunikasi **UART** (bukan SPI), dengan 2 pin mode (M0, M1) dan 1 pin status (AUX).

**Board pendaki dan board base/relay ternyata sama persis susunan pinnya** (cuma beda cetakan label untuk 2 pin UART2 — satu board mencetak "RX2"/"TX2", satu lagi mencetak polos "D16"/"D17" untuk GPIO yang sama — dan beda chip USB-serial: satu USB-C tanpa perlu tekan BOOT, satu micro-USB yang perlu). Karena posisinya identik, nomor GPIO di `include/config.h` **tidak berubah** biar board mana pun yang dipasangi peran mana. Firmware `platformio.ini` sudah otomatis memilih set pin yang benar sesuai role (`pendaki` vs `base`/`relay`) — cukup pastikan wiring fisiknya (kabel LoRa/GPS/OLED) mengikuti tabel di section board masing-masing di bawah, sesuai board mana yang kamu pasangi jadi apa.

Firmware mengatur M0/M1/AUX otomatis lewat library `EByte_LoRa_E220_Series_Library` — tidak perlu jumper/saklar manual.

### LoRa tetap butuh VCC dan GND sendiri walau ESP32 sudah tersambung USB-C?

Ya, wajib tetap disambung. Kabel USB-C hanya memberi daya ke board ESP32 itu sendiri; tegangan itu baru tersedia keluar lewat pin **3V3**. Modul E220 adalah chip terpisah yang **tidak** ikut mendapat daya otomatis hanya karena ESP32 menyala — 3V3 dan GND ESP32 harus tetap dikabel manual ke VCC dan GND modul, kalau tidak firmware akan terus mencetak "GAGAL: modul LoRa tidak merespons".

### Board pendaki (USB-C, tidak perlu tekan BOOT saat flash, label D16/D17 polos)

Board ini dipakai untuk node pendaki (tracker), dan boleh memakai **kedua sisi** karena butuh paling banyak pin (LoRa + GPS + OLED). Cirinya: konektor **USB-C**, chip USB-serial auto-reset (tidak perlu tekan BOOT saat upload), dan pin UART2-nya dicetak polos **"D16"/"D17"** (bukan "RX2"/"TX2"). Sisi kiri board (label): `3V3, GND, D15, D2, D4, D16, D17, D5, D18, D19, D21, RX0, TX0, D22, D23`. Sisi kanan (label): `VIN, GND, D13, D12, D14, D27, D26, D25, D33, D32, D35, D34, VN, VP, EN`.

**LoRa (sisi kanan board pendaki):**

| Pin modul E220 | Label di board pendaki | = GPIO |
|---|---|---|
| VCC | 3V3 (sisi kiri) | — |
| GND | GND (sisi mana saja) | — |
| TXD | **D34** | GPIO34 (input-only, cukup untuk TXD) |
| RXD | **D32** | GPIO32 |
| AUX | **D35** | GPIO35 (input-only, cukup untuk AUX) |
| M0 | **D33** | GPIO33 |
| M1 | **D25** | GPIO25 |

GPIO34/35 sengaja dipakai untuk TXD/AUX (keduanya cuma perlu jadi input) karena kedua pin itu **input-only** di ESP32 — tidak bisa dipakai untuk M0/M1 yang wajib bisa di-drive sebagai output oleh firmware.

**GPS (sisi kiri board pendaki, pakai UART2 bawaan):**

| Pin GPS | Label di board pendaki | Penjelasan |
|---|---|---|
| TX | **D16** (label polos, GPIO16) | GPS → ESP32. **Wajib disambung.** |
| RX | **D17** (label polos, GPIO17) | ESP32 → GPS. **Opsional, boleh tidak disambung** — firmware tidak pernah kirim apa pun ke GPS. |
| GND | GND | Satu jalur ground. |
| VCC | sesuai spesifikasi modul | Cek label modul: 3.3 V atau 5 V. |

ESP32 tidak tahan sinyal 5 V. Jika GPS berkomunikasi di level 5 V, pasang level shifter pada jalur TX GPS sebelum masuk ke pin D16.

**Layar OLED I2C (sisi kiri board pendaki):**
V
| Pin layar | Label di board pendaki | = GPIO |
|---|---|---|
| GND | GND | — |
| VDD/VCC | 3V3 | — |
| SDA | **D22** | GPIO22 |
| SCL | **D23** | GPIO23 |

Layar menampilkan nomor paket terkirim beserta koordinat/status GPS dan satelit+HDOP (tidak ada info ACK/RTT karena firmware saat ini kirim fire-and-forget tanpa ACK). Alamat I2C default `0x3C` (`OLED_I2C_ADDRESS` di `config.h`, coba `0x3D` kalau tidak menyala). Bersifat aksesori — kalau tidak terdeteksi, firmware tetap jalan tanpa layar.

### Board base (micro-USB, perlu tekan BOOT saat flash, label RX2/TX2 terlihat)

Board ini dipakai untuk node base, dan **hanya memakai satu kolom pin yang sama dengan 3V3** (base cuma butuh LoRa, tidak butuh GPS/layar, jadi cukup satu sisi). Cirinya: konektor **micro-USB**, chip USB-serial yang perlu ditahan tombol BOOT manual saat upload (lihat bagian "Flash perangkat" di bawah), dan 2 pin di kolom yang sama ini dicetak **"RX2"/"TX2"** untuk GPIO16/17 (bukan label polos).

| Pin modul E220 | Label di kolom 3V3 | = GPIO |
|---|---|---|
| VCC | 3V3 (paling atas) | — |
| GND | GND (di kolom yang sama) | — |
| TXD | **D18** | GPIO18 |
| RXD | **D5** | GPIO5 |
| AUX | **D19** | GPIO19 |
| M0 | **RX2** (GPIO16) | GPIO16 |
| M1 | **TX2** (GPIO17) | GPIO17 |

Susunan pin sebenarnya **sama persis** dengan board pendaki (cuma beda cetakan label RX2/TX2 vs D16/D17, dan beda chip USB-serial) — firmware `base` di `platformio.ini` sudah otomatis memakai set GPIO yang benar (18/5/19/16/17) untuk role ini, terlepas dari board fisik mana yang dipasangi. Node base disambungkan ke PC lewat USB untuk Serial Monitor/CSV Logger.

### Node relay (ESP32 + LoRa)

Firmware `relay` memakai set pin GPIO yang sama dengan `base` (TXD→D18, RXD→D5, AUX→D19, M0→GPIO16, M1→GPIO17 di kolom sejajar 3V3) — karena ternyata semua board yang dipakai di project ini punya susunan pin yang sama, set pin ini berlaku di board manapun tanpa perlu disesuaikan lagi. Relay tidak butuh GPS, layar, maupun koneksi USB permanen setelah firmware ter-upload — cukup catu daya (baterai/power bank) dan antena LoRa.

## Konfigurasi radio

Nilai radio berada di `include/config.h` dan wajib sama pada semua node:

- kanal `LORA_CHANNEL` (menentukan frekuensi aktual — nilai sebenarnya tercetak di Serial Monitor saat boot, mis. `868.125MHz`, sesuaikan sampai jatuh di pita frekuensi yang diizinkan di lokasi pemakaian, mis. 920-925 MHz untuk Indonesia);
- baud UART ke modul: 9600 bps;
- air data rate: 2.4 kbps (`AIR_DATA_RATE_010_24`, prioritas jangkauan di atas kecepatan);
- daya pancar 22 dBm (`POWER_22`, maksimum modul ini — di-hardcode di `initializeLoRa()` tiap file `.cpp`, opsi lain 17/13/10 dBm).

Sesuaikan `LORA_CHANNEL` di `include/config.h` dan `transmissionPower` di `initializeLoRa()` tiap file `.cpp` dengan aturan pita frekuensi dan daya pancar yang berlaku di lokasi penggunaan.

## Build

Build environment default (`pendaki_optimized`, `relay`, `base_optimized` — ini yang dipakai `pio run` tanpa `-e`, sesuai `default_envs` di `platformio.ini`):

```text
pio run
```

Build satu environment tertentu (lihat tabel di "Struktur kode" di atas untuk daftar lengkap termasuk varian `_real`):

```text
pio run -e pendaki_optimized
pio run -e pendaki_real
pio run -e relay
pio run -e relay_optimized
pio run -e relay_real
pio run -e base_optimized
pio run -e base_real
```

## Flash perangkat

### Cara 1: lewat VS Code (paling gampang)

1. Sambungkan ESP32 ke PC lewat USB.
2. Buka panel **PlatformIO** di sidebar VS Code (ikon semut) > **PROJECT TASKS**.
3. Pilih environment sesuai board yang disambung (`pendaki_optimized`, `base_optimized`, `relay_optimized`, `relay`, atau varian `_real`) > **General** > **Upload**.

PlatformIO otomatis mendeteksi port COM-nya sendiri lewat cara ini.

### Cara 2: lewat terminal

Cari dulu port COM yang aktif kalau belum tahu:

```text
pio device list
```

Lalu upload ke environment yang sesuai (ganti `COMx` dengan hasil di atas, mis. `COM5`):

```text
pio run -e pendaki_optimized --target upload --upload-port COMx
pio run -e base_optimized --target upload --upload-port COMx
pio run -e relay --target upload --upload-port COMx
```

Ganti nama environment dengan `pendaki_real` / `base_real` kalau sudah waktunya pindah ke mode ACK+RTT untuk pemakaian lapangan sungguhan (lihat "Mode real" di atas — belum di-flash ke hardware mana pun).

### Kalau upload gagal dengan "Wrong boot mode" / stuck di "Connecting..."

Ini normal untuk board **base** (micro-USB) di project ini — chip USB-serial-nya tidak otomatis masuk mode flashing. Board **pendaki** (USB-C) biasanya auto-reset sendiri tanpa langkah ini. Kalau muncul error itu:

1. **Tahan tombol BOOT** di board (kadang tertulis "FLASH" atau "IO0") — jangan dilepas dulu.
2. Sambil masih menahan BOOT, **tekan lalu lepas tombol EN/RESET** sebentar.
3. Tetap tahan BOOT selama beberapa detik lagi.
4. Jalankan ulang perintah upload-nya (atau klik Upload lagi di VS Code) **selagi BOOT masih ditahan**.
5. Begitu terminal mulai menampilkan "Connecting..." dan prosesnya berjalan (beberapa detik), baru lepas BOOT.

Kalau gagal lagi, ulangi dari langkah 1 — kadang perlu dicoba 2-3 kali sampai timing-nya pas.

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

Base juga menampilkan koordinat, tautan Google Maps, waktu GPS, ketinggian, kecepatan, satelit, HDOP, dan jumlah packet loss.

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
- RSSI dan packet loss (`missing_since_previous`/`total_missing`, dihitung dari lompatan nomor urut paket);
- `inter_arrival_ms`: jarak waktu antar-paket yang sampai di base (selisih `base_received_uptime_ms` dengan paket sebelumnya dari node yang sama). Ini satu-satunya metrik waktu yang tersedia di firmware saat ini (lihat "Catatan pengukuran waktu" di bawah untuk kenapa).

Serial Monitor dan CSV Logger tidak boleh dijalankan bersamaan karena satu port COM hanya dapat dibuka oleh satu program.

## Peta live sederhana

`serial_logger.py` sekaligus menjalankan web server lokal kecil (bawaan Python, tanpa dependensi tambahan) yang menyajikan halaman peta `tools/map_viewer.html` dan endpoint `/data.json` berisi seluruh riwayat paket yang sudah diterima.

Cara pakai:

1. Jalankan **CSV Logger** seperti biasa (`Tasks: Run Task > Start LoRa CSV Logger`, atau `python tools/serial_logger.py`). Tambahkan `--mode real` kalau base yang disambung memakai firmware `base_real` (default-nya `--mode optimized`, sesuai firmware default saat ini) — lihat [`MODE_OPTIMIZED_VS_REAL.md`](MODE_OPTIMIZED_VS_REAL.md) untuk kenapa ini penting.
2. Begitu jalan, terminal akan mencetak alamat seperti `Peta live: http://127.0.0.1:8765/`.
3. Buka alamat itu di browser mana saja (tidak perlu Chrome/Edge khusus, tidak perlu pilih file apa pun) — halaman otomatis memuat ulang data setiap 2 detik selama `serial_logger.py` masih berjalan.
4. Peta menampilkan jejak jalur tiap pendaki (garis + titik warna berbeda per node), dan sidebar kanan menampilkan info paket terakhir (RSSI, satelit, jalur, waktu) per node. Klik marker atau kartu di sidebar untuk zoom ke titik terakhir node itu.

**Mode `optimized`:** karena pengujian throughput biasanya dilakukan diam di satu tempat, tiap paket tetap digambar sebagai **titik baru** yang terlihat (dot kecil berwarna, membentuk pola kipas/spiral di sekitar lokasi asli) walaupun koordinat GPS-nya persis sama dengan paket sebelumnya dari node yang sama — supaya jumlah paket yang sampai tetap terlihat jelas di peta, bukan menumpuk jadi satu titik yang tidak kelihatan bertambah. Marker besar "posisi terkini" tetap di koordinat GPS asli (tidak ikut digeser). **Mode `real`** tidak memakai efek ini — titik cuma bertambah kalau posisi GPS benar-benar berubah, seperti peta jejak pendakian pada umumnya.

Status di pojok kanan atas halaman menunjukkan apakah koneksi ke `serial_logger.py` sehat (🟢) atau terputus (🔴, misalnya karena scriptnya sudah dihentikan). Port web bisa diganti lewat `--web-port` (mis. `python tools/serial_logger.py --web-port 9000`), atau dimatikan dengan `--web-port 0`. Butuh koneksi internet hanya untuk memuat tile peta OpenStreetMap; data GPS-nya sendiri tidak pernah dikirim ke server mana pun, semua diproses di komputer sendiri.

## Catatan pengukuran waktu

Firmware saat ini **tidak mengirim ACK**, jadi tidak ada lagi RTT atau perkiraan waktu tempuh satu arah — mengukur itu butuh jam pendaki dan base saling merespons, dan `millis()` antar-ESP32 memang tidak pernah tersinkronisasi satu sama lain sejak awal.

Metrik waktu yang tersedia sekarang hanya `inter_arrival_ms`: jarak waktu antar-paket yang **sampai di base**, dihitung murni dari jam base sendiri (tidak melibatkan jam pendaki sama sekali, jadi tidak masalah walau tidak sinkron). Ini menjawab "seberapa cepat paket benar-benar bisa lewat" (throughput riil), tapi bukan "berapa lama satu paket di udara" (latensi satu arah) — untuk itu, ACK/RTT perlu diaktifkan lagi.

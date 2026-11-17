# Riwayat Troubleshooting Project Ini

> Riwayat berikut memuat perilaku firmware lama. Perubahan real v2, hasil tes,
> dan batas pengujian terbaru ada di [REAL_FIRMWARE.md](REAL_FIRMWARE.md).
> ACK setiap GPS/RTT tidak lagi dipakai; ACK hanya untuk SOS.

Dokumen ini merangkum semua masalah yang ditemukan dan diperbaiki selama pengembangan firmware LoRa GPS ini, secara kronologis, supaya siapa pun (termasuk diri sendiri di masa depan) tidak perlu mengulang proses debugging yang sama. Diakhiri dengan tabel parameter optimal hasil pengujian nyata di hardware.

## 1. Migrasi dari modul LoRa SPI (SX1276) ke UART (EBYTE E220)

**Masalah:** Firmware awal ditulis untuk modul LoRa SPI (library `sandeepmistry/LoRa`, chip SX1276/SX1278). Modul yang tersedia ternyata **EBYTE E220-900T22D** (chip LLCC68/SX1262) yang berkomunikasi lewat **UART**, bukan SPI — pin yang ada di modul cuma VCC, GND, TXD, RXD, AUX, M0, M1 (tidak ada SCK/MISO/MOSI seperti modul SPI).

**Solusi:** Ganti total ke library `xreef/EByte_LoRa_E220_Series_Library`. Setiap enum/struct/konstanta library (`Configuration`, `SPED`, `OPTION`, `TRANSMISSION_MODE`, `POWER_17`, `AIR_DATA_RATE_010_24`, dst.) diverifikasi langsung dari source code resminya di GitHub sebelum dipakai, supaya tidak menebak-nebak nama field yang bisa menyebabkan gagal kompilasi.

## 2. Bug constructor: parameter TX/RX kebalik

**Gejala:** Firmware pendaki bootloop terus-menerus dengan error:
```
E (1059) uart: uart_set_pin(689): tx_io_num error
Guru Meditation Error: Core 1 panic'ed (LoadProhibited)
```

**Penyebab:** Constructor library `LoRa_E220(txE220pin, rxE220pin, ...)` menamai parameter pertamanya "txE220pin", tapi maksudnya adalah **pin ESP32 yang tersambung ke jalur TX E220** (yaitu pin **RX** di sisi ESP32!) — bukan pin TX si ESP32. Nama parameter menyesatkan karena mengacu ke sisi modul, bukan sisi mikrokontroler. Kode awal memanggil `e220(LORA_TX_PIN, LORA_RX_PIN, ...)` — kebalik.

**Solusi:** Tukar urutan argumen jadi `e220(LORA_RX_PIN, LORA_TX_PIN, ...)`. Dikonfirmasi benar lewat contoh resmi library: `LoRa_E220 e220(16, 17, Serial2, ...)` dengan komentar "RX2=GPIO16, TX2=GPIO17" — argumen pertama memang untuk pin RX sisi ESP32.

## 3. Salah baca pinout board fisik (dua kali)

**Masalah:** Ada dua ESP32 fisik dengan silkscreen pin yang **berbeda** (bukan cuma beda label kosmetik seperti dikira awalnya, tapi pernah juga dikira board yang sama). Pin yang cocok untuk satu board tidak otomatis cocok di board lain. Proses menentukan pin yang benar makan beberapa iterasi:

- Awalnya pin LoRa disamakan untuk kedua board — ternyata board fisiknya beda susunan.
- Board "pendaki" (label RX2/TX2/RX0/TX0, dua sisi) vs board "base" (label polos D16/D17/D5/D18/D19, sejajar 3V3) dipetakan terpisah setelah user membacakan label fisik masing-masing secara langsung.
- Belakangan, setelah foto kedua board dibandingkan, ternyata **susunan pin fisiknya identik** — cuma beda cetakan label (RX2/TX2 vs D16/D17 polos) dan beda chip USB-serial (CP210x vs CH340). Yang benar-benar beda cuma *label kosmetik*, bukan posisi GPIO.

**Pelajaran:** Untuk board ESP32 clone/generic, **jangan asumsikan pinout dari nama/model** — selalu minta pembacaan label fisik langsung dari board yang dipegang, idealnya lewat foto kedua sisi board.

## 4. GPIO34/35 tidak bisa dipakai untuk M0/M1

**Masalah:** Saat menyusun ulang pin pendaki, sempat diminta assignment M0→GPIO34, M1→GPIO35. Ini **tidak valid** — GPIO34 dan GPIO35 di ESP32 bersifat **input-only** (tidak punya driver output sama sekali), padahal M0/M1 wajib bisa di-*drive* HIGH/LOW oleh firmware untuk mengatur mode kerja modul.

**Solusi:** GPIO34/35 dipakai untuk **TXD dan AUX** (keduanya cuma perlu jadi input, cocok dengan sifat input-only pin itu), sementara **M0/M1** dipindah ke GPIO33/25 (pin biasa yang bisa jadi output). Aturan umum: sebelum menentukan pin apa pun di ESP32, cek dulu apakah pin itu perlu jadi output — kalau ya, GPIO34-39 harus dihindari.

## 5. `getResponseDescription()` bukan method `const`

**Gejala:** Compile error:
```
error: passing 'const ResponseStatus' as 'this' argument discards qualifiers
```

**Penyebab:** Variabel `setResult` dideklarasikan `const ResponseStatus`, tapi method `getResponseDescription()` di library tidak dideklarasikan `const`, jadi tidak bisa dipanggil dari objek `const`.

**Solusi:** Hapus keyword `const` dari deklarasi `setResult`.

## 6. Upload gagal: "Wrong boot mode detected (0x13)"

**Gejala berulang:** Board dengan chip USB-serial **CP210x** sering gagal masuk mode flashing lewat auto-reset, sementara board dengan chip **CH340** biasanya lancar tanpa intervensi.

**Solusi (manual, berulang tiap upload ke board CP210x):**
1. Tahan tombol **BOOT**.
2. Sambil masih ditahan, tap **EN/RESET** sekali.
3. Tetap tahan BOOT beberapa detik lagi, lalu jalankan upload **selagi BOOT masih ditahan**.
4. Lepas BOOT begitu proses "Connecting..." mulai berjalan.

Ini keterbatasan hardware (rangkaian auto-reset DTR/RTS pada chip USB-serial tertentu), bukan bug software.

## 7. Menghilangkan protokol ACK/RTT (mode fire-and-forget)

**Permintaan:** Untuk menguji kekuatan/throughput mentah LoRa, ACK+RTT dihapus total — pendaki kirim terus-menerus tanpa menunggu balasan apa pun, base cuma menerima dan mencatat apa adanya (termasuk mendeteksi paket hilang lewat lompatan nomor urut).

**Dampak ikutan:** Relay (yang desainnya bergantung pada mendengar ACK base) jadi tidak aktif secara fungsional dalam mode ini — kodenya tetap ada untuk pengembangan nanti, tapi base tidak pernah mengirim ACK lagi sehingga logika "batalkan forward kalau dengar ACK" tidak pernah terpicu.

## 8. Bug framing paket saat kirim tanpa jeda

**Gejala:** Setelah mode fire-and-forget aktif, base terus-menerus mencetak "Paket asing/rusak diabaikan" — base **menerima** byte, tapi gagal mem-validasi headernya.

**Penyebab akar:** Fungsi baca lama (`receiveBinaryPacket`) langsung membaca **semua byte yang tersedia** begitu terdeteksi ada data, lalu memperlakukannya sebagai satu paket utuh. Ini valid selama ada jeda antar-transmisi (seperti desain lama yang menunggu ACK). Begitu pendaki kirim **tanpa jeda sama sekali**, dua paket bisa nyaris menyatu di buffer UART penerima — potongan "satu paket" versi lama jadi salah, karena ikut menelan sebagian byte paket berikutnya.

**Solusi:** Tulis ulang `receiveBinaryPacket` supaya **mencari 4-byte MAGIC number** ("LRA1") dulu dengan menggeser jendela byte demi byte, baru membaca sisa paket dari titik itu. Kalau sebelumnya sempat salah potong, pencarian MAGIC otomatis menyinkronkan ulang di byte-byte berikutnya alih-alih permanen bergeser.

## 9. RSSI menunjukkan angka mustahil (-207 dBm)

Ini masalah paling lama prosesnya, dengan beberapa jalan buntu sebelum ketemu akarnya.

**Gejala:** Setelah bug framing di atas diperbaiki, paket diterima dan divalidasi dengan benar (data GPS selalu masuk akal), tapi byte RSSI di ujung paket sering menunjukkan nilai fisik yang mustahil (mis. -207 dBm, padahal modul LLCC68 secara fisik paling lemah cuma sensitif sampai ±148 dBm). Nilai byte mentahnya konsisten 49 (0x31) — persis byte terakhir dari MAGIC number, indikasi kuat ada logika pembacaan yang keliru, bukan sekadar noise radio acak.

**Jalan buntu #1 — dikira murni soal jeda kirim:** Hipotesis awal: modul butuh jeda minimum sebelum RSSI byte-nya valid. Ditambahkan `LORA_MIN_SEND_GAP_MS` dan diuji coba beberapa nilai (0, 150, 500, 1000 ms) — hasilnya **tidak konsisten** (150ms sempat menunjukkan campuran valid/rusak, 500-1000ms malah kadang 0% valid). Ini seharusnya jadi tanda ada faktor lain yang belum ketemu.

**Akar masalah sebenarnya — kabel kendor:** Setelah dicek fisik, ternyata ada sambungan kabel yang kurang kencang di board pendaki (pin **AUX**, dan mungkin lainnya). Setelah dikencangkan ulang, hasil RSSI langsung jauh lebih baik.

**Jalan buntu #2 — skrip pengecek RSSI sendiri yang salah ambang batas:** Bahkan setelah kabel dikencangkan, skrip bantu (`check_rssi.py`) masih melaporkan banyak RSSI "rusak". Setelah dicek nilai mentahnya lewat debug hex-dump, ternyata angka itu (mis. -6, -7, -31 dBm) **valid** — itu wajar untuk jarak sangat dekat (dua board di meja yang sama). Skrip pengecek keliru menganggap rentang valid cuma -130 s/d -20 dBm, padahal rentang valid sebenarnya jauh lebih lebar (-148 s/d -1 dBm). Pelajaran: **validasi alat ukurnya sendiri** sebelum menyimpulkan dari datanya.

**Setelah kedua hal itu diperbaiki**, barulah pengujian ulang `LORA_MIN_SEND_GAP_MS` menunjukkan pola yang konsisten dan bisa dipercaya (lihat tabel di bagian Parameter Optimal).

**Cara diagnosis yang akhirnya berhasil:** menambahkan debug print sementara yang mencetak **hex dump byte mentah** di sekitar posisi RSSI (bukan cuma nilai RSSI yang sudah dihitung), untuk melihat data asli alih-alih menebak dari gejala permukaan.

## 10. Restrukturisasi kode: satu file `.cpp` per role

**Permintaan:** Kode awalnya satu file `src/main.cpp` besar dengan blok `#if defined(NODE_ROLE_...)` untuk tiap role. Dipecah jadi `src/pendaki.cpp`, `src/base.cpp`, `src/relay.cpp` (masing-masing berdiri sendiri, fungsi kecil yang sama sengaja diduplikasi demi keterbacaan), plus varian `_optimized` untuk uji throughput maksimum (Serial print dan update layar OLED dipangkas supaya base/pendaki lebih cepat siap memproses paket berikutnya).

**Detail teknis:** `platformio.ini` memakai `build_src_filter` per environment untuk memilih hanya satu file `.cpp` yang dikompilasi (mengecualikan file role lain), karena tiap file punya `setup()`/`loop()` sendiri yang akan bentrok kalau dikompilasi bersamaan.

## 11. Konsolidasi ke dua tier: hapus versi "dasar", `_optimized` jadi default

**Permintaan:** Setelah varian `_real` (ACK+RTT, untuk pemakaian lapangan sungguhan) dibuat, versi "dasar" (`pendaki.cpp`/`base.cpp` tanpa akhiran, dari poin 10 di atas) jadi tidak terpakai lagi — `_optimized` sudah menggantikannya sepenuhnya untuk pemakaian sehari-hari/uji throughput.

**Solusi:**
- `src/pendaki.cpp` dan `src/base.cpp` dihapus dari repo.
- `[env:pendaki]` dan `[env:base]` dihapus dari `platformio.ini`; `default_envs` diubah dari `pendaki, relay, base` menjadi `pendaki_optimized, relay, base_optimized`.
- Daya pancar `_optimized` dinaikkan dari `POWER_17` (17 dBm) ke `POWER_22` (22 dBm, maksimum modul) supaya konsisten dengan `_real`/`relay` yang sudah lebih dulu pakai daya maksimum — sekarang semua environment aktif memakai daya pancar yang sama.
- Macro `LORA_TX_POWER` di `include/config.h` dihapus karena sudah tidak dipakai — daya pancar sekarang di-hardcode langsung sebagai `POWER_22` di `initializeLoRa()` masing-masing file `.cpp`.

**Hasil:** Sekarang cuma ada dua tier per role: `_optimized` (default, fire-and-forget, dipakai sekarang) dan `_real` (ACK+RTT, belum di-flash, menunggu hasil uji NLOS/terrain).

## 12. RSSI -207 dBm kembali muncul: ambang gap bergeser dari 260 ke ~500 ms

**Gejala (25 Sep 2026):** Dengan gap 300 ms (nilai hasil sapuan poin 9), 99% paket berRSSI -207 dBm dan sekitar setengah paket hilang. -207 = byte mentah 49 (0x31), yaitu byte pertama paket berikutnya yang salah terbaca sebagai byte RSSI.

**Petunjuk:** selang antar-paket di base sebelumnya sekitar 880 ms (gap 300 + airtime ~580 ms), sekarang gap + ~20 ms. Artinya pendaki tidak lagi menunggu modul selesai memancar, jadi jeda yang dulu cukup kini harus menutup airtime sendiri. Penyebab pastinya tidak dibuktikan (dugaan: sambungan AUX pendaki berubah setelah kabel GPS/LoRa diutak-atik). Daya pancar (10 dBm) tidak berpengaruh.

**Sapuan ulang** (kanal 70, 2.4 kbps, jarak dekat, ~65-95 paket per nilai):

| Gap (ms) | RSSI valid |
|---|---|
| 300 | 0% |
| 350 | 49% |
| 400 | 66% |
| 450 | 96% |
| 500 | 100% (hilang ~1%) |
| 550 | 100% |
| 600 | 100% |
| 700 | 100% (hilang 0%) |

**Keputusan:** `LORA_MIN_SEND_GAP_MS` = **600 ms** (100 ms di atas ambang). Kalau gejala muncul lagi, ukur ulang dengan cara yang sama dan periksa dulu kabel AUX pendaki.

---

## Parameter Optimal (Hasil Pengujian Nyata)

Semua nilai di bawah sudah diverifikasi lewat pengujian langsung di hardware (bukan asumsi teoretis), pada kondisi: kanal 70, air data rate 2.4 kbps (`AIR_DATA_RATE_010_24`), jarak sangat dekat (dua board di meja yang sama). Sweep `LORA_MIN_SEND_GAP_MS` di bawah aslinya diuji saat daya pancar masih `POWER_17` (17 dBm) — sejak poin 11 di atas, daya pancar dinaikkan ke `POWER_22` (22 dBm, maksimum) di semua environment aktif, tapi ambang RSSI-vs-jeda seharusnya tidak banyak bergeser untuk jarak sedekat ini (belum diverifikasi ulang dengan daya 22 dBm).

### Radio / LoRa

| Parameter | Nilai final | Keterangan |
|---|---|---|
| `LORA_CHANNEL` (`include/config.h`) | `70` | Sesuaikan lagi kalau pindah lokasi/regulasi frekuensi |
| Daya pancar (`initializeLoRa()` tiap `.cpp`) | `POWER_22` (22 dBm, maksimum) | Opsi lain: 17/13/10 dBm — di-hardcode per file, bukan macro di `config.h` |
| `LORA_UART_BAUD_RATE` | `UART_BPS_RATE_9600` | Baud UART antara ESP32 dan modul E220 |
| `LORA_RECEIVE_SETTLE_MS` | `100` | Batas tunggu sisa byte satu paket di sisi penerima |
| **`LORA_MIN_SEND_GAP_MS`** | **`300`** | **Lihat tabel pengujian di bawah — ini parameter yang paling banyak diuji-coba** |

### Hasil sweep `LORA_MIN_SEND_GAP_MS` vs validitas RSSI

Diuji dengan sampel 15-50 paket per nilai, **setelah** semua kabel dipastikan kencang:

| Nilai (ms) | RSSI valid |
|---|---|
| 0 | ~0% |
| 150 | ~34% |
| 220 | ~58% |
| 240 | ~71% |
| **260** | **100%** (titik ambang) |
| **300 (dipakai)** | **100%** |
| 500 - 1000 | 100% |

Nilai final **300 ms** dipilih sedikit di atas titik ambang (260 ms) untuk memberi margin aman terhadap variasi kondisi nyata (suhu, tegangan baterai, jarak). Ini **~17x lebih cepat** dari interval kirim lama (5000 ms) yang dipakai sebelum mode fire-and-forget.

**Kalau mengulang pengujian ini di kondisi lain (kanal/jarak/air data rate beda):**
1. Pastikan dulu semua kabel (terutama AUX) benar-benar kencang — kabel kendor menghasilkan gejala yang identik dengan "jeda kurang", jadi mudah salah diagnosis.
2. Uji tiap nilai dengan minimal 20-30 sampel paket, bukan cuma beberapa — hasil sampel kecil bisa menyesatkan (terlihat di jalan buntu #1 di atas).
3. RSSI valid = **negatif**, kira-kira -1 s/d -148 dBm. Jangan pakai ambang sempit seperti "-30 s/d -130" — jarak sangat dekat bisa menghasilkan RSSI sekuat -6 dBm yang tetap sah.
4. Cari titik ambang naik-turun seperti tabel di atas, lalu pakai nilai dengan margin di atasnya, jangan pas di garis batas.

### Pin GPIO — Board Pendaki (LoRa + GPS + OLED)

| Sinyal | GPIO | Catatan |
|---|---|---|
| LoRa RXD (ESP32→modul) | 32 | |
| LoRa TXD (modul→ESP32) | 34 | Input-only, cukup untuk arah ini |
| LoRa AUX | 35 | Input-only, cukup untuk arah ini |
| LoRa M0 | 33 | Wajib pin yang bisa output |
| LoRa M1 | 25 | Wajib pin yang bisa output |
| GPS RX2 (GPS→ESP32) | 16 | UART2 bawaan ESP32 |
| GPS TX2 (ESP32→GPS) | 17 | Opsional, boleh tidak disambung |
| OLED SDA | 22 | |
| OLED SCL | 23 | |

### Pin GPIO — Board Base/Relay (LoRa saja)

| Sinyal | GPIO |
|---|---|
| LoRa RXD (ESP32→modul) | 5 |
| LoRa TXD (modul→ESP32) | 18 |
| LoRa AUX | 19 |
| LoRa M0 | 16 |
| LoRa M1 | 17 |

### Mode kirim

- **Fire-and-forget** (tanpa ACK/RTT) — lihat `TROUBLESHOOTING.md` poin 7 dan `README.md` bagian "Mode kirim".
- Jeda kirim: `LORA_MIN_SEND_GAP_MS = 300` ms (lihat di atas).

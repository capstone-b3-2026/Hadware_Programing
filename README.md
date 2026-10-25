# ESP32 LoRa GPS Tracker (Pendaki, Base, Relay)

Firmware operasional saat ini adalah **real v2: GPS satu arah latest-wins,
hanya SOS dikonfirmasi otomatis oleh base**. Panduan terkini, hasil tes, batas
validasi, dan fitur tombol/baterai yang belum terpasang: [REAL_FIRMWARE.md](REAL_FIRMWARE.md).
Penjelasan ACK+RTT GPS di bagian historis bukan perilaku real v2.

Untuk INA219: lihat [pin portable/relay](#pin-ina219-portable-dan-relay),
[cara flash](#flash-firmware-real), dan [urutan kalibrasi](#kalibrasi-baterai-ina219)
di bawah. Panduan lengkap ada di [INA219_REAL.md](INA219_REAL.md).
Folder kode utama: `C:\Users\Ammar\Documents\Capstone_2026\Hadware_capstone`;
salinan OneDrive tidak diperbarui otomatis.

Modul LoRa: EBYTE E220-900T22D (UART). Nilai parameter ada di [`include/config.h`](include/config.h).

## Environment

| Environment | Fungsi |
|---|---|
| `pendaki_optimized` / `base_optimized` / `relay_optimized` | Uji throughput: kirim tanpa ACK. |
| `pendaki_real` / `base_real` / `relay_real` | Default: GPS satu arah berkala, ACK hanya SOS; wire v2. Revisi ini belum di-flash. |
| `pendaki_real_ina219` | Portable dengan INA219: persen estimasi di OLED dan paket GPS/SOS, V/mA di OLED/Serial. |
| `relay_real_ina219` | Relay dengan INA219: persen/volt/status baterai ke terminal `base_real` tiap 30 detik. |

Untuk rakitan INA219, pilih **`pendaki_real_ina219`, `relay_real_ina219`, dan
`base_real`**. Varian `pendaki_real`/`relay_real` tetap tersedia tanpa INA219.
Setiap portable harus mempunyai `NODE_ID` unik pada `[env:pendaki_real]`;
setiap relay `RELAY_ID` unik pada `[env:relay_real]`. Varian INA219 mewarisi ID itu.

## Pin

Tabel menggunakan nomor GPIO ESP32, bukan urutan kaki header. Susunan pin
LoRa portable berbeda dari base/relay. VCC E220 mengikuti jalur daya PCB:
skema portable R7 dan relay R2 memakai **5 V untuk VCC E220**, sedangkan sinyal
UART/M0/M1/AUX tetap **logika 3,3 V**. Jangan memasukkan 5 V ke GPIO ESP32.
Pada base, ikuti jalur catu papan yang benar-benar digunakan. Semua modul perlu
GND bersama di sisi keluaran proteksi.

### Pendaki: LoRa

| E220 | Pin ESP32 | Catatan |
|---|---|---|
| TXD | D34 | input-only |
| RXD | D32 | |
| AUX | D35 | input-only |
| M0 | D33 | |
| M1 | D25 | wajib pin output (jangan D34/D35) |

### Pendaki: GPS dan OLED

| Modul | Pin | ESP32 |
|---|---|---|
| GPS | TX | D16 |
| GPS | RX | D17 (opsional) |
| OLED | SDA | D22 |
| OLED | SCL | D23 |

GPS dan OLED: VCC sesuai modul (GPS jangan 5 V ke pin ESP32), GND ke GND. OLED alamat `0x3C`.

### Base dan Relay: LoRa

| E220 | Pin ESP32 |
|---|---|
| TXD | D18 |
| RXD | D5 |
| AUX | D19 |
| M0 | D16 (RX2) |
| M1 | D17 (TX2) |

### Pin INA219 portable dan relay

Pasang **satu breakout INA219 lengkap dengan shunt pada setiap perangkat**.
Bisa memakai papan tambahan PCB bolong, soket female, spacer berisolasi dan
konektor kabel. Jangan sampai pad/kabel positif lama memintas shunt INA219.

| Pin INA219 | Portable / pendaki R7 | Relay R2 Waveshare Standard |
| --- | --- | --- |
| VCC, catu logika | TP3 / 3V3 ESP32 | TP3 / 3V3 ESP32 |
| GND | TP1 / GND terlindungi, sama dengan OUT- TP4056 | TP1 / GND keluaran Waveshare |
| SDA | GPIO22 / D22, paralel SDA OLED | GPIO21 / D21 |
| SCL | GPIO23 / D23, paralel SCL OLED | GPIO22 / D22 |
| VIN+ / IN+ | Positif baterai, sebelum kabel menuju BAT+ TP4056 | Positif baterai, sebelum kabel menuju BAT+ Waveshare |
| VIN- / IN- | BAT+ TP4056, sisi charger/rangkaian | BAT+ port baterai PH2 Waveshare, sisi modul |

**VIN- bukan GND dan bukan negatif baterai.** Ini terminal kedua jalur positif.
INA219 default `0x40`; OLED portable `0x3C`, sehingga dapat berbagi bus I2C.
VCC dan pull-up I2C modul harus 3,3 V. Jangan memakai GPIO21/22 untuk INA219
portable karena OLED di kode ini berada di GPIO22/23.

```text
PORTABLE
Baterai (+) ---- VIN+ [ INA219 / shunt ] VIN- ---- BAT+ TP4056
Baterai (-) ------------------------------------ BAT- TP4056
INA219 GND ------------------------------------- OUT- TP4056 / TP1

RELAY
Baterai (+) ---- VIN+ [ INA219 / shunt ] VIN- ---- BAT+ PH2 Waveshare
Baterai (-) ------------------------------------ BAT- RAW PH2 Waveshare
INA219 GND ------------------------------------- GND keluaran Waveshare / TP1
```

Negatif baterai tetap mengikuti kabel lama. **Jangan menghubungkan BAT- mentah
ke TP1/GND keluaran**, karena dapat melewati proteksi. Sensor disisipkan di
kabel baterai, bukan keluaran boost 5 V. Semua arus masuk/keluar sel harus lewat
shunt; holder baterai kedua Waveshare tetap kosong. Lepas baterai, panel dan USB
sebelum menyolder. Diagram ini untuk skema R7/R2 pengguna, bukan DFRobot lama.

Tombol SOS portable pada skema R7 menuju GPIO27 dan GND, dengan pull-up eksternal
10 kOhm ke 3V3. Firmware tetap `REAL_SOS_BUTTON_PIN=-1` sampai tombol terpasang;
set `-D REAL_SOS_BUTTON_PIN=27` pada build_flags portable hanya jika wiring sesuai.
Ini terpisah dari kalibrasi INA219.

## Flash firmware real

1. Buka folder utama proyek di VS Code dengan ekstensi PlatformIO, lalu terminal
   PlatformIO. Jika terminal berada di salinan OneDrive, pindah dahulu:

   ```powershell
   Set-Location 'C:\Users\Ammar\Documents\Capstone_2026\Hadware_capstone'
   ```

2. Konfirmasikan ID portable/relay pada `platformio.ini`. Jangan memilih
   environment `optimized` untuk operasional real v2. **Satu ESP32 menerima satu
   firmware peran**; jangan meng-upload semua peran ke board yang sama.
3. Untuk upload USB, matikan dan lepas sumber daya eksternal carrier terlebih
   dahulu (baterai dan panel). Jika DevKit dilepas dari soket PCB, flash DevKit
   tersebut lalu pasang kembali dalam keadaan seluruh sumber mati. Jangan
   memparalelkan daya USB dan suplai carrier tanpa pemeriksaan backfeed.
4. Hubungkan ESP32 yang hendak di-flash menggunakan kabel USB data. Temukan port:

   ```powershell
   pio device list
   ```

   Bandingkan daftar sebelum/sesudah board disambungkan. `COM7` di contoh berikut
   **hanya contoh**; ganti sesuai board yang sedang dipasang. Tutup Serial Monitor
   dan logger yang memakai port tersebut sebelum upload.
5. Build dahulu; perintah ini tidak meng-upload:

   ```powershell
   pio run -j 2 -e pendaki_real_ina219 -e relay_real_ina219 -e base_real
   ```

6. Jalankan **satu perintah yang sesuai perangkat terhubung**:

   | Perangkat | Perintah upload, ganti COM7 |
   | --- | --- |
   | Portable INA219 | `pio run -e pendaki_real_ina219 -t upload --upload-port COM7` |
   | Relay INA219 | `pio run -e relay_real_ina219 -t upload --upload-port COM7` |
   | Base | `pio run -e base_real -t upload --upload-port COM7` |

   Jika tanpa INA219, pilih `pendaki_real` atau `relay_real`. Tunggu `SUCCESS`.
   Untuk `Wrong boot mode`/`Connecting...`: tahan BOOT, tap EN/RESET, mulai upload
   sambil BOOT ditahan, lalu lepaskan ketika penulisan flash mulai berjalan.
7. Buka Serial Monitor 115200 untuk perangkat itu:

   ```powershell
   pio device monitor --port COM7 --baud 115200 --echo --eol LF --filter send_on_enter
   ```

   Keluar dengan Ctrl+C. Saat mengukur baterai nyata, perangkat harus mendapat
   daya sesuai wiring baterainya. Akses serial jangan menyuntikkan daya USB
   paralel ke carrier yang aktif; gunakan koneksi data tanpa injeksi 5 V yang
   sesuai rangkaian DevKit bila diperlukan. Membuka monitor lewat port USB
   onboard dapat me-reset ESP32 dan membatalkan counter sesi baterai.

Jika `pio` tidak dikenali, buka terminal PlatformIO, atau ganti `pio` di awal
perintah dengan executable berikut (contoh memeriksa port):

```powershell
& "$env:USERPROFILE\.platformio\penv\Scripts\pio.exe" device list
```

`pio run` tanpa `-e` tetap membangun `pendaki_real`, `relay_real`, `base_real`
**tanpa INA219**. Untuk sensor, selalu pilih environment INA219 secara eksplisit.

## Kalibrasi baterai INA219

Kalibrasi dilakukan **pada setiap perangkat**, karena shunt dan baterainya bisa
berbeda. Nilai awal di `include/ina219_config.h` adalah alamat `0x40`, shunt
`0.1f` ohm (R100), offset `0.0f`, kapasitas belum diketahui `0.0f` mAh.
Tegangan/arus dapat dibaca tanpa mengetahui kapasitas; persen awal memakai
`VOLTAGE_ESTIMATE`, bukan otomatis coulomb counting.

1. **Periksa shunt dan sensor.** R100 berarti 0,1 ohm; R010 berarti 0,01 ohm.
   Sesuaikan `REAL_INA219_SHUNT_OHMS` dengan modul, lalu build/flash varian INA219.
   Pastikan log `BAT_INA219,PORTABLE,OK,...` atau `BAT_INA219,RELAY,OK,...` muncul.
2. **Periksa tegangan.** Dengan proteksi aktif, bandingkan tegangan log terhadap
   multimeter pada VIN+ terhadap GND sensor. Baterai yang dibaca adalah sel 1S,
   bukan 5 V setelah boost. Firmware belum menyediakan parameter koreksi
   tegangan; selisih besar perlu pemeriksaan wiring, referensi GND dan alat ukur.
3. **Kalibrasi arus.** Gunakan multimeter **seri** pada jalur arus dan rentang
   yang sesuai, bukan mode arus dipasang paralel ke baterai. Bandingkan rata-rata
   arus INA219 dan alat referensi saat beban stabil. Koreksi skala, dengan offset
   masih nol: `R_baru = R_lama x I_INA219 / I_referensi`.
   Contoh hitungan: 0,1 ohm, log 105 mA, referensi 100 mA -> `0.105f` ohm.
   Contoh itu bukan hasil ukur perangkat Anda. Uji ulang pada beban kedua dan
   arah pengisian. Saat memakai baterai arus positif; saat mengisi bersih negatif.
   Jangan menganggap ESP32 idle berarti arus nol. Offset biarkan `0.0f` sampai
   tersedia pengukuran nol yang benar pada rangkaian uji terkontrol.
4. **Tentukan kapasitas nyata** memakai pengujian kapasitas sel dengan cutoff
   yang sesuai baterainya. Jangan langsung memakai angka label. Jika belum ada
   hasil ukur, biarkan `REAL_INA219_CAPACITY_MAH=0.0f`; persentase masih estimasi
   tegangan. Arus dan total mAh sesi tetap dicatat.
5. **Simpan parameter di environment yang tepat** pada `platformio.ini`, lalu
   build/flash lagi. Ganti flag kapasitas yang sudah ada, jangan membuat dua
   definisi. Contoh lengkap ada di [panduan konfigurasi](INA219_REAL.md#konfigurasi-dan-kalibrasi).
6. **Isi baterai sampai charger menyatakan selesai**, lalu buka monitor dengan
   akhiran baris LF/CRLF dan kirim `BAT FULL` pada **portable/relay asal**, bukan
   terminal base. Kapasitas harus >0, sensor segar, dan tegangan 4,10..4,25 V.
   Tunggu `BAT_FULL_ACCEPTED`, kemudian metode menjadi `COULOMB_SESSION`.
   Tegangan saja tidak membuktikan baterai penuh. `BAT_FULL_REJECTED` berarti
   salah satu syarat belum terpenuhi; periksa kapasitas, volt dan status sensor.
7. **Uji pemakaian dan pengisian.** Saat discharge, `used_mAh` bertambah dan sisa
   berkurang; saat charge, `charged_mAh` bertambah. Periksa hasil pada beberapa
   tingkat baterai. Persen tetap estimasi dan perlu dikoreksi berkala pada kondisi
   penuh yang benar-benar diketahui.

Perintah yang diketik di Serial Monitor (tekan Enter sesudah masing-masing):

```text
BAT HELP
BAT FULL
BAT RESET
```

`BAT RESET` membuang acuan penuh dan total sesi, kemudian kembali estimasi
tegangan pada sampel berikutnya. Reboot, sensor error atau jeda sampel >5 detik
juga membatalkan acuan coulomb; `BAT FULL` hanya boleh diulang jika kondisi penuh
benar-benar diketahui. Muatan ketika ESP32/sensor mati tidak dapat dihitung.

Di base, baterai relay muncul sebagai `CSV_RELAY_BATTERY` dan baris `RELAY R101`;
baterai portable ada di `CSV_DATA`. Arus, metode dan total mAh terlihat di Serial
Monitor perangkat asal; belum dikirim ke base/web. `NO_DEVICE`: periksa VCC,
GND, SDA/SCL dan alamat; `IO_ERROR`: transaksi/kabel; `STALE`: sampel tidak segar;
`INVALID`: periksa modul, shunt, konfigurasi dan tegangan. Kegagalan sensor
ditandai `-`, bukan 0% palsu. GPS/SOS tetap berjalan.

## Jalankan dengan website (peta live)

1. Sekali saja: `python -m pip install -r tools/requirements.txt`
2. Sambungkan **base** ke PC lewat USB. Pendaki (dan relay) cukup diberi daya, tidak perlu ke PC.
3. Tutup Serial Monitor apa pun yang membuka port base (satu port hanya bisa dibuka satu program).
4. Jalankan di terminal, ganti `COMy` dengan port base (`pio device list`):
   ```
   python tools/serial_logger.py --port COMy
   ```
   Tambahkan `--mode real` kalau base memakai firmware `base_real`.
5. Buka http://127.0.0.1:8765/ di browser. Halaman update sendiri tiap 2 detik.
6. Berhenti dengan `Ctrl+C`. Data tersimpan di `data/lora_log_*.csv`.

Di peta:
- Tiap pendaki punya warna sendiri; sidebar kanan menunjukkan paket terakhir (RSSI, satelit, rute, jarak antar-paket).
- Mode `optimized`: tiap paket jadi titik baru, dan kalau koordinat sama persis titiknya digeser sedikit membentuk kipas supaya tetap kelihatan. Mode `real`: titik hanya bertambah kalau posisi berubah.
- Titik muncul hanya kalau paket punya GPS fix. Tanpa fix, paket tetap masuk CSV tapi tidak tergambar.
- Status 🟢/🔴 di pojok atas menunjukkan koneksi ke logger. Butuh internet hanya untuk tile peta OpenStreetMap.

## Parameter

Semua node harus sama: kanal `70`, air data rate 2.4 kbps, baud UART 9600. Daya pancar `POWER_22` (22 dBm, maksimum) di semua firmware.

### Optimized

| Parameter | Nilai | Keterangan |
|---|---|---|
| `LORA_MIN_SEND_GAP_MS` | 300 ms | Jeda antar-kirim pendaki; juga jeda forward `relay_optimized`. Di bawah ~260 ms RSSI rusak. |
| `LORA_RECEIVE_SETTLE_MS` | 100 ms | Batas tunggu sisa byte satu paket di penerima. |
| `RELAY_CACHE_TTL_MS` / `RELAY_CACHE_SIZE` | 30000 ms / 8 | Cache dedup `relay_optimized`. |

### Real

| Parameter | Nilai | Keterangan |
|---|---|---|
| `LORA_SEND_INTERVAL_MS` | 5000 ms | Rata-rata jarak antar-kirim. |
| `LORA_SEND_JITTER_PERCENT` | 20 % | Interval diacak ±20%. |
| `REAL_TX_GAP_MS` | 350 ms | Jeda minimal pengiriman aplikasi real. |
| `REAL_SOS_RETRY_MS` / `REAL_SOS_SLOW_RETRY_MS` | 5000 / 15000 ms | Retry SOS, ditambah jitter 0-1000 ms. |
| `REAL_SOS_FAST_ATTEMPTS` | 12 | Ambang fase retry SOS cepat. |
| `REAL_SOS_PRESS_MS` / `REAL_SOS_CLEAR_PRESS_MS` | 1000 / 5000 ms | Tahan tombol untuk aktivasi / pembatalan lokal. |
| `LORA_ENABLE_LBT` | 1 | Dengar kanal dulu sebelum kirim. Belum diuji; set 0 kalau bermasalah. |
| `RELAY_FORWARD_DELAY_MS` | 600 ms | Jeda forward GPS, tanpa menunggu ACK GPS; SOS memakai jeda lebih pendek. |
| `RELAY_FORWARD_JITTER_MS` | 0–400 ms | Acak tambahan waktu forward. |
| `RELAY_ACK_FORWARD_DELAY_MS` / `RELAY_ACK_JITTER_MS` | 30 ms / 0–150 ms | Jeda dan acak ulangan ACK relay. |
| `RELAY_REAL_CACHE_TTL_MS` / `RELAY_REAL_CACHE_SIZE` | 15000 ms / 32 | Cache dedup `relay_real`. |

Parameter `REAL_*` ada di `include/real_config.h`. Nilai legacy
`LORA_ACK_TIMEOUT_MS`, `LORA_RETRY_*`, `LORA_FAST_RETRY_COUNT` dan
`LORA_TIMING_REPORT_DELAY_MS` pada `config.h` bukan mekanisme GPS real v2.
GPS real tidak menerima ACK atau menghasilkan RTT; ACK hanya untuk SOS.

### Umum

| Parameter | Nilai | Keterangan |
|---|---|---|
| `GPS_MAX_FIX_AGE_MS` | 10000 ms | Fix GPS lebih tua dari ini dianggap tidak valid. |

Penjelasan lebih lengkap: [`PARAMETERS.md`](PARAMETERS.md), [`MODE_OPTIMIZED_VS_REAL.md`](MODE_OPTIMIZED_VS_REAL.md), [`TROUBLESHOOTING.md`](TROUBLESHOOTING.md).

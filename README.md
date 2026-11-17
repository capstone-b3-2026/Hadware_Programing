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
| `oled_test` | Uji OLED SSD1306 128×64 saja: teks, penghitung detik, dan batang bergerak; SDA26/SCL14. |
| `gps_test` | Uji GPS lewat UART RX-only: NMEA mentah, jumlah byte/checksum, satelit, fix dan umur posisi. |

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

### Troubleshooting GPS belum terbaca

Gunakan [`src/gps_test.cpp`](src/gps_test.cpp) untuk membedakan **tidak ada
data UART** dan **data masuk tetapi belum ada fix satelit**. Pin/baud mengikuti
`include/config.h`: TX modul GPS ke **GPIO16/D16/RX2 ESP32**, GND bersama,
dan pada diagram pengguna **SiLacak_Tracker_R7_Schematic.pdf**, VCC U2
terhubung ke **+3V3**. Untuk sambungan lengkap, **RX modul GPS ke
GPIO17/D17/TX2 ESP32**. Koordinat diterima melalui TX GPS ke GPIO16; RX GPS
berfungsi menerima perintah dari ESP32, bukan mengirim koordinat ke terminal.
RX GPS boleh tetap terpasang selama tes; program tidak mengirim perintah
konfigurasi GPS.
Jangan menganggap VCC breakout identik dengan VCC chip NEO-6M. Pastikan level
UART ke ESP32 sesuai 3,3 V; jangan memasukkan sinyal 5 V ke GPIO.

Jalur yang diperiksa dari PDF R7 (nomor pin berikut adalah nomor **simbol**,
bukan petunjuk menghitung posisi header fisik):

| Titik pada diagram | Jalur |
|---|---|
| U2 VCC pin 1 | +3V3, dapat dibandingkan dengan TP3 |
| U2 TX pin 3 | `SL_GPS_TX_1` → **JP5 kawat berisolasi** → `GPS_TX` → U1 RX2 / GPIO16 |
| U2 RX pin 2 | `GPS_RX` ← U1 TX2 / GPIO17; jalur ESP32 mengirim ke GPS |
| U2 GND pin 4 | GND, dapat dibandingkan dengan TP1 |
| TP9 | `GPS_TX`, sisi jalur menuju RX2 ESP32 |

Jika tidak ada data UART, cek **JP5** terlebih dahulu: diagram memang memerlukan
jumper kawat pada jalur TX GPS. Dengan USB dan baterai dilepas, ukur kontinuitas
dari TX GPS ke RX2/D16 ESP32 dan TP9; periksa kedua solderan JP5 dan soketnya.
Jumper yang belum dipasang atau putus merupakan **kemungkinan**, bukan hasil
pengukuran perangkat. Dengan daya aktif dan multimeter pada **V DC**, ukur
VCC–GND langsung di U2: target diagram sekitar **3,3 V**. Ukur juga TP2–TP1
(rail +5V) dan TP3–TP1 (rail +3V3), terutama jika rangkaian memakai boost yang
sebelumnya dilaporkan drop. Jangan mengubah VCC U2 ke 5V hanya karena UART belum
terbaca; periksa spesifikasi breakout aktual sebelum mengubah jalur catu.

Matikan daya saat mengubah kabel. Tes GPS saja dengan sumber stabil; lepaskan
LoRa/OLED jika diperlukan agar masalah daya tidak tercampur. Pada firmware
base/relay, GPIO16/17 juga dipakai M0/M1 LoRa, jadi jangan berbagi jalur tersebut
dengan GPS saat tes. Upload `gps_test` pada ESP32 yang dipasangi GPS, bukan base
yang sedang menerima paket untuk dashboard.

```powershell
pio device list
pio run -j 2 -e gps_test -t upload --upload-port COM7
pio device monitor --port COM7 --baud 115200
```

Ganti `COM7` sesuai ESP32 tersebut. Tekan EN/RESET setelah monitor terbuka.
Startup memeriksa kedua pin sekitar **10 detik** sebelum menampilkan NMEA
berkelanjutan: GPIO16 lalu GPIO17, masing-masing hanya sebagai RX selama
pemindaian. Pilihan pin memprioritaskan kalimat NMEA dengan checksum valid,
bukan sekadar byte/noise. Setelah NMEA valid diterima di GPIO16 dan GPIO17
tidak menerima byte, UART dua arah diaktifkan dengan RX ESP32 di GPIO16 dan
TX ESP32 di GPIO17. Jika belum terkonfirmasi atau ada byte pada GPIO17, TX
ESP32 tetap nonaktif agar tidak melawan TX GPS yang mungkin salah kabel;
perbaiki wiring/daya lalu tekan RESET untuk mengulang pemeriksaan. Deteksi
pada GPIO17 berarti wiring berbeda dari firmware portable yang tetap menerima
GPS pada GPIO16; perbaiki kabel sebelum kembali ke
`pendaki_real`/`pendaki_real_ina219`. Terminal menampilkan `LAT` dan `LON` setelah
posisi valid; tanda `-` berarti belum tersedia, bukan koordinat nol.

| Hasil log | Pemeriksaan berikutnya |
|---|---|
| Kedua pin `0 byte` | Ukur VCC–GND GPS saat menyala; periksa TX GPS, kabel dan solder menuju GPIO16. Menunggu satelit tidak memperbaiki jalur UART yang mati. |
| Ada byte, `0 kalimat NMEA valid` | Cek baud (`9600` pada konfigurasi ini), output modul NMEA/UBX dan kualitas sinyal/daya. |
| `kalimat valid` bertambah, belum fix | UART sudah terbaca. Pasang antena GPS dengan benar, letakkan antena menghadap langit terbuka dan biarkan diam. |
| `FIX OK`, koordinat dan umur posisi terus diperbarui | Posisi GPS sudah terbaca pada tes. Jika umur terus membesar, posisi lama/basi meskipun pernah valid. |
| `DATA BERHENTI` / `putus` bertambah | Periksa kestabilan daya, konektor, serta apakah modul reset atau output GPS berhenti. |

Baud UART NEO-6 bawaan adalah 9600 8N1, tetapi modul yang pernah dikonfigurasi
bisa berbeda ([datasheet u-blox, bagian Default settings](https://content.u-blox.com/sites/default/files/products/documents/NEO-6_DataSheet_%28GPS.G6-HW-09005%29.pdf)).
Setelah tes, upload kembali firmware portable sesuai perangkat. Hasil build
bukan bukti bahwa modul GPS fisik sudah mengirim NMEA atau memperoleh fix.
Pemeriksaan 26 Oktober 2026: environment `gps_test` build SUCCESS setelah
penambahan UART dua arah dengan pemeriksaan wiring RX-only pada startup dan
label `LAT`/`LON`. Belum di-flash/dibaca langsung pada modul GPS pengguna pada
pemeriksaan ini.

### Uji OLED sederhana di ESP32

Program: [`src/oled_test.cpp`](src/oled_test.cpp). Untuk OLED **SSD1306 I2C
128×64, empat pin**, hubungkan VCC ke **3V3**, GND ke GND, SDA ke **GPIO26/D26**,
dan SCK/SCL ke **GPIO14/D14**. Kedua pin sinyal berada pada deretan yang sama
dengan D34 pada board referensi; ikuti label GPIO karena arah kiri/kanan
bergantung orientasi board. D34 tidak dapat menjadi SCL karena hanya input.
D27 tetap untuk tombol SOS. Pin tes ditetapkan di `src/oled_test.cpp` dan
terpisah dari firmware portable/INA219 yang tetap menggunakan SDA22/SCL23
di `include/config.h`. Setelah kembali ke firmware portable, pasang kembali
kabel OLED sesuai pin firmware tersebut. Program memeriksa alamat `0x3C`,
lalu mencoba `0x3D` bila perlu; tidak perlu memasang GPS atau LoRa untuk tes ini.

Jalankan dari folder utama proyek di terminal PlatformIO:

```powershell
pio run -j 2 -e oled_test
pio device list
pio run -j 2 -e oled_test -t upload --upload-port COM7
pio device monitor --port COM7 --baud 115200
```

`COM7` hanya contoh; ganti sesuai port ESP32. Setelah upload, layar seharusnya
menampilkan **TES OLED**, alamat I2C, penghitung detik dan batang yang berubah
panjang setiap detik. Serial Monitor mencetak `OLED tick` setiap detik. Upload
tes menggantikan firmware pada ESP32 itu; setelah selesai, upload kembali
`pendaki_real` atau `pendaki_real_ina219` sesuai perangkat.

Jika alamat tidak terdeteksi, periksa daya dan urutan pin pada label OLED,
lalu tekan EN/RESET. Jika alamat terdeteksi tetapi layar kosong, periksa tipe
controller/resolusi: program ini untuk SSD1306 128×64, bukan SH1106 atau layar
128×32. ACK I2C belum membuktikan panel menampilkan gambar. Library memakai
`begin(..., false, false)` untuk mempertahankan bus yang sudah diinisialisasi
dengan pin tes ([dokumentasi Adafruit](https://adafruit.github.io/Adafruit_SSD1306/html/class_adafruit___s_s_d1306.html)).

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

Tombol SOS portable dikonfirmasi pengguna pada D27/GPIO27 menuju GND.
Environment `pendaki_real` mengaktifkan `REAL_SOS_BUTTON_PIN=27`; varian
`pendaki_real_ina219` mewarisi pengaturan ini. Firmware memakai `INPUT_PULLUP`
(aktif LOW); pull-up eksternal 10 kOhm ke 3V3 pada skema R7 dapat tetap digunakan.
Ini terpisah dari kalibrasi INA219.

## PCB dan casing base_real

**Revisi terbaru: lebar ditambah atas izin pengguna untuk jalur PCB.**
[Compact94x55x28 prototipe cetak](hardware/base_real_case/compact_94x55_print/README.md):
bukaan rel49mm untuk usulan PCB90x48, celah0.5mm per sisi. Jalur turun pelat
PCB diperiksa dengan volume sapuan; bukan validasi seluruh modul sebenarnya.
Empat dudukan M3 pitch79x38, alas2mm utuh, tutup geser berkait dan8 ventilasi.
Modul dapat dicabut dari female sesuai konfirmasi pengguna: pasang carrier
lebih dahulu. Ganti pasangan base/tutup lama; jangan scale STL52mm.

**Referensi sebelum izin pelebaran:**94 x52 mm adalah batas LUAR casing,
bukan ukuran ruang komponen. Review sebelumnya **94 x52 x28 mm**:
[compact_94x52_review](hardware/base_real_case/compact_94x52_review/README.md).
USB26 dan LoRa24 diukur dari kanan PCB ke tepi kanan konektor/mur, bukan pusat.
Model review memiliki empat dudukan M3 pojok, pusat7.5mm dari tepi luar,
pitch79x37mm. Pengguna akan menyesuaikan lubang PCB. Clearance solder, datum
tinggi dan fit fisik masih perlu dicek; bukan casing final tervalidasi.

**Status 21 Oktober 2026:** rakitan baru inline dengan envelope elektronik
terbaru94 mm terlindung +11 mm konektor luar dan lebar51 masih menunggu
detail PCB/dudukan serta datum tinggi. Model sebelumnya **Modern R3**, ukuran luar
**98 x55 x34 mm**, tambahan2mm per sisiX/Y, dudukan5mm, alas2mm utuh,
mur M3 masuk dari dalam, tutup geser berkait dengan delapan ventilasi:
[inline_94x51_modern](hardware/base_real_case/inline_94x51_modern/README.md).
STL/STEP/Blender dan coupon tersedia; jalur geser/envelope diperiksa digital,
tetapi posisi dudukan M3 dan fit hardware belum disetujui secara fisik.
Prototipe31mm sebelumnya tetap disimpan sebagai referensi, bukan pasangan R3.
Jangan cetak V5 lama untuk rakitan baru.

Desain sebelumnya: **casing V5 dovetail + klik samping, tanpa palang**,
PCB bolong dipotong **105 x 50 mm**.
Susunan foto: USB Type-C kiri, antena LoRa kanan. Penyangga10 mm; pusat
USB24 mm dan antena25 mm dari permukaan dalam alas. Proyek KiCad:
[`hardware/base_real/base_real_case_v5_closed.kicad_pro`](hardware/base_real/base_real_case_v5_closed.kicad_pro).
Buka dalam aplikasi KiCad, buka PCB Editor, lalu tekan **Alt+3**.

[Panduan V5, gambar, STL/STEP dan Blender](hardware/base_real_case/dovetail_v5/README.md).
LoRa memakai STEP resmi Ebyte; ESP32 dan dudukan masih perkiraan. Ini
prototipe uji pas, belum terbukti sesuai hardware. Firmware tidak diubah.
V5 dipertahankan sebagai referensi sebelumnya, bukan casing siap untuk ukuran baru.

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

Untuk prototipe pendaki dan relay, environment `pendaki_real_ina219` dan
`relay_real_ina219` sekarang memakai
**3.350 mAh dari label baterai pengguna**, bukan hasil pengukuran kapasitas.
Pengguna mengonfirmasi kapasitas nominal baterai keduanya sama. Nilai ini hanya
acuan nominal sementara. Memasukkan 3.350 mAh tidak langsung menaikkan persen atau menandai
baterai penuh: `COULOMB_SESSION` baru aktif setelah `BAT FULL` diterima.

Untuk perkiraan cepat tanpa konfirmasi penuh, kedua environment INA219 mengaktifkan
`REAL_BATTERY_NCR18650B_REFERENCE=1`: kurva perkiraan dari grafik pengosongan
Panasonic NCR18650B pada 25 C dan beban 0,2C. **2,97 V tampil sekitar 3%**,
3,38 V sekitar 20%, 3,60 V sekitar 50%, dan 4,20 V 100%. Pemetaan tampilan
2,97 V = 20% sebelumnya sudah diganti. Label `RENDAH` di OLED pendaki tetap
mengikuti tegangan <=3,30 V atau persen <=5%; persentase kedua perangkat tetap
dikirim ke base. Relay memakai SDA21/SCL22 dan mengirim status sendiri setiap
30 detik sebagai `CSV_RELAY_BATTERY` serta baris `RELAY R101` di terminal base.
Titik kurva dibaca
secara perkiraan dari grafik sel pembanding, belum dikalibrasi untuk Hippo.
Ini bukan batas cutoff atau bukti kapasitas tersisa sebenarnya; sumber dan
rincian ada di [INA219_REAL.md](INA219_REAL.md).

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
4. **Tentukan kapasitas acuan.** Untuk prototipe pendaki dan relay, nilai nominal label
   `REAL_INA219_CAPACITY_MAH=3350.0f` dipakai sementara sesuai pilihan pengguna.
   Ini belum kapasitas terukur. Untuk kalibrasi, ganti dengan hasil pengujian
   kapasitas sel pada cutoff yang sesuai baterainya. Jika kapasitas belum
   diketahui, gunakan `0.0f`; persen tetap estimasi tegangan. Arus dan total mAh
   sesi tetap dicatat.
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

Semua node harus sama: kanal `70`, air data rate 2.4 kbps, baud UART 9600. Daya pancar `POWER_22` (22 dBm, maksimum), kecuali `pendaki_optimized` yang `POWER_17` (17 dBm) untuk mengurangi beban arus. Daya tidak harus sama antar-node.

### Optimized

| Parameter | Nilai | Keterangan |
|---|---|---|
| `LORA_MIN_SEND_GAP_MS` | 600 ms | Jeda antar-kirim pendaki; juga jeda forward `relay_optimized`. Di bawah ~500 ms RSSI rusak (-207 dBm). Hasil sapuan 25 Sep 2026, lihat TROUBLESHOOTING.md poin 12. |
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

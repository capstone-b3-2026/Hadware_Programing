# INA219 untuk portable dan relay real

Pencatatan tanpa laptop tersedia sebagai varian terpisah `pendaki_real_ina219_log`
dan `relay_real_ina219_log`: [panduan rekam otomatis setiap boot dan unduh log USB](BATTERY_LOG.md).
Varian biasa di dokumen ini tetap memakai counter RAM; varian `_log` menyalin
catatan sesi ke flash, tanpa memulihkan SOC atau meneruskan integral setelah reboot.

Folder utama: `C:\Users\Ammar\Documents\Capstone_2026\Hadware_capstone`.
Satu modul INA219 per perangkat, satu baterai Li-ion 1S per perangkat.
Tidak memakai MAX17048. Varian tanpa sensor tetap tersedia.

## Firmware yang dipilih

| Perangkat | Environment PlatformIO | Entry point |
| --- | --- | --- |
| Portable + INA219 | `pendaki_real_ina219` | `src/pendaki_real_ina219.cpp` |
| Relay + INA219 | `relay_real_ina219` | `src/relay_real_ina219.cpp` |
| Base penerima | `base_real` | `src/base_real.cpp` |
| Portable tanpa INA219 | `pendaki_real` | `src/pendaki_real.cpp` |
| Relay tanpa INA219 | `relay_real` | `src/relay_real.cpp` |

Default build tetap tiga varian tanpa INA219. Pilih environment baru secara
eksplisit. Setiap portable perlu `NODE_ID` unik; setiap relay `RELAY_ID` unik.
Entry point memakai aplikasi bersama di `include/pendaki_real_app.h` atau
`include/relay_real_app.h` agar GPS, SOS dan forwarding tidak memiliki dua salinan
yang mudah berbeda. Driver ada di `include/ina219_battery.h`, perhitungan mAh di
`include/real_battery_math.h`, konfigurasi di `include/ina219_config.h`.

Build saja, tanpa upload:

```powershell
pio run -j 2 -e pendaki_real_ina219 -e relay_real_ina219 -e base_real
```

Untuk upload setelah pemasangan diperiksa, pilih environment sesuai perangkat,
konfirmasikan COM yang benar lewat `pio device list`, baru gunakan. Langkah
memutus catu eksternal, memilih port, BOOT dan fallback executable PlatformIO ada
di [README: flash firmware real](README.md#flash-firmware-real).

```powershell
pio run -e pendaki_real_ina219 -t upload --upload-port COMx
pio device monitor --port COMx --baud 115200 --echo --eol LF --filter send_on_enter
```

Ganti `COMx` dengan port sebenarnya; untuk relay ganti environment menjadi
`relay_real_ina219`. Jangan upload kedua peran ke satu ESP32.

## Wiring papan tambahan di PCB bolong

Gunakan breakout INA219 lengkap dengan shunt, header dan terminal daya. Pasang
dengan spacer berisolasi/soket female; solder jalur daya dengan baik, jangan
mengandalkan kontak jumper longgar. Jalur VIN+/VIN- harus melewati shunt modul,
tidak boleh dihubung-singkat melalui pad PCB bolong atau kabel positif lama.
Ukuran PCB tambahan mengikuti modul dan ruang casing; tidak ada ukuran casing
yang diubah oleh firmware ini.

| Pin modul | Portable R7 | Relay R2 Waveshare Standard |
| --- | --- | --- |
| VCC / catu logika | TP3 +3V3 | TP3 +3V3 |
| GND | TP1 GND, sisi keluaran proteksi TP4056 | TP1 GND keluaran Waveshare |
| SDA | GPIO22, paralel SDA OLED | GPIO21 |
| SCL | GPIO23, paralel SCL OLED | GPIO22 |

Default INA219 `0x40`, OLED portable `0x3C`: berbeda alamat pada bus yang sama.
Semua pull-up I2C harus menuju 3,3 V. Jangan memanggil `Wire.begin(21,22)` di
portable; ini akan memindahkan bus OLED. Firmware memakai `Wire` yang sudah ada.
Pastikan label pin pada breakout yang dibeli cocok; VCC logika berbeda dari VIN+
dan VIN- terminal pengukuran.

Portable, sensor di kabel positif baterai sebelum TP4056:

```text
Baterai (+) ---- VIN+ [INA219 + shunt] VIN- ---- BAT+ TP4056
Baterai (-) --------------------------------- BAT- TP4056
INA219 GND ---------------------------------- OUT- / GND terlindungi
```

Relay, sensor di kabel positif baterai sebelum port baterai Waveshare:

```text
Baterai (+) ---- VIN+ [INA219 + shunt] VIN- ---- BAT+ PH2 Waveshare
Baterai (-) --------------------------------- BAT- RAW PH2 Waveshare
INA219 GND ---------------------------------- GND keluaran Waveshare / TP1
```

Kabel negatif lama tetap pada port baterai masing-masing. **Jangan menambahkan
jembatan BAT- mentah ke GND keluaran** yang melewati proteksi. VIN- bukan GND.
Jangan pasang pengukuran pada keluaran boost 5 V atau hanya cabang beban jika
ingin menghitung muatan masuk/keluar baterai. Semua jalur charge/discharge sel
harus melalui shunt; holder baterai kedua Waveshare tetap kosong.
Diagram mengikuti skema pengguna portable R7 dan relay R2 Waveshare Standard,
bukan skema DFRobot lama pada `hardware/relay_real_solar`.

Putus baterai, panel dan USB sebelum menyolder. Periksa polaritas, tidak ada
short, serta rating arus/daya shunt, kabel, terminal dan modul. Hindari memasok
ESP32 dari USB dan carrier bersamaan tanpa pemeriksaan backfeed.

## Apa yang dihitung

- Pembacaan dijadwalkan sekitar 10 Hz, tanpa menunggu ADC dengan `delay`.
  Driver memakai mode trigger, bus 12-bit, shunt rata-rata 128 sampel (~69 ms
  satu konversi gabungan), rentang shunt +/-320 mV. Log lokal sekitar 5 detik.
- Tegangan baterai adalah tegangan VIN+: bus VIN- ditambah drop shunt bertanda.
  Arus dihitung dari shunt 10 uV/LSB dibagi resistansi shunt sebenarnya. Register
  arus/daya yang membutuhkan register calibration tidak dipakai.
- Positif = baterai sedang melepas muatan; negatif = baterai menerima muatan.
  Ketika solar aktif, yang dibaca adalah arus bersih baterai, bukan arus panel.
- Trapezoid arus terhadap waktu menghasilkan mAh terpakai dan mAh masuk.
  Pergantian tanda dipisahkan agar jumlah charge/discharge tidak saling hilang.
- Saat kapasitas belum dikonfigurasi atau titik penuh belum dikonfirmasi, persen memakai
  kurva tegangan awal `VOLTAGE_ESTIMATE`. Ini bukan hasil fuel gauge dan dapat
  meleset saat mengisi, saat LoRa memancar, atau akibat suhu/jenis sel.
- `COULOMB_SESSION` baru aktif setelah kapasitas dikonfigurasi dan perintah lokal
  `BAT FULL` diterima. Tidak ada deteksi penuh otomatis dari tegangan saja.

Untuk prototipe pendaki dan relay, `REAL_BATTERY_NCR18650B_REFERENCE=1` memilih acuan
[datasheet Panasonic NCR18650B versi 13.11 R1](https://e2e.ti.com/cfs-file/__key/communityserver-discussions-components-files/196/Panasonic-NCR18650B-datasheet.pdf),
grafik **Discharge Characteristics (by rate of discharge)**, 25 C, garis 0,2C.
Ini menggantikan pemetaan tampilan 2,97 V = 20% yang tidak berasal dari grafik.

Sumbu mendatar grafik adalah muatan yang sudah dikeluarkan. Titik perkiraan
diubah menjadi sisa persen memakai `100 x (1 - Q / Q_akhir_grafik)`, dengan
ujung grafik sekitar 3.400 mAh. Tegangan titik dibulatkan ke 10 mV dan nilai
antar titik diinterpolasi linear. Angka 3.400 mAh ini hanya normalisasi gambar,
bukan hasil ukur baterai pengguna; kapasitas counter kedua perangkat memakai
3.350 mAh nominal label. Titik penuh 4,20 V dan titik kosong referensi 2,50 V.

| Tegangan referensi | Perkiraan sisa |
| --- | --- |
| 2,50 V | 0% |
| 2,67 V | 1% |
| 2,83 V | 2% |
| 2,94 V | 3% |
| 3,02 V | 4% |
| 3,08 V | 5% |
| 3,24 V | 10% |
| 3,38 V | 20% |
| 3,47 V | 30% |
| 3,53 V | 40% |
| 3,60 V | 50% |
| 3,69 V | 60% |
| 3,78 V | 70% |
| 3,87 V | 80% |
| 3,99 V | 90% |
| 4,04 V | 95% |
| 4,20 V | 100% |

Pada **2,97 V hasil interpolasi sekitar 3%**, OLED menampilkan
`Bat ~3% RENDAH`, dan paket baterai mengirim angka 3. Startup Serial mencetak
`BAT_CURVE_REFERENCE: NCR18650B 25C/0.2C graph estimate` untuk mengenali profil.
Relay memakai kurva yang sama dan mengirim persen/volt/status ke terminal base
setiap 30 detik melalui `RelayStatus` -> `CSV_RELAY_BATTERY` dan `RELAY R101`.
Pembacaan gagal tetap UNKNOWN pada keduanya. `COULOMB_SESSION` tetap mengikuti
counter muatan setelah konfirmasi penuh, bukan otomatis aktif karena kapasitas
sudah diisi.

Ini pembacaan perkiraan grafik beban konstan, bukan data uji mentah, kurva
tegangan tanpa beban (OCV), kalibrasi Hippo, atau batas aman pengosongan Hippo.
Arus beban sebenarnya, suhu, usia sel, dan pengisian dapat menggeser hasilnya.
Peringatan rendah tetap mengikuti tegangan <=3,30 V atau persen <=5. Firmware
tidak memutus beban otomatis; memetakan persen tidak memperbaiki catu yang drop.

Sampling/averaging tidak menjamin semua lonjakan arus tercatat tepat. Kalibrasi
dan uji durasi nyata tetap diperlukan sebelum mengklaim ketelitian tertentu.

## Konfigurasi dan kalibrasi

Ubah flag di environment INA219 masing-masing pada `platformio.ini`:

| Parameter | Awal | Makna |
| --- | --- | --- |
| `REAL_INA219_ADDRESS` | `0x40` | Alamat breakout |
| `REAL_INA219_SHUNT_OHMS` | `0.1f` | Asumsi modul bertanda R100; wajib periksa |
| `REAL_INA219_CURRENT_OFFSET_MA` | `0.0f` | Offset nol pada arah pembacaan shunt |
| `REAL_INA219_CURRENT_SIGN` | `1` | Konvensi tanda; wiring di atas menggunakan +1 |
| `REAL_INA219_CAPACITY_MAH` | `0.0f` | Belum diketahui; tidak mengaktifkan counter SOC |
| `REAL_INA219_CHARGE_EFFICIENCY` | `1.0f` | Asumsi awal efisiensi muatan, perlu kalibrasi |

Jangan menggunakan angka kapasitas pada label baterai sebagai hasil ukur.
Untuk prototipe pendaki dan relay, pengguna mengonfirmasi baterai keduanya
memiliki kapasitas nominal yang sama: **3.350 mAh dari label** sebagai acuan
sementara. `pendaki_real_ina219` dan `relay_real_ina219` memakai
`REAL_INA219_CAPACITY_MAH=3350.0f`. Kapasitas ini belum diverifikasi, sehingga
persen counter tetap perkiraan. Mengubah kapasitas tidak
otomatis menjalankan `BAT FULL` atau mengubah hasil estimasi tegangan 2,97 V.
Sesudah kapasitas nyata diketahui, **ganti** flag kapasitas yang sudah ada,
jangan menambah definisi kedua. Tambahkan flag lain bila dibutuhkan.
Bandingkan tegangan terhadap multimeter dan arus terhadap pengukuran seri/beban
terkontrol. Arah baterai tetap VIN+ seperti diagram; jangan memakai flag sign
untuk menutupi kabel daya yang salah. Uji kondisi mengisi dan memakai baterai.

### Contoh mengedit environment

**Angka 2.000 mAh di contoh berikut bukan hasil ukur baterai pengguna.** Gunakan
angka ini hanya jika pengujian kapasitas benar-benar menghasilkan 2.000 mAh;
jika belum diketahui, tetap gunakan `0.0f`. Resistansi/offset juga harus mengikuti
modul masing-masing. Ganti blok environment yang sudah ada, jangan menambahkan
section bernama sama atau mendefinisikan flag kapasitas dua kali.

```ini
[env:pendaki_real_ina219]
extends = env:pendaki_real
build_src_filter = -<*> +<pendaki_real_ina219.cpp>
build_flags =
    ${env:pendaki_real.build_flags}
    -D REAL_INA219_CAPACITY_MAH=2000.0f
    -D REAL_BATTERY_NCR18650B_REFERENCE=1
    -D REAL_INA219_SHUNT_OHMS=0.1000f
    -D REAL_INA219_CURRENT_OFFSET_MA=0.0f

[env:relay_real_ina219]
extends = env:relay_real
build_src_filter = -<*> +<relay_real_ina219.cpp>
build_flags =
    ${env:relay_real.build_flags}
    -D REAL_INA219_CAPACITY_MAH=2000.0f
    -D REAL_BATTERY_NCR18650B_REFERENCE=1
    -D REAL_INA219_SHUNT_OHMS=0.1000f
    -D REAL_INA219_CURRENT_OFFSET_MA=0.0f
```

`NODE_ID` di `[env:pendaki_real]` dan `RELAY_ID` di `[env:relay_real]` tetap
diwarisi. Parameter di atas dimasukkan pada environment INA219, bukan mengubah
alamat/pin OLED atau LoRa. Sesudah mengedit, build lalu upload hanya perangkat
yang bersangkutan, kemudian periksa nilai startup `shunt=... capacity=...`.

### Langkah kalibrasi sensor dan kapasitas

1. Pastikan wiring benar, status `OK`, shunt benar (R100 = 0,1 ohm, R010 =
   0,01 ohm) dan baterai 1S. Jangan mulai dari tebakan kapasitas label.
2. Bandingkan volt log dengan multimeter VIN+ terhadap GND sensor saat proteksi
   aktif. Tidak ada parameter koreksi tegangan di driver saat ini. Selisih besar
   perlu pemeriksaan ground, kabel, suplai dan alat; mengubah nilai shunt tidak
   mengkalibrasi tegangan bus.
3. Untuk arus, multimeter dipasang **seri** dan menggunakan rentang/fuse sesuai;
   jangan memasang meter mode arus paralel ke baterai. Gunakan beban stabil dan
   ambil rata-rata beberapa log, karena ESP32/LoRa dapat menarik arus berdenyut.
4. Jika offset dapat dianggap kecil, mulai dengan `OFFSET_MA=0.0f` dan gunakan
   `R_baru = R_lama x I_log / I_referensi`. Misal 0,1 ohm, log 105 mA dan
   referensi 100 mA menghasilkan 0,105 ohm. Build/flash ulang dan periksa pada
   beban kedua. Ini contoh hitungan, bukan nilai koreksi yang sudah terukur.
5. Untuk kalibrasi skala **dan** offset dua titik, gunakan dua beban stabil dengan
   offset konfigurasi awal nol dan arah tanda default +1. Catat pasangan
   `(I_ref1, I_log1)` dan `(I_ref2, I_log2)` dalam mA, dengan `I_ref2 > I_ref1`:

   ```text
   k = (I_log2 - I_log1) / (I_ref2 - I_ref1)
   R_baru = R_lama x k
   OFFSET_baru_mA = I_log1 / k - I_ref1
   ```

   Masukkan keduanya sekaligus dan flash ulang. Harus `k > 0`; hasil tidak masuk
   akal berarti pemeriksaan wiring, referensi dan kestabilan beban perlu diulang.
   Jangan mengambil titik nol dari perangkat idle: ESP32 dan LoRa masih memakai
   arus. Offset tidak wajib diubah tanpa pengujian yang benar.
6. Ukur kapasitas sel menggunakan pengujian kapasitas dengan cutoff sesuai
   baterai. Masukkan hasilnya pada `REAL_INA219_CAPACITY_MAH` masing-masing.
   Prototipe pendaki dan relay memakai acuan nominal label 3.350 mAh seperti di atas;
   jika kapasitas belum diketahui, gunakan 0. Tegangan/arus/total mAh tetap dapat
   dibaca. Counter persen membutuhkan kapasitas >0 dan konfirmasi `BAT FULL`.
   Kapasitas yang terpakai dari penuh hingga
   perangkat berhenti juga bergantung cutoff dan karakteristik beban.
7. Setelah build/flash parameter final, isi hingga charger benar-benar selesai,
   lalu jalankan perintah serial di bawah. Buka akses serial tanpa memasok 5 V
   USB paralel ke carrier; ikuti penjelasan catu pada README. Jangan menghitung
   arus saat sensor mati sebagai arus nol. Catatan sesi baru dimulai setelah boot.

Serial Monitor 115200, akhiran baris LF atau CRLF:

```powershell
pio device monitor --port COMx --baud 115200 --echo --eol LF --filter send_on_enter
```

`COMx` adalah port perangkat asal, bukan base. Filter mengirim satu baris setelah
Enter. Ketik perintah berikut **di monitor serial**, bukan sebagai perintah
PowerShell; kirim satu per satu:

```text
BAT HELP
BAT FULL
BAT RESET
```

`BAT FULL`: operator harus memastikan pengisian benar-benar selesai. Firmware
juga mensyaratkan kapasitas >0, sensor segar dan 4,10..4,25 V; ini pemeriksaan
kewajaran, bukan pembuktian baterai sudah penuh. Counter sesi mulai dari 100%.
`BAT RESET`: membuang titik penuh dan total sesi; kembali estimasi tegangan
setelah sampel berikutnya. Perintah lokal ini tidak dikirim dari base/dashboard.
Perintah bench SOS serial lama tidak boleh diaktifkan pada varian INA219 agar
parser tidak berebut input; tombol SOS fisik tetap memakai konfigurasi real.

Indikator hasil:

| Hasil monitor | Arti / langkah |
| --- | --- |
| `BAT_FULL_ACCEPTED` lalu `COULOMB_SESSION` | Acuan 100% untuk sesi saat ini diterima |
| `BAT_FULL_REJECTED` | Periksa kapasitas >0, status segar dan volt 4,10..4,25 V |
| `VOLTAGE_ESTIMATE` | Belum ada acuan penuh yang valid; persen berdasarkan kurva awal |
| Arus positif, `used_mAh` bertambah | Baterai memasok arus bersih |
| Arus negatif, `charged_mAh` bertambah | Baterai menerima arus bersih |
| `BAT_RESET` | Acuan penuh dan kedua total sesi dihapus; sampel berikutnya estimasi tegangan |

Uji pemakaian dan pengisian, bandingkan log beberapa menit, lalu cocokkan hasil
dengan pengujian kapasitas/durasi nyata. Jangan mengklaim akurasi persen tertentu
hanya karena satu titik tegangan/arus cocok. Angka efisiensi muatan awal 1,0 adalah
asumsi; sesuaikan hanya bila ada pengujian yang mendukung.

Counter **tidak dipulihkan dari NVS** karena arus saat sensor/perangkat mati tidak
diketahui. Sesudah reboot kembali estimasi tegangan, bukan memulihkan angka lama
seolah-olah tetap tepat. Sensor error atau jeda >5 detik membatalkan titik penuh;
kalibrasikan ulang jika ingin kembali counter. Untuk pengukuran pengisian relay
yang terus berjalan saat perangkat mati diperlukan rancangan catu/monitor lain.

## Data yang terlihat

Contoh data tiruan, bukan hasil ukur hardware:

```text
BAT_INA219,PORTABLE,OK,3.810,100.00,62,VOLTAGE_ESTIMATE,used_mAh=0.0000,charged_mAh=0.0000
```

Sesudah prefix: role, state, volt, mA bertanda, persen estimasi, metode,
total mAh terpakai, total mAh masuk. Tidak tersedia: `-`, bukan 0% palsu.

- Portable: persen masuk field `batteryPct` pada GPS/SOS, tampil di OLED bersama
  V/mA. Base menerima persen melalui `CSV_DATA` yang sudah ada.
- Relay: persen, volt, status dan usia sampel dikirim tiap 30 detik dengan
  `RelayStatus`, terlihat di terminal `base_real` sebagai `CSV_RELAY_BATTERY`
  dan teks `RELAY R101 | Baterai ... | Tegangan ...`. Tidak menjadi data pendaki.
- Arus, metode dan total mAh saat ini ada di Serial Monitor **perangkat asal**;
  belum ditambahkan ke payload base. Tidak ada integrasi web baru.
- Frame tetap 81 byte. GPS latest-wins, SOS ACK dari base dan urutan prioritas
  ACK > SOS > GPS > status baterai tetap dipakai.

## Penanganan kegagalan dan validasi

Alamat tidak merespons -> `NO_DEVICE`; transaksi gagal -> `IO_ERROR`; konversi
tidak selesai -> `STALE`; konfigurasi berbeda, overflow/saturasi shunt atau
tegangan di luar 2,5..4,5 V -> `INVALID`. Driver mencoba kembali setelah 10 detik.
GPS/SOS/forwarding tetap berjalan. Kegagalan NVS boot relay menonaktifkan status
buatan relay itu sendiri, tetapi tidak menghentikan penerusan paket lain.

Tes host memakai driver dan aplikasi nyata dengan Wire/UART/GPS/OLED tiruan:
`test_ina219.cpp`, `test_ina219_app.cpp`, serta regresi protokol/radio/base/serial.
Build dan tes tidak membuktikan wiring, akurasi arus, ketahanan baterai, atau RF
fisik. Belum ada flashing atau pengukuran hardware untuk fitur INA219 ini.

Verifikasi kode 25 Oktober 2026: lima environment (`pendaki_real`,
`pendaki_real_ina219`, `relay_real`, `relay_real_ina219`, `base_real`) build SUCCESS;
1.153 assertion C++ dan 9 tes Python/parser lulus. Regresi memakai parser dashboard
secara read-only. Tidak ada perubahan frontend/backend atau push GitHub.

Referensi teknis:
- [TI INA219 datasheet](https://www.ti.com/lit/ds/symlink/ina219.pdf)
- [Adafruit INA219 wiring](https://learn.adafruit.com/adafruit-ina219-current-sensor-breakout/wiring)
- [Adafruit INA219 addressing/assembly](https://learn.adafruit.com/adafruit-ina219-current-sensor-breakout/assembly)

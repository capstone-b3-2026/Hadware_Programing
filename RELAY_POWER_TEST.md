# Uji daya relay SiLacak (C-501, Subbab 5.7)

| Skenario | Environment PlatformIO | Kondisi yang dicatat |
|---|---|---|
| Menunggu RX | `relay_power_rx` | Radio normal, portable tidak memancar ke relay. Mode ini menahan semua TX relay, termasuk status baterai. Catat temperatur awal/akhir. |
| Menerima dan forwarding | `relay_power_forward` | Jalankan portable, relay, dan base. Catat interval paket serta rute yang benar-benar diterima base. Sensor kedua dapat mengukur tegangan suplai relay. |
| Baterai tanpa surya | `relay_power_battery` | Mulai dengan kondisi baterai tercatat. Cabut panel, charger, dan USB relay. Jalankan trafik representatif dan simpan log penerimaan base selama sesi. |
| Operasi dengan surya | `relay_power_solar` | Panel dan MPPT terhubung. Jalankan trafik representatif sepanjang periode yang mencakup siang dan malam. Pakai 24 jam jika mengikuti target rekap C-501. Catat cuaca dan bayangan. |

## Persiapan dan wiring

- INA219 baterai tetap pada SDA GPIO21, SCL GPIO22, VCC 3V3, dan GND pada GND keluaran yang sesuai skema. Alamat default `0x40`. Pasang shunt di jalur positif baterai sebelum port baterai MPPT, dengan VIN+ ke baterai dan VIN− ke BAT+ MPPT. Lihat [wiring relay dan kalibrasi](INA219_REAL.md).
- Untuk membaca beban MPPT secara terpisah, pasang INA219 kedua pada positif **keluaran 5 V MPPT ke relay**. VIN+ ke 5 V MPPT, VIN− ke jalur VIN/5 V relay. VCC sensor tetap 3V3, SDA/SCL berbagi bus, GND ke GND keluaran. Set alamat berbeda (`0x41` di kode, biasanya jumper A0 pada breakout yang sesuai). Pastikan alamat dan nilai shunt dengan modul yang dipakai. Kalibrasi opsional melalui `RELAY_POWER_LOAD_ADDR`, `RELAY_POWER_LOAD_SHUNT_OHMS`, dan `RELAY_POWER_LOAD_OFFSET_MA`.
- Kedua sensor mengukur tegangan di sisi VIN+ masing-masing. Mode FORWARD/SOLAR menandai sensor keluaran yang absen sebagai `NO_DEVICE`. Data baterai tetap direkam. Saat panel aktif, arus bersih baterai dapat kecil meskipun relay bekerja. Pakai sensor keluaran atau alat ukur daya pada keluaran yang sama untuk menghitung energi beban.
- Sebelum sesi panjang, uji 5 menit. Bandingkan tegangan dan arus sensor dengan alat ukur pembanding, cek ruang flash dengan `LOG STATUS`, lalu pastikan sesi dapat diunduh. Setiap boot membuat file baru, termasuk boot dari USB. Simpan ID sesi sebelum berpindah skenario. Sediakan ruang untuk uji 24 jam dan file lama yang masih diperlukan.

## Flash, uji, dan unduh

Jalankan dari folder `Documents\Capstone_2026\Hadware_capstone`. COM6 adalah contoh. Lihat `pio device list` dan pilih port ESP32 relay. Tutup monitor serial sebelum upload.

```powershell
pio device list
pio run -e relay_power_forward -t upload --upload-port COM6 -j 2
```

Pilih satu environment relay dari tabel untuk setiap sesi. Untuk pengambilan data yang diwajibkan melalui relay, portable memakai `pendaki_uji_data_via_relay` (atau `pendaki_uji_gps_via_relay` untuk GPS setiap paket) dan base memakai `base_uji_relay`. Gunakan satu relay R101. Base uji menolak GPS/SOS langsung sebelum memperbarui data dan membuat ACK. Verifikasi `CSV_LINK` memuat R101 dan lakukan pemeriksaan relay mati/menyala dalam [panduan uji portable](PORTABLE_TEST.md) sebelum sesi utama. Kode operasional setelah uji tetap `pendaki_real_ina219`, `relay_real_ina219`, dan `base_real`, dengan jalur langsung tetap diizinkan.

Matikan dan pisahkan catu USB relay sebelum menjalankan sesi dari sumber yang ditentukan. File mulai otomatis saat relay dinyalakan.

1. Catat waktu mulai, sumber catu, tegangan awal, konfigurasi radio, interval pengiriman, dan temperatur yang terlihat pada alat ukur. Jika sudah ada alat ukur temperatur, gunakan titik ukur yang sama pada semua sesi.
2. Untuk FORWARD/BATTERY/SOLAR, simpan log base yang menunjukkan paket dengan rute relay, misalnya baris `CSV_LINK` berisi `R101:...`. Jalankan `pio device monitor --port COM5 --baud 115200 --filter log2file` pada base jika port bebas. Jika dipakai dashboard, gunakan hasil log atau ekspor dari aplikasi yang menyimpan rute.
3. Catat waktu akhir dan alasan berhenti. Untuk pengukuran dari baterai, ikuti batas operasi/proteksi sel dan rangkaian. Jika menggunakan `LOG STOP` saat uji, kirim lewat UART dengan catu uji tetap pada konfigurasi semula. Jika daya dimatikan, gunakan checkpoint terakhir dan catat kemungkinan sekitar satu menit ekor sesi belum tersimpan.
4. Pisahkan baterai/panel sesuai isolasi catu sebelum menyambung kembali USB. Dari daftar, pilih ID **sesi yang tadi dijalankan**. Boot USB dapat membuat satu sesi baru dengan ID berbeda.

```powershell
python -m pip install -r tools/requirements.txt
python tools/battery_log_usb.py --port COM6 list
python tools/battery_log_usb.py --port COM6 download --id 7 --output data/relay_forward_007.csv
python tools/relay_power_report.py summary data/relay_forward_007.csv
```

ID 7 dan nama file di atas hanya contoh. Pengunduh memeriksa panjang file dan CRC32. Jangan menjalankan upload filesystem atau format flash untuk mengambil data. Simpan CSV mentah bersama catatan kondisi uji. Contoh perintah isian manual:

```powershell
python tools/relay_power_report.py note data/relay_observations.csv --scenario FORWARD --relay-id 101 --session-id 7 --phase start --temp-c 29.5 --temp-at radio --weather "berawan" --notes "Contoh. Ganti dengan kondisi aktual."
```

Gunakan `--phase observation` untuk kondisi selama sesi dan `--phase end` untuk berhenti. Waktu catatan adalah waktu perintah dijalankan. Jika memasukkan catatan belakangan, tuliskan waktu observasi sebenarnya di `--notes`.

## Memulai uji dengan panel

1. Flash relay dengan `relay_power_solar`. Ganti `COM_RELAY` pada contoh dengan port USB relay yang benar, bukan port Bluetooth atau base.

   ```powershell
   pio device list
   pio run -e relay_power_solar -t upload --upload-port COM_RELAY -j 2
   pio device monitor --port COM_RELAY --baud 115200
   ```

2. Saat pemeriksaan melalui USB, pastikan `RELAY_POWER_TEST,SOLAR,R101` muncul, `LOG STATUS` menunjukkan `mounted=1,active=1`, dan pembacaan baterai `BAT_INA219,RELAY,OK,...`. Sesi pemeriksaan USB ini berbeda dari sesi panel. Jika hanya ada satu INA219 pada baterai, kolom sensor beban `load_state=NO_DEVICE` memang belum terukur; baterai `NO_DEVICE` berarti pengukuran utama belum berjalan dan perlu diperbaiki sebelum sesi.
3. Matikan rangkaian dan pisahkan USB ESP32/charger lain. Hubungkan panel ke input surya MPPT sesuai polaritas modul, baterai melalui INA219 ke port baterai MPPT sesuai wiring, dan keluaran 5 V MPPT ke suplai relay. Pertahankan jalur proteksi/ground sesuai wiring. Nyalakan dari rangkaian tersebut: logger membuat sesi SOLAR baru secara otomatis.
4. Jalankan portable dan base agar relay meneruskan trafik selama uji. Base boleh terhubung USB laptop untuk menyimpan bukti rute. USB catu ESP32 relay tetap dilepas selama sesi panel. Catat waktu mulai sebenarnya, tegangan/kondisi awal baterai, posisi panel, cuaca, dan bayangan.
5. Lakukan pilot sekitar 5 menit, lalu unduh sesi pilot untuk memastikan kolom baterai valid dan rute base memuat R101. Setelah itu mulai sesi utama dengan boot baru. Untuk rekap operasi harian, gunakan satu periode 24 jam yang mencakup siang dan malam; catat jika perangkat mati, di-reset, atau panel/baterai dilepas.
6. Setelah sesi, matikan/pisahkan catu uji sesuai wiring sebelum USB dipasang untuk ekspor. Gunakan `list`, lalu unduh ID sesi SOLAR yang dijalankan dari panel; jangan memilih sesi USB hanya karena ID-nya paling akhir. Jangan format flash.

Pada INA219 baterai, arus positif berarti baterai menyuplai sistem dan arus negatif berarti pengisian bersih. Ketika panel menyuplai beban sepenuhnya, arus baterai dapat mendekati nol. `used_mAh`/`batt_out_wh` mencatat energi atau muatan keluar baterai, sedangkan `charged_mAh`/`batt_in_wh` mencatat yang masuk. Pembacaan ini tidak mengukur seluruh produksi panel atau efisiensi MPPT; satu sensor di baterai tidak bisa memisahkan daya panel dari daya yang langsung dipakai beban. Persentase baterai tetap estimasi dan bukan satu-satunya bukti panel mengisi.

## Membaca hasil dan waktu radio

- Logger menyimpan ringkasan per menit di flash. Daya dihitung dari pasangan sampel INA219 sekitar 10 Hz, dengan integrasi trapesium pada interval valid hingga 500 ms. Arah arus positif berarti keluar dari sumber yang diukur; nilai negatif di jalur baterai berarti pengisian bersih. Energi keluar dan masuk dipisahkan. Saat arus berbalik arah, integral dipisah pada perkiraan titik nol.
- Ringkasan memberi energi Wh, V/I rata-rata, dan daya rata-rata bertanda pada **durasi tercakup**. Bandingkan cakupan dengan durasi sesi. Interval sensor bermasalah tetap ditandai dan energi pada interval tersebut tidak diisi. `batt_min_v` dan `load_min_v` adalah minimum pada sampel yang berhasil, sehingga lonjakan singkat perlu diukur dengan osiloskop pada rel catu yang diperiksa.
- Gunakan `rx_gps` dan `forward_gps_queued` untuk laju paket di sisi relay. Entri `TX_UART_QUEUED` berarti paket diterima buffer UART ESP32. Log base dengan rute relay diperlukan untuk membuktikan paket sampai. Waktu antrean dihitung sejak relay memasukkan paket ke antrean hingga enqueue UART, termasuk penundaan penerusan terjadwal.
- `aux_low_ms` adalah total perkiraan waktu AUX rendah dari polling. `aux_gap_count` mencatat selang polling yang melebihi 25 ms. Untuk mengukur **panjang RX/TX pada UART**, rekam TXD/RXD E220 dan AUX dengan logic analyzer. Untuk **airtime RF**, gunakan alat tangkap RF dengan acuan awal/akhir burst. AUX sendiri menggambarkan kondisi sibuk modul yang bisa berasal dari RX atau TX.
- Mode FORWARD mencetak penanda `RX_DECODED`, `TX_UART_QUEUED`, dan tepi AUX ke serial. Untuk menangkap setiap penanda selama relay ditenagai baterai, gunakan adaptor serial 3,3 V **receive-only** (RX adaptor ke TX0 relay dan GND catu yang sesuai, jalur daya adaptor terlepas). Gunakan monitor 115200 dengan `log2file` pada port adaptor. Data agregat tersimpan di flash walau tidak menangkap serial. `trace_lost` menunjukkan baris jejak yang tidak bisa dimasukkan ke buffer serial.
- Jalankan alat di bawah untuk mengekspor jejak. Cocokkan hanya paket GPS dengan node ID, boot ID, urutan, dan ID relay pada `CSV_LINK`. Nilai 0 berarti tidak ditemukan dalam log base yang diberikan; cakupan waktu kedua log perlu diperiksa.

```powershell
python tools/relay_power_report.py trace data/relay_serial.log --base-log data/base_serial.log --output data/relay_radio_trace.csv
```

Setelah selesai dan semua data disalin, varian operasionalnya `relay_real_ina219`.

# Log baterai otomatis setiap boot, diambil lewat USB

**Khusus pengujian baterai**, bukan pengganti firmware operasional. Portable memakai
`pendaki_real_ina219_log`, relay memakai `relay_real_ina219_log`. Setelah uji,
kembali ke `pendaki_real_ina219` / `relay_real_ina219` tanpa akhiran `_log`.
Base tetap `base_real`; protokol LoRa 81 byte tidak diubah.

Folder utama: `C:\Users\Ammar\Documents\Capstone_2026\Hadware_capstone`.
Salinan OneDrive tidak disinkronkan otomatis.

## Perilaku revisi terbaru

- **Setiap boot langsung membuat file baru dan mulai merekam. Tidak perlu LOG ARM.**
  Mati → hidup membuat sesi baru; file sebelumnya tidak ditimpa, digabung, atau
  dihapus. Tidak ada pemulihan integral arus selama perangkat mati.
- **Boot dari USB juga membuat sesi baru.** ESP32 tidak mengetahui sumber catu.
  Sesi USB jangan dianggap hasil uji baterai. Matikan dan pisahkan sumber baterai/
  panel sesuai isolasi catu PCB sebelum pengambilan data melalui USB.
- Sampling/integrasi INA219 tetap sekitar 10 Hz. **Catatan CSV ditulis setiap
  60 detik**, serta saat mulai/berhenti atau status/metode berubah. Menurunkan
  frekuensi simpan tidak menurunkan frekuensi perhitungan arus.
- Flash internal memakai LittleFS, tanpa microSD, Wi-Fi atau Bluetooth.
  Penulisan flash tetap menambah sedikit konsumsi dan dapat menunda loop;
  dampak sebenarnya pada RF/GPS perlu diuji.
- Filesystem yang gagal dipasang hanya disiapkan otomatis jika seluruh byte
  partisi `spiffs` terbukti masih kosong (`0xFF`). Area tidak kosong atau gagal
  dibaca **tidak diformat otomatis**, agar data lama tidak terhapus.
- Maksimal 64 sesi, `/battery_001.csv` sampai `/battery_064.csv`.
  Saat batas file atau ruang tercapai, logger berhenti dengan error,
  bukan menghapus file lama. Penghapusan hanya melalui perintah pengguna.
- Tabel partisi default 4 MB dipertahankan. Area filesystem nominal
  `0x160000` = 1.375 MiB; sisa 64 KiB disisakan untuk pengelolaan filesystem.
  Periksa `free_bytes` melalui LOG STATUS.
- LOG STOP menghentikan sesi saat ini sampai reboot berikutnya. Pengunduh Python
  mengirim LOG STOP pada koneksi yang sama sebelum membaca file.

Ini menggantikan rancangan lama dengan penjadwalan LOG ARM satu boot. Pesan
`BAT_LOG_ARMED_NEXT_BOOT` menunjukkan firmware lama, sehingga perlu flash ulang.

## Perkiraan ruang dan pilihan satu/dua menit

Perkiraan konservatif 100–150 byte per baris normal, belum termasuk metadata,
header per sesi dan catatan tambahan ketika sensor berubah status:

| Interval simpan | Baris normal / hari | Data perkiraan / hari |
|---|---:|---:|
| 1 menit, default | 1.440 | 144–216 KB |
| 2 menit | 720 | 72–108 KB |

Ini perkiraan ukuran CSV, bukan hasil uji pemakaian filesystem berhari-hari.
Dengan 1 menit, satu uji 24 jam umumnya jauh di bawah ruang nominal; banyak
sesi pendek atau error yang sering berubah menambah penggunaan. Batas 64 sesi
tetap berlaku sekalipun masih tersedia ruang kosong.

Interval ada pada dua environment `_log` dalam platformio.ini:

```ini
-D REAL_BATTERY_LOG_INTERVAL_MS=60000UL
```

Untuk 2 menit, ganti menjadi `120000UL` lalu build/flash ulang varian uji.
Interval memengaruhi jumlah detail dan ekor yang bisa hilang saat daya putus.

## 1. Flash sebelum mulai pengujian

```powershell
cd C:\Users\Ammar\Documents\Capstone_2026\Hadware_capstone
pio device list
pio run -e pendaki_real_ina219_log -t upload --upload-port COM6 -j 2
```

Relay memakai `relay_real_ina219_log` dengan port relay. COM6 hanya contoh.
Tutup Serial Monitor sebelum flash. Firmware revisi ini harus di-flash ulang
untuk mengganti versi yang sebelumnya masih memerlukan LOG ARM.
Tidak perlu uploadfs atau erase untuk memakai perekam.

Penyiapan pertama boleh melalui USB, dengan catu baterai/panel dipisahkan sesuai
rancangan PCB. Boot USB penyiapan menghasilkan file sendiri; catat ID-nya agar
tidak tertukar dengan sesi uji dari baterai.

```powershell
pio device monitor --port COM6 --baud 115200 --echo --eol LF --filter send_on_enter
```

Ketik di Serial Monitor, bukan PowerShell:

```text
LOG STATUS
LOG LIST
```

Hasil yang diharapkan: `mounted=1,active=1,id=...,auto_start=1,period_ms=60000`.
Portable menampilkan `LOG REC #<id>` pada OLED.
Serial mencetak `BAT_LOG_STARTED,<id>,period_ms=60000`.
Jika sensor tidak OK, file dapat terbentuk tetapi belum menghasilkan pengukuran
baterai yang valid. Cocokkan volt dengan multimeter dan pastikan shunt sesuai.

Jika filesystem tidak bisa dipasang padahal sudah berisi data, pertahankan
datanya untuk pemeriksaan. LOG FORMAT ERASE hanya untuk penghapusan sengaja;
perintah tersebut menghapus seluruh filesystem dan bukan langkah normal uji.

## 2. Mulai uji dari baterai saja

1. Isi baterai penuh. Catat identitas baterai/perangkat, konfigurasi sensor,
   waktu mulai, dan kriteria penghentian sesuai baterai/proteksi.
2. Matikan seluruh catu dan cabut USB. Panel surya dan charger tidak terhubung
   selama uji pengosongan. Pastikan semua arus baterai melewati shunt INA219
   sebelum konverter.
3. Nyalakan dari baterai. Perekaman langsung dimulai dalam file baru.
   Tidak perlu LOG ARM, BAT RESET, BAT FULL, atau koneksi laptop.
4. Jalankan SiLacak dengan beban normal. Untuk relay, aktifkan portable pengirim
   dan base penerima agar trafik mewakili penggunaan sebenarnya.
5. Jika dimatikan lalu dihidupkan, otomatis dibuat sesi baru dengan penghitung
   dari nol. Uji penuh sebaiknya satu sesi tanpa restart.

Merekam kapasitas tidak membutuhkan angka 3.350 mAh dianggap benar.
`used_mAh` berasal dari integrasi arus dan tidak dibatasi kapasitas nominal.
Persen tetap perkiraan; firmware ini tidak memutus beban pada 0% dan bukan
alasan mengosongkan sel ke 0 V.

## 3. Mengambil data sesudah pengujian

Matikan baterai/panel lalu sambungkan USB dengan isolasi catu PCB yang benar.
Boot USB membuat file baru, sedangkan sesi baterai sebelumnya tetap ada.
Jangan menghapus atau memformat filesystem ketika mengambil data.

Tutup Serial Monitor/ingest dashboard yang memakai port sama:

```powershell
python -m pip install -r tools/requirements.txt
python tools/battery_log_usb.py --port COM6 list
```

Contoh daftar tiruan:

```text
BAT_LOG_FILE,1,45200,0
BAT_LOG_FILE,2,240,1
BAT_LOG_LIST_END
```

Kolom setelah prefix: ID, byte file, dan aktif (0/1).
Pada contoh, ID 1 adalah sesi sebelumnya; ID 2 sedang merekam boot USB.
Pilih ID yang sesuai pengujian, jangan otomatis memilih file terbaru.

```powershell
python tools/battery_log_usb.py --port COM6 download --id 1 --output data/uji_baterai_01.csv
python tools/battery_log_usb.py summary data/uji_baterai_01.csv
```

Pengunduh otomatis mengirim LOG STOP untuk menutup sesi saat ini, kemudian
mengambil ID yang dipilih tanpa reset/reopen. Isi file lama tidak diubah.
ID, offset, ukuran dan CRC32 diperiksa; unduhan terpotong memakai akhiran
`.csv.part` dan tidak dinyatakan lengkap. Nama lokal yang sudah ada tidak ditimpa.
File ESP32 tidak dihapus setelah diunduh. ESP32 bukan flashdisk USB.
Driver tertentu dapat menyebabkan reset ketika port dibuka; boot baru tetap
menjadi file terpisah dan dibatasi seperti sesi lainnya.

## Kolom dan batas hasil

CSV memuat uptime_ms, elapsed_ms, event, role, state, voltage_v, current_mA,
battery_pct, method, used_mAh, charged_mAh, gap_count.
Waktu adalah durasi ESP32, bukan jam kalender. Volt/arus/persen kosong jika
sensor tidak OK. Event mencakup START, DATA, GAP, STOP dan STORAGE_FULL.

Arus positif berarti keluar baterai, negatif berarti masuk. Total keluar dan
masuk dipisahkan. Jeda >5 detik, sensor gagal atau startup terlalu lama ditandai
sebagai gap; arus yang tidak teramati tidak ditebak. Nilai volt/arus di CSV adalah
cuplikan, bukan rata-rata semenit; penghitung mAh tetap mengintegrasikan sampel
sekitar 10 kali/detik. Jangan menghitung kapasitas dari satu cuplikan arus saja.

Daya mati mendadak dapat meninggalkan **sekitar satu menit terakhir belum
tersimpan**, atau lebih ketika ada stall/error penulisan. Baris akhir yang
terpotong dipertahankan dalam unduhan mentah dan diabaikan pada ringkasan.
Tanpa STOP, waktu mati/tegangan cutoff persis tidak diketahui.
Hasil adalah muatan terpakai sampai catatan terakhir, bukan otomatis kapasitas
penuh sel atau kalibrasi persen. Pengisian selama uji, gap, shunt dan batas
penghentian harus ditinjau.

## Perintah dan kembali ke firmware operasional

LOG HELP, LOG STATUS, LOG LIST, LOG STOP, LOG READ <id>, LOG DELETE <id>,
LOG FORMAT ERASE. READ/DELETE/FORMAT ditolak selama merekam atau mengekspor;
STOP dahulu. LOG ARM/DISARM lama hanya memberi penjelasan mode otomatis.

Sesudah CSV diunduh dan diperiksa, flash kembali kode awal tanpa `_log`:

```powershell
pio run -e pendaki_real_ina219 -t upload --upload-port COM6
pio run -e relay_real_ina219 -t upload --upload-port COMx
```

Gunakan port masing-masing perangkat. INA219 tetap membaca baterai pada varian
operasional, tetapi penyimpanan flash dan perintah LOG tidak diaktifkan.

## Validasi

Pemeriksaan 17 November 2026: tujuh environment real/INA219/logger build SUCCESS;
2.987 assertion C++ dan 16 tes Python lulus. Partisi logger dibandingkan identik
dengan varian INA219 biasa. Revisi otomatis interval 60 detik ini belum di-flash
pada perangkat fisik dalam pemeriksaan ini.

Tes memakai capture, adapter flash, ekspor USB dan aplikasi INA219 yang sama
dengan firmware, dengan filesystem/periferal tiruan. Memeriksa file baru setiap
boot, file lama tidak berubah, inisialisasi hanya partisi kosong, berhenti ketika
penuh, gap, CRC, penutupan sebelum unduh dan parsing ekor terpotong.
Build digital tidak membuktikan akurasi INA219 atau ketahanan brownout fisik.

Lakukan uji pendek baterai 5 menit → matikan → boot USB → daftar → unduh terlebih
dahulu. Pastikan sensor OK dan used_mAh bertambah sebelum uji panjang.

Rujukan: [LittleFS](https://github.com/littlefs-project/littlefs).

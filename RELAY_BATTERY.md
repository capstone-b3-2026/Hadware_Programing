# Status baterai relay real

Environment yang dipakai saat ini: `relay_real` dan `base_real`.
Driver MAX17048 sudah dihapus atas permintaan pengguna. Setelah pemilihan INA219,
tersedia environment terpisah `relay_real_ina219` dan `pendaki_real_ina219`.
Lihat [INA219_REAL.md](INA219_REAL.md) untuk wiring, build dan kalibrasi.
`relay_real` tetap varian tanpa sensor; pilihan default tidak diubah otomatis.

`relay_real` tetap meneruskan GPS dan SOS tanpa I2C atau pengukuran baterai sendiri.
Tidak ada angka persentase palsu. Pin LoRa tidak berubah. Penggunaan sensor baru
tidak mengharuskan perubahan frontend/backend dashboard.

## Bagian generik yang tetap tersedia

- Jenis paket `RelayStatus=4`, ukuran 81 byte; format GPS/SOS real v2 tetap sama.
- Penerusan status melalui relay, dedup boot/sequence dan prioritas GPS/SOS.
- Base menampilkan `CSV_RELAY_BATTERY` serta baris terminal `RELAY R...`.
- Sumber relay tidak dianggap pendaki; ID dan state dipisahkan dari tracker.
- Nilai tidak tersedia memakai `-`/unknown, bukan 0% atau 0 V.

Varian `relay_real_ina219` menghasilkan status sendiri setelah sensor dipasang.
Contoh status pada tes berasal dari periferal/data tiruan; belum pengujian fisik.

## Konfigurasi prototipe INA219 saat ini

`[env:relay_real_ina219]` pada `platformio.ini` memakai kapasitas nominal
**3.350 mAh**, sama dengan pendaki sesuai konfirmasi pengguna, serta
`REAL_BATTERY_NCR18650B_REFERENCE=1`. Kapasitas berasal dari label, bukan hasil
uji. Persen awal memakai perkiraan grafik Panasonic NCR18650B 25 C/0,2C:
2,97 V sekitar 3%, 3,38 V 20%, 3,60 V 50%, dan 4,20 V 100%.
Kurva ini masih acuan sel pembanding, belum kalibrasi Hippo.

INA219 relay tetap pada SDA GPIO21, SCL GPIO22, alamat `0x40`; tegangan diukur
di sisi baterai sebelum boost. Relay mengirim status setiap 30 detik ke
`base_real`, terlihat di terminal sebagai `CSV_RELAY_BATTERY` dan `RELAY R101`.
`RELAY_ID` harus unik. Bila sensor gagal, nilai menjadi unknown (`-`).
`BAT FULL` hanya dikirim di terminal relay setelah charger benar-benar selesai;
sebelumnya metode tetap `VOLTAGE_ESTIMATE` tanpa memerlukan perintah tersebut.

```powershell
pio run -e relay_real_ina219 -j 2
pio run -e relay_real_ina219 -t upload --upload-port COMx
pio device monitor --port COMx --baud 115200
```

Ganti `COMx` dengan port relay. Jangan mengunggah firmware relay ke ESP32 pendaki.

## Pilihan hardware

1. Pembagi tegangan ke ADC ESP32: murah dan sederhana, tetapi persen hanya estimasi
   berdasarkan tegangan. Perlu kalibrasi multimeter dan pembacaan sisi baterai,
   bukan keluaran 5 V konverter.
2. INA219: mengukur tegangan/arus/daya lewat I2C. Bukan fuel gauge yang langsung
   menyediakan persen baterai. Estimasi persen memerlukan algoritme, kapasitas
   nyata, referensi awal, dan pengukuran jalur arus baterai yang benar.

Rangkaian tambahan boleh melalui kabel ke PCB yang sudah ada, namun posisi
ground/proteksi dan pin breakout harus diperiksa pada hardware sebenarnya.
Jangan menghubungkan BAT- mentah ke GND keluaran dan melewati proteksi.

## Build dan tes

```powershell
pio run -j 2 -e pendaki_real -e relay_real -e base_real
```

Tes generik protokol/status ada di `tests/real/test_relay_status.cpp`.
Tes dispatcher/terminal base dan penerusan relay dengan periferal tiruan ada di
`tests/real/test_status_app.cpp`. Tidak ada flashing atau push otomatis.

Sesudah penghapusan: ketiga environment real build SUCCESS, 1026 assertion C++
dan 9 tes Python regresi lulus. Ini pengujian kode/periferal tiruan, bukan
pengukuran baterai atau RF fisik. Cadangan lokal sebelum penghapusan ada di
`.git/local-backups/max17048-before-removal-20261025.zip` dan tidak ikut GitHub.

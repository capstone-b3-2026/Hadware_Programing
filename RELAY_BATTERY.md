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

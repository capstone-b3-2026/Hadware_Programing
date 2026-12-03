# Pengambilan data portable dan uji SOS otomatis

Pilih firmware di folder utama `Documents\Capstone_2026\Hadware_capstone`.

**Kode operasional tetap `pendaki_real_ina219`, `relay_real_ina219`, dan `base_real`.** Pembatasan wajib relay hanya diaktifkan oleh profil uji berakhiran `_via_relay` dan `base_uji_relay`. Setelah pengambilan data selesai, gunakan kembali ketiga profil operasional tersebut; portable boleh langsung ke base atau melalui relay, dan pembacaan INA219 tetap aktif pada portable/relay.

| Mode | Pemakaian | Isi CSV flash |
|---|---|---|
| `pendaki_uji_data` | SOS dan sesi baterai panjang | Tegangan, arus, mAh, Wh, cakupan pengukuran, GPS terakhir yang dimasukkan ke UART sekitar tiap menit, dan setiap kejadian SOS. |
| `pendaki_uji_gps` | Uji GPS/link yang singkat | Data di atas ditambah satu baris `GPS_TX` untuk setiap paket GPS yang dimasukkan ke UART. |
| `pendaki_uji_data_via_relay` | Uji yang sekarang dipakai: portable → R101 → base | Data dan SOS seperti `pendaki_uji_data`; konfirmasi SOS wajib melewati relay. |
| `pendaki_uji_gps_via_relay` | Uji GPS per paket melalui R101 | Seperti `pendaki_uji_gps`, dengan kewajiban relay yang sama. |

Pada GPS, CSV berisi nomor urut, waktu TX di portable, koordinat saat fix masih segar, umur fix, satelit, HDOP, dan UTC jika tersedia. Kolom yang belum diketahui dibiarkan kosong. `GPS_TX` menandai enqueue UART. Pakai log base untuk mengetahui paket mana yang benar-benar diterima. Flash lebih cepat penuh pada mode GPS per paket. Cek `LOG STATUS` sebelum sesi.

## SOS otomatis sampai kartu terlihat

Untuk uji ini jalurnya **portable → relay R101 → base → dashboard**. Gunakan tombol fisik GPIO27, portable `pendaki_uji_data_via_relay` (atau `pendaki_uji_gps_via_relay`), relay `relay_real_ina219_log` dengan `RELAY_ID=101`, dan **base `base_uji_relay`**. Profil base operasional `base_real` masih mengizinkan paket langsung, sehingga tidak boleh dipakai untuk sesi wajib relay ini.

Base uji menolak GPS/SOS yang rutenya tidak memuat R101 **sebelum** memperbarui data terakhir, nomor urut, penghitung paket, mengirim data ke dashboard, atau membuat ACK. Karena itu, salinan langsung yang tiba dahulu tidak dapat menghalangi salinan relay dengan nomor yang sama. Laporan baterai relay tetap dapat diterima langsung karena sumbernya memang relay.

ACK SOS menempuh base → relay → portable. Pada portable uji, ACK wajib memiliki R101 pada rute serta TTL yang sudah dikurangi relay. ACK dari base yang terdengar langsung tidak menghentikan pengiriman ulang. Jalankan satu relay R101 untuk skenario ini; rute pada ACK mencatat lintasan pergi, sedangkan pengurangan TTL membuktikan ada penerusan pada lintasan kembali, bukan identitas lengkap semua pemancar ACK.

Radio tetap memakai kanal transparan yang sama: secara RF portable dan base masih mungkin saling mendengar. Kebijakan ini mewajibkan penerusan relay pada **penerimaan aplikasi**, bukan memblokir gelombang radio atau membuktikan bahwa jangkauan langsung terputus. Untuk menguji jangkauan RF yang memang tidak langsung, pilih jarak/penghalang sesuai skenario lapangan dan catat kondisinya. Format paket dan profil operasional tidak diubah.

Jalankan alat pada **satu laptop yang bisa membaca port USB portable dan membuka dashboard**. Base memakai port lain yang tetap dibaca oleh dashboard. Jangan buka Serial Monitor pada kedua port saat aplikasi terkait memakainya.

```powershell
pio device list
pio run -e pendaki_uji_data_via_relay -t upload --upload-port COM_PORTABLE -j 2
pio run -e relay_real_ina219_log -t upload --upload-port COM_RELAY -j 2
pio run -e base_uji_relay -t upload --upload-port COM_BASE -j 2
python -m pip install -r tools/requirements.txt playwright
python tools/sos_capture.py --port COM_PORTABLE --node 1 --link relay --relay-id 101 --url http://localhost:8080 --output data/sos_via_R101.csv
```

`COM_PORTABLE`, `COM_RELAY`, dan `COM_BASE` adalah penanda, bukan nomor port sebenarnya. Ganti berdasarkan `pio device list` dan identitas firmware masing-masing. Jangan flash atau menghapus filesystem hanya untuk mengambil data lama. Nomor node dan URL juga disesuaikan. Gunakan `--channel chrome` jika ingin memakai Chrome. Pencatat membuka jendela dashboard sendiri. Biarkan halaman itu terlihat dan jangan muat ulang saat merekam. Untuk cek singkat gunakan `--trials 2` dan nama file berbeda. Default 20 percobaan.

`--link relay` sekarang merupakan default. Pencatat hanya siap jika firmware portable melaporkan kebijakan relay yang cocok melalui `TEST SYNC`, bukan hanya diberi label `relay`. CSV menyimpan `relay_wajib`. Jika alarm terlihat tetapi tidak ada ACK yang lolos kebijakan relay, hasilnya `ROUTE_NOT_CONFIRMED`, bukan `PASS`. Tetap wajib memakai profil base yang cocok agar alarm dashboard sendiri tidak berasal dari jalur langsung.

### Pemeriksaan sebelum merekam

1. Pastikan startup base memuat `TEST_ROUTE_REQUIRED,R101`, dan portable juga menampilkan kebijakan R101.
2. Dengan R101 menyala, log base harus berisi `CSV_LINK,...,R101:...`, bukan `LANGSUNG`. Pada SOS, tunggu `SOS_BASE_ACK` di portable. `GPS_TX` pada portable sendiri belum membuktikan penerimaan oleh relay/base.
3. Matikan relay sebentar. Aktifkan SOS baru: base tidak boleh menerbitkan `CSV_DATA`/`CSV_SOS` untuk event tersebut, portable tidak boleh menerima konfirmasi, dan dashboard tidak boleh mendapat alarm baru dari event itu. Base boleh mencetak `CSV_ROUTE_REJECT` jika salinan langsung terdengar. Data/kartu lama di dashboard mungkin tetap terlihat; periksa nomor event dan waktu pembaruannya.
4. Nyalakan relay lagi. SOS yang masih menunggu harus dapat diteruskan dan dikonfirmasi. Batalkan SOS, bersihkan kartu lama, lalu mulai percobaan yang dicatat. Pemeriksaan mati/nyala ini bukan bagian dari hasil latensi normal.

Uji negatif tersebut belum dilakukan pada perangkat fisik oleh perubahan kode ini. Paket uji normal sebaiknya tidak dicampur dengan uji relay mati. Untuk uji baterai, pertahankan relay dan base aktif agar beban lalu lintas/ACK sesuai skenario; jangan menjalankan uji pengosongan baterai portable sambil USB portable memberi daya.

### Menjalankan percobaan SOS

1. Tunggu **SIAP menekan tombol SOS**. Pastikan portable dalam kondisi SOS nonaktif.
2. Tahan tombol fisik sedikit lebih dari satu detik. Aplikasi mengikat awal tekanan dari GPIO, aktivasi, pengiriman ulang, ACK base, dan waktu kartu **SOS manual** node yang sama terlihat pada frame browser.
3. Tunggu status hasil dicetak. Lepaskan tombol dan tahan sekitar lima detik untuk membatalkan. Bila kartu lama tetap terpasang, tandai **Sudah ditangani** di dashboard setelah pencatat menyimpan hasil dan flag portable sudah kembali nonaktif.
4. Tunggu **SIAP** lagi. Ulangi sampai jumlah percobaan tercapai. CSV ditulis setiap percobaan. Persentase keberhasilan dan rata-rata waktu alarm terukur muncul otomatis.

Pencatat menggunakan jam monotonik laptop. Jam portable dicocokkan lewat ping USB dan waktu browser lewat pemanggilan Playwright. Kolom `margin_jam_ms` menyimpan perkiraan margin sinkronisasi. Status `BORDERLINE` berarti margin melintasi batas 30 detik dan tidak dihitung lulus otomatis. Alarm yang tidak muncul tetap memiliki baris hasil. Pengukuran dimulai dari penekanan tombol yang diterima debounce dan diakhiri ketika kartu terlihat pada frame browser. Ketelitiannya dipengaruhi polling tombol, sinkronisasi USB, dan frame browser. `tekan_ke_ack_ms` memakai jam portable saja. Uji dengan dua laptop memerlukan sinkronisasi tambahan.

## Mengambil GPS dan baterai dari flash

Untuk uji daya, cabut USB portable dan jalankan dari baterai. Firmware mencatat setiap boot, termasuk boot USB setelah sesi. Gunakan panduan [logger baterai](BATTERY_LOG.md) dan pilih sesi yang dijalankan dari baterai.

```powershell
python tools/battery_log_usb.py --port COM6 list
python tools/battery_log_usb.py --port COM6 download --id 7 --output data/portable_007.csv
```

ID 7 adalah contoh. `batt_out_wh` dan `batt_in_wh` berisi energi sesuai arah arus. `batt_covered_ms` dan `batt_breaks` menunjukkan bagian dengan pasangan sampel yang dapat diintegrasikan. Data SOS lokal juga ada pada sesi flash, tetapi waktu kartu dashboard terdapat pada file hasil `sos_capture.py`. Simpan kedua file untuk pelacakan bukti.

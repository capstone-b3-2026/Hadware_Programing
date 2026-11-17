# Firmware operasional real v2

Kode utama: `Documents/Capstone_2026/Hadware_capstone`. Salinan OneDrive tidak
disinkronkan otomatis. Gunakan varian `*_real`, bukan optimized.
Untuk sensor INA219 tersedia `pendaki_real_ina219` dan `relay_real_ina219`,
berpasangan dengan `base_real`: [wiring dan kalibrasi INA219](INA219_REAL.md).

`relay_real` belum memakai sensor baterai dan tidak mengirim persentase palsu.
Penerimaan/penerusan status baterai generik ke terminal base tetap tersedia
untuk sensor seperti INA219: [RELAY_BATTERY.md](RELAY_BATTERY.md).
Tidak ada integrasi web baru.

## Perilaku yang disepakati

- GPS satu arah, rata-rata 5 detik dengan jitter ±20%. Tidak ada ACK GPS, retry
  GPS lama, pengurutan ulang, atau laporan RTT GPS. Paket lama/duplikat dibuang.
- Hanya SOS yang mendapat konfirmasi otomatis dari base. Konfirmasi ini berarti
  **diterima base**, bukan sudah ditangani operator atau disimpan database.
- SOS memiliki `eventId` tersendiri. Kedatangan GPS yang lebih baru tidak
  membatalkan SOS lama yang belum diterima. SOS membawa snapshot lokasi; base
  tidak memundurkan lokasi/sequence terbaru untuk menampilkan alarm.
- Aktivasi SOS tetap menyala setelah ACK; telemetri tetap `sos=1`. Lepaskan tombol
  lalu tahan 5 detik untuk pembatalan lokal (`sos=0`), juga dikonfirmasi base.
  Aktivasi pertama: tahan 1 detik; debounce 50 ms. Satu tekanan panjang pertama
  tidak langsung mengaktifkan sekaligus membatalkan.
- SOS diulang sekitar 5–6 detik, lalu 15–16 detik setelah percobaan cepat.
  Retransmisi memakai event yang sama dan nomor percobaan baru. Relay dapat
  meneruskan percobaan baru; ACK dibatasi TTL dan dedup untuk mencegah loop.
- Status SOS aktif disimpan di NVS tracker dan dipulihkan sesudah reboot.
- Tidak ada `CFG`/`CFG_ACK`, perintah konfigurasi dari dashboard, atau ACK operator.

## Protokol dan kompatibilitas

`include/real_protocol.h`: wire v2, frame 81 byte, CRC-16/CCITT-FALSE, validasi
jenis, ukuran, ID dan route. Semua role real harus memakai versi baru bersama;
**tidak kompatibel di udara dengan real lama atau optimized/v1**. `protocol.h`
dan sumber optimized tidak diubah untuk fitur ini.

Tracker memakai boot counter NVS yang meningkat. Paket boot lama tidak boleh
mengembalikan cursor sesudah boot baru diterima; uptime yang lebih kecil bukan
alasan menganggap paket sebagai reboot. Kegagalan menyimpan boot counter
menonaktifkan transmisi, bukan membuat ID boot palsu. Jangan menghapus NVS
tracker tanpa mereset state penerima/prosedur provisioning yang sesuai.

State base/relay berlaku sejak boot penerima, bukan histori persisten. ID tracker
1..254 mempunyai slot sendiri; ini **bukan** jaminan kapasitas radio 254 perangkat
pada interval 5 detik. NODE_ID harus unik dan sesuai H01..H254 dashboard.
RELAY_ID juga harus unik di antara relay.

Antrean TX 32 slot, dengan prioritas ACK SOS > SOS > GPS. GPS baru mengganti GPS
yang masih menunggu untuk node yang sama. Overflow dilaporkan, tidak dianggap
berhasil; antrean kedaluwarsa setelah 15 detik melewati waktu terjadwal.

Radio runtime menggunakan UART buffered dan AUX tanpa `sendMessage()` pustaka
yang menghapus RX sesudah TX. Decoder mempertahankan frame parsial. Jeda kirim
awal 350 ms dan AUX stabil 20 ms **masih perlu diuji pada hardware**. Konfigurasi
modem dibaca balik saat startup; startup/config API pustaka masih dapat blocking.
Tidak ada pemulihan destruktif/reset modem otomatis saat trafik sedang berjalan.

CRC bukan autentikasi atau enkripsi. RSSI hanya dilaporkan bila trailer masuk
rentang pemeriksaan; trailer ambigu/absen menjadi `-`. RSSI per-hop ada pada
diagnostik `CSV_LINK`; SNR tidak dikarang. Frekuensi aktual harus diperiksa
berdasarkan model modem/kanal, bukan helper band default pustaka.

## Serial SiLacak

18 kolom awal `CSV_DATA` tetap urutannya seperti sebelumnya, dilanjutkan:

1. `battery_pct`: 0..100 atau `-` bila belum tersedia.
2. `sos`: 0/1.

Tanggal, jam, altitude, speed, satelit dan HDOP diperiksa kesegarannya di tracker.
Tanpa GPS fix, data/SOS tetap dikirim; bit LocationValid dimatikan. Dashboard
tidak boleh memetakan koordinat placeholder sebagai posisi valid.

`CSV_BOOT`, `CSV_LINK`, `CSV_SOS`, `CSV_RADIO`, `CSV_BASE_STATS`, `CSV_RELAY_STATS`
adalah diagnostik tambahan. Dashboard saat ini mengabaikannya; integrasi yang
diuji adalah `CSV_DATA` beserta dua kolom opsional. Tidak ada perubahan source
frontend/backend dashboard. Emit SOS dapat mengulang sequence GPS terakhir;
event SOS bukan paket GPS baru. Counter missing menghitung gap realtime yang
tidak dipulihkan oleh paket terlambat, bukan PDR historis semua paket di udara.

Tambahan `CSV_RELAY_BATTERY` khusus status sumber relay dan tidak masuk
`CSV_DATA`/posisi pendaki. Base juga mencetak baris human-readable `RELAY R...`.
Ini hanya terminal base; logger/peta/dashboard lama belum mengonsumsi statusnya.

Logger lokal menerima 18/20 kolom, mempertahankan potongan baris saat timeout,
mengabaikan baris rusak dan mencoba menyambung ulang USB. Jangan jalankan logger
dan ingest dashboard pada port COM yang sama secara bersamaan.

## Tombol SOS dan pembacaan baterai

Pengguna mengonfirmasi tombol SOS portable pada **D27/GPIO27 menuju GND**.
`pendaki_real` menetapkan `REAL_SOS_BUTTON_PIN=27` pada build_flags;
`pendaki_real_ina219` mewarisinya. GPIO27 menggunakan `INPUT_PULLUP`, aktif LOW.
Tekan sekitar 1 detik untuk SOS dan 5 detik untuk membatalkan SOS yang aktif.
Pengaturan ini sudah dikonfigurasi di source; operasi tombol fisik belum diuji.
Fallback di `real_config.h` tetap `-1` untuk build tanpa override eksplisit.

`REAL_BATTERY_ADC_PIN=-1`: baterai belum dibaca, bukan dianggap 0%.
Pembacaan ADC opsional memerlukan pin ADC1 bebas, rasio pembagi tegangan dan
konfirmasi baterai Li-ion 1S (`REAL_BATTERY_LIION_1S=1`). Konversi tegangan ke
persen masih perkiraan linear yang harus dikalibrasi, bukan fuel gauge akurat.
Tidak boleh menyambung baterai langsung ke ADC tanpa rangkaian yang sesuai.

`REAL_BENCH_SOS_COMMANDS=1` hanya untuk bench opt-in melalui USB tracker:
`!` mengaktifkan dan `~` membatalkan. Default nonaktif; ini bukan pengganti
pengujian tombol fisik dan bukan konfigurasi/downlink base.

## Validasi dan langkah berikutnya

Build tanpa flashing:

```powershell
pio run -e pendaki_real -e relay_real -e base_real
```

Tes portable menggunakan source header yang sama dengan firmware:

Jika compiler host belum tersedia, pasang sekali dengan
`python -m pip install --target .pio/host-tools ziglang==0.16.0`.

```powershell
.pio/host-tools/ziglang/zig.exe cc -x c++ -std=c++11 -Wall -Wextra -Werror -I include tests/real/test_logic.cpp -o .pio/test_real_logic.exe
.pio/test_real_logic.exe
.pio/host-tools/ziglang/zig.exe cc -x c++ -std=c++11 -Wall -Wextra -Werror -D NODE_ROLE_BASE=1 -I tests/real/fakes -I include tests/real/test_radio.cpp -o .pio/test_real_radio.exe
.pio/test_real_radio.exe
python -B tests/real/test_serial.py --native .pio/test_real_logic.exe --dashboard ../silacak-dashboard/backend/app/services/base_protocol.py -v
```

`zig cc -x c++` menghindari build seluruh runtime C++ yang tidak diperlukan tes.
Toolchain host terpasang lokal di `.pio/host-tools` (diabaikan Git); tidak diperlukan
untuk build firmware. Compiler C++11 lain dapat dipakai untuk tes portable.

Hasil pemeriksaan ulang 25 Oktober 2026: tiga environment real build SUCCESS;
843 assertion logika, 29 assertion adapter radio dengan hardware tiruan, dan
9 tes Python termasuk parser dashboard read-only lulus.

**Belum dilakukan:** flashing, uji RF/LOS/NLOS/multinode, tombol fisik, ADC
baterai, pengamatan AUX/RSSI nyata, serta dashboard end-to-end/database.
Uji bench harus mencakup GPS 10→12→11→13, reboot tracker, SOS tanpa GPS,
ACK pertama sengaja hilang, putus USB base, dan aktivasi/pembatalan tombol.
Jangan menyatakan perangkat siap menjadi satu-satunya sistem keselamatan dari
hasil build/simulasi ini saja.

# Beda Mode `optimized` vs `real`

Project ini punya dua tier firmware untuk role **pendaki** dan **base** (relay cuma satu versi). Dokumen ini fokus menjelaskan **apa bedanya**, **kapan pakai yang mana**, dan **apa dampaknya ke peta live**. Untuk detail wiring/pin, lihat [`README.md`](README.md); untuk riwayat kenapa kedua mode ini ada, lihat [`TROUBLESHOOTING.md`](TROUBLESHOOTING.md) poin 7-11.

## Ringkasan

| | `pendaki_optimized` / `base_optimized` | `pendaki_real` / `base_real` |
|---|---|---|
| Status saat ini | **Aktif, sudah di-flash** ke kedua ESP32 | **Belum di-flash** — menunggu hasil uji NLOS/terrain dengan mode optimized selesai |
| Tujuan | Menguji kekuatan/throughput mentah LoRa | Pemakaian lapangan sungguhan (mendaki beneran) |
| ACK dari base | Tidak ada (fire-and-forget) | Ada — pendaki menunggu ACK tiap kirim |
| RTT | Tidak diukur | Diukur & dilaporkan balik ke base (`CSV_TIMING`, saat ini belum masuk CSV/peta — lihat catatan di bawah) |
| Jadwal kirim | Sekencang mungkin, jeda minimal `LORA_MIN_SEND_GAP_MS` (300 ms) | Berkala tiap `LORA_SEND_INTERVAL_MS` (default 5000 ms) — jauh lebih hemat baterai |
| Daya pancar | `POWER_22` (22 dBm, maksimum modul) | `POWER_22` (22 dBm, maksimum modul) — sama, supaya jangkauan tetap maksimal di NLOS |
| Relay aktif? | Tidak (base tidak pernah kirim ACK untuk didengar relay) | Ya — begitu `base_real` kirim ACK, `relay.cpp` otomatis mulai berfungsi tanpa perlu diubah |
| Pembacaan paket di penerima | Ukuran tetap (cuma pernah terima 1 jenis paket) | Ukuran dibaca dari field `totalSize` di header (bisa terima Data/Ack/Timing yang beda ukuran) |
| Konsumsi baterai pendaki | Lebih boros (kirim terus-menerus) | Lebih hemat (kirim tiap 5 detik) |
| Deteksi packet loss | Lompatan nomor urut (`missing_since_previous`/`total_missing`) | Sama, ditambah info RTT per paket yang berhasil |

## Kenapa dua mode, bukan satu?

Mode `optimized` dibuat lebih dulu, khusus untuk menjawab pertanyaan "seberapa kencang LoRa ini bisa mendorong data tanpa banyak yang hilang?" — makanya tanpa ACK, tanpa jeda selain yang wajib secara fisik (`LORA_MIN_SEND_GAP_MS`, supaya RSSI tetap valid, lihat `TROUBLESHOOTING.md` poin 9), dan relay sengaja tidak aktif.

Begitu kekuatan mentahnya sudah diketahui, pertanyaan berikutnya adalah "apakah paket tetap sampai kalau terhalang bukit/lereng/vegetasi lebat (NLOS)?" — di kondisi itu, kirim tanpa jeda dan tanpa retry berisiko banyak paket hilang percuma tanpa ada usaha kirim ulang. Mode `real` menjawab ini dengan ACK+RTT (tahu pasti paket sampai atau tidak, bisa dikembangkan jadi retry nanti) dan interval kirim yang jauh lebih longgar (hemat baterai untuk pemakaian berjam-jam di gunung).

**Rencana pengujian saat ini:** mode `optimized` dipakai dulu untuk uji NLOS/terrain (karena firmwarenya sudah matang dan RSSI-nya sudah diverifikasi valid, lihat tabel `LORA_MIN_SEND_GAP_MS` di `TROUBLESHOOTING.md`). Mode `real` baru di-flash setelah pengujian itu selesai dan hasilnya dievaluasi.

## Dampak ke peta live (`tools/map_viewer.html`)

Ini beda perilaku yang **baru ditambahkan**, jadi perlu diperhatikan:

- **Mode `optimized`:** karena pengujian throughput biasanya dilakukan diam di satu tempat (mis. di meja, GPS fix yang sama berkali-kali), tiap paket yang sampai tetap digambar sebagai **titik baru yang terlihat jelas** di peta — dot kecil membentuk pola kipas/spiral kecil di sekitar lokasi asli, bukan menumpuk jadi satu titik yang keliatannya diam padahal sebenarnya banyak paket sudah masuk. Marker besar "posisi terkini" node tetap ditaruh di koordinat GPS asli (tidak ikut digeser) — geseran cuma berlaku untuk dot-dot breadcrumb riwayat.
- **Mode `real`:** **tidak** memakai efek kipas/spiral itu. Titik di peta cuma bertambah kalau posisi GPS-nya benar-benar berubah, sama seperti peta jejak pendakian biasa — karena di pemakaian sungguhan, tiap paket memang mewakili posisi baru yang bermakna (bukan sekadar hitungan paket).

**Cara memberi tahu peta mode mana yang aktif:** `tools/serial_logger.py` punya argumen `--mode` (`optimized` default, atau `real`):

```
python tools/serial_logger.py --mode optimized   # default, sesuai firmware yang aktif sekarang
python tools/serial_logger.py --mode real         # setelah base_real di-flash dan dipakai
```

Nilai ini ikut tersimpan sebagai kolom `mode` di CSV, dan dikirim ke `map_viewer.html` lewat `/data.json` supaya peta tahu perilaku titik mana yang harus dipakai per baris data.

**Keterbatasan yang masih ada:** `serial_logger.py` belum mem-parsing baris `CSV_TIMING` yang dikirim `base_real`, jadi RTT tetap cuma tercetak ke Serial Monitor mentah, belum masuk CSV/peta. Ini di luar cakupan perubahan mode/peta di atas — beri tahu kalau ini perlu ditambahkan sebelum mode `real` dipakai di lapangan.

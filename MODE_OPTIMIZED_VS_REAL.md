# Beda Mode `optimized` vs `real`

Project ini punya dua tier firmware untuk role **pendaki**, **base**, dan **relay** (relay punya satu versi tambahan, `relay`, yang sederhana dan masih dipertahankan). Dokumen ini fokus menjelaskan **apa bedanya**, **kapan pakai yang mana**, dan **apa dampaknya ke peta live**. Untuk detail wiring/pin, lihat [`README.md`](README.md); untuk riwayat kenapa kedua mode ini ada, lihat [`TROUBLESHOOTING.md`](TROUBLESHOOTING.md) poin 7-11.

## Ringkasan

| | `pendaki_optimized` / `base_optimized` | `pendaki_real` / `base_real` |
|---|---|---|
| Status saat ini | **Aktif, sudah di-flash** ke kedua ESP32 | **Belum di-flash** — menunggu hasil uji NLOS/terrain dengan mode optimized selesai |
| Tujuan | Menguji kekuatan/throughput mentah LoRa | Pemakaian lapangan sungguhan (mendaki beneran) |
| ACK dari base | Tidak ada (fire-and-forget) | Ada — pendaki menunggu ACK tiap kirim |
| RTT | Tidak diukur | Diukur & dilaporkan balik ke base (`CSV_TIMING`, saat ini belum masuk CSV/peta — lihat catatan di bawah) |
| Jadwal kirim | Sekencang mungkin, jeda minimal `LORA_MIN_SEND_GAP_MS` (300 ms) | Berkala tiap `LORA_SEND_INTERVAL_MS` (default 5000 ms) — jauh lebih hemat baterai |
| Daya pancar | `POWER_22` (22 dBm, maksimum modul) | `POWER_22` (22 dBm, maksimum modul) — sama, supaya jangkauan tetap maksimal di NLOS |
| Relay yang dipakai | `relay_optimized`: forward tanpa menunggu ACK (jeda `LORA_MIN_SEND_GAP_MS`, 300 ms), karena tier ini tidak punya ACK | `relay_real`: tunggu ACK base, forward berjitter kalau tidak terdengar |
| Pembacaan paket di penerima | Ukuran tetap (cuma pernah terima 1 jenis paket) | Ukuran dibaca dari field `totalSize` di header (bisa terima Data/Ack/Timing yang beda ukuran) |
| Konsumsi baterai pendaki | Lebih boros (kirim terus-menerus) | Lebih hemat (kirim tiap 5 detik) |
| Deteksi packet loss | Lompatan nomor urut (`missing_since_previous`/`total_missing`) | Sama, ditambah info RTT per paket yang berhasil |

## Kenapa dua mode, bukan satu?

Mode `optimized` dibuat lebih dulu, khusus untuk menjawab pertanyaan "seberapa kencang LoRa ini bisa mendorong data tanpa banyak yang hilang?" — makanya tanpa ACK, tanpa jeda selain yang wajib secara fisik (`LORA_MIN_SEND_GAP_MS`, supaya RSSI tetap valid, lihat `TROUBLESHOOTING.md` poin 9), dan (kalau relay dipakai) relay meneruskan tanpa menunggu ACK lewat `relay_optimized`.

Begitu kekuatan mentahnya sudah diketahui, pertanyaan berikutnya adalah "apakah paket tetap sampai kalau terhalang bukit/lereng/vegetasi lebat (NLOS)?" — di kondisi itu, kirim tanpa jeda dan tanpa retry berisiko banyak paket hilang percuma tanpa ada usaha kirim ulang. Mode `real` menjawab ini dengan ACK+RTT (tahu pasti paket sampai atau tidak, bisa dikembangkan jadi retry nanti) dan interval kirim yang jauh lebih longgar (hemat baterai untuk pemakaian berjam-jam di gunung).

**Rencana pengujian saat ini:** mode `optimized` dipakai dulu untuk uji NLOS/terrain (karena firmwarenya sudah matang dan RSSI-nya sudah diverifikasi valid, lihat tabel `LORA_MIN_SEND_GAP_MS` di `TROUBLESHOOTING.md`). Mode `real` baru di-flash setelah pengujian itu selesai dan hasilnya dievaluasi.

## Logika mode `real` untuk pegunungan (dan alasannya)

Semua ini hanya ada di `pendaki_real`, `base_real`, dan `relay_real`; `pendaki_optimized`, `base_optimized`, dan `relay` sengaja tidak disentuh. Belum diuji di hardware (hanya dikompilasi). Angka penentu (`LORA_*`, `RELAY_*`) ada di [`PARAMETERS.md`](PARAMETERS.md).

**Tiga varian relay, pakai yang mana:**

| Environment | Perilaku | Pasangan |
|---|---|---|
| `relay_optimized` | Tiap paket data baru langsung diteruskan setelah `LORA_MIN_SEND_GAP_MS` (300 ms, sama dengan pendaki_optimized), tanpa menunggu ACK. Serial cuma satu baris per paket. | `pendaki_optimized` + `base_optimized` |
| `relay` | Versi sederhana lama: tunggu 600 ms, forward kalau tidak ada ACK. Tanpa ACK dari base (tier optimized), ia tetap meneruskan semuanya setelah 600 ms. | Yang sudah ter-flash sekarang; dipertahankan apa adanya |
| `relay_real` | Logika untuk pegunungan (tabel di bawah). | `pendaki_real` + `base_real` |

Dengan `relay_optimized`, kalau base juga menjangkau hiker langsung, base menerima dua salinan tiap paket. `base_optimized` membuang salinan kedua lewat nomor urut, jadi CSV tidak dobel, tapi kolom rute hanya menunjukkan salinan yang datang lebih dulu.

**Prinsip utama:** keputusan diletakkan di tempat yang punya informasinya. Hiker tidak tahu apakah base sudah menerima, jadi hiker tetap sederhana. Relay bisa mendengar ACK base, jadi relay yang memutuskan meneruskan atau tidak.

| Logika | Di mana | Alasan di gunung |
|---|---|---|
| Interval kirim diacak ±20% | hiker | Interval tetap membuat dua hiker yang kebetulan sefase bertabrakan terus-menerus. Acak memecah pola itu. |
| Coba-ulang cepat dengan **data GPS baru** (bukan kirim ulang data basi), maks. 2 kali, lalu kembali ke interval normal | hiker | Di NLOS paket sering hilang sesaat (berjalan melewati punggungan/pohon). Posisi terbaru lebih berguna daripada posisi 10 detik lalu. Dibatasi 2 kali supaya baterai dan kanal tidak terkuras saat memang di luar jangkauan. |
| ACK timeout 4,5 dtk (dari 6 dtk) | hiker | Gagal terdeteksi lebih cepat, jadi coba-ulang lebih cepat. Angka ini estimasi; validasi dengan RTT dari mode real. |
| Forward relay diberi acak 0–400 ms | relay | Dua relay yang mendengar paket yang sama tidak memancar bersamaan. |
| Batal forward kalau relay lain sudah meneruskan | relay | Mencegah paket dobel di udara saat dua relay sama-sama menjangkau hiker. |
| Ulangan ACK relay diberi acak | relay | Ulangan "kesempatan kedua" dilakukan semua relay yang mendengar ACK base; tanpa acak, mereka bertabrakan. |
| Cache 32 entri, TTL 15 dtk, dan entri yang sudah selesai diusir lebih dulu | relay | Cache lama (8 entri, 30 dtk) sudah penuh dengan 2 hiker (12 entri per 30 dtk) dan bisa mengusir paket yang masih menunggu forward, yaitu paket hilang diam-diam. |
| LBT aktif (dengar kanal dulu) | semua | Mengurangi tabrakan hiker, relay, dan ACK. **Belum diuji**; matikan lewat `LORA_ENABLE_LBT 0` kalau bermasalah. |

**Sengaja tidak dibuat:** pemilihan relay berdasarkan RSSI. Relay tidak tahu relay mana yang paling dekat ke base, jadi RSSI ke hiker tidak menjawab pertanyaan itu. Aturan "base sudah dengar atau belum" jauh lebih andal.

**Keterbatasan yang diketahui:** kalau dua relay sama-sama mendengar paket asli *dan* salinan dari relay lain (topologi berantai yang tumpang tindih), relay yang lebih jauh akan diam. Kalau salinan itu gagal sampai ke base, hiker mengandalkan coba-ulang cepat.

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

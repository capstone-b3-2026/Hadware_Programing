# Parameter Sistem: Penjelasan dan Panduan Tuning

> Real v2 memakai `include/real_config.h` selain pin/interval di `config.h`.
> Parameter ACK/RTT GPS lama di dokumen ini tidak dipakai real v2.
> Lihat [REAL_FIRMWARE.md](REAL_FIRMWARE.md) untuk konfigurasi operasional terkini.

Dokumen ini menjelaskan **semua parameter yang bisa di-tuning** di firmware ini, apa efeknya, dan kapan perlu diubah. Nilai yang benar-benar dipakai ada di [`include/config.h`](include/config.h) dan di `initializeLoRa()` masing-masing file `src/*.cpp` — dokumen ini cuma penjelasannya, jadi kalau ada nilai yang diubah di `config.h`, perbarui juga tabel di bawah supaya tidak menyimpang.

Untuk beda mode `_optimized` vs `_real`, lihat [`MODE_OPTIMIZED_VS_REAL.md`](MODE_OPTIMIZED_VS_REAL.md). Untuk riwayat kenapa nilai-nilai ini dipilih, lihat [`TROUBLESHOOTING.md`](TROUBLESHOOTING.md).

---

## Jawaban langsung: `LORA_MIN_SEND_GAP_MS` vs NLOS/vegetasi

**Pertanyaan:** Kalau `LORA_MIN_SEND_GAP_MS` diubah-ubah, apakah itu mempengaruhi RSSI saat sinyal tertabrak vegetasi/terrain? Apakah nilai optimal (600 ms) ini perlu diubah untuk pengujian NLOS?

**Jawaban singkat: Tidak perlu diubah.** `LORA_MIN_SEND_GAP_MS` dan RSSI akibat obstruksi fisik (vegetasi/terrain) adalah **dua hal yang sama sekali berbeda**:

- **`LORA_MIN_SEND_GAP_MS`** mengatur jeda software di sisi pendaki **sebelum mengirim paket berikutnya**, supaya modul E220 sempat menaruh byte RSSI yang benar di buffer UART penerima sebelum paket berikutnya menyusul. Ini soal **timing baca lokal** (firmware ESP32 base membaca UART terlalu cepat/lambat relatif terhadap kapan modul benar-benar menaruh byte RSSI-nya) — murni interaksi software-hardware di dalam satu board, tidak melibatkan jarak, terrain, atau vegetasi sama sekali.
- **RSSI akibat vegetasi/terrain** adalah efek fisik nyata di udara: sinyal radio diserap air di daun (vegetasi basah menyerap sinyal 900MHz cukup signifikan), dibelokkan/dipantulkan terrain (multipath fading), atau terhalang garis pandang langsung (diffraction loss). Ini terjadi **sebelum** sinyal sampai ke antena penerima — sudah "given" secara fisika, tidak bisa diubah lewat parameter software apa pun di firmware.

Jadi kalau `LORA_MIN_SEND_GAP_MS` terlalu kecil, gejalanya adalah **byte RSSI yang salah/corrupt** (seperti kasus -207 dBm yang tidak mungkin secara fisik, di `TROUBLESHOOTING.md` poin 9) — bukan RSSI asli yang jadi lebih besar/kecil. Nilai 600 ms sudah diverifikasi (sapuan 25 Sep 2026) memberi 100% pembacaan RSSI yang valid (bukan sampah) di konfigurasi radio saat ini (kanal 70, air data rate 2.4 kbps, ukuran `DataPacket` yang sekarang). Selama tiga hal itu tidak berubah, jeda ini tetap cukup **di kondisi apa pun** — LOS maupun NLOS — karena airtime tiap paket (waktu modul benar-benar mengirim di udara) ditentukan oleh air data rate dan ukuran paket, bukan oleh jarak atau ada-tidaknya obstruksi antara pengirim dan penerima.

**Kapan `LORA_MIN_SEND_GAP_MS` justru PERLU diuji ulang:**
- Kalau `AIR_DATA_RATE_010_24` diganti ke nilai lain (mis. diturunkan ke 1.2 atau 0.3 kbps untuk coba menambah jangkauan di NLOS berat) — air data rate lebih rendah = airtime per paket lebih panjang = jeda minimal mungkin perlu dinaikkan juga.
- Kalau struct `DataPacket` di `protocol.h` berubah ukurannya (menambah/mengurangi field) — paket lebih besar/kecil juga mengubah airtime.
- Di luar dua hal itu, tidak ada alasan menyentuh parameter ini untuk kebutuhan pengujian vegetasi/terrain.

**Parameter yang benar-benar relevan untuk ketahanan sinyal di NLOS** (kalau nanti butuh ditingkatkan lagi setelah pengujian):
1. **`air_data_rate`** — sudah di 2.4 kbps (bukan default tertinggi), yang berarti sudah dipilih untuk prioritas jangkauan/ketahanan noise di atas kecepatan. Ini parameter radio yang paling langsung mempengaruhi seberapa jauh/kuat sinyal bisa menembus obstruksi, karena air data rate lebih rendah = tiap bit "diucapkan" lebih lama secara radio = lebih tahan fading dan redaman.
2. **`tx_power`** — sudah di 22 dBm (maksimum modul E220-900T22D ini), tidak ada lagi ruang untuk dinaikkan.

Karena kedua parameter radio yang paling berpengaruh ke NLOS ini **sudah di titik paling robust**, pengujian NLOS sekarang murni untuk **mengukur** seberapa jauh/kuat sistem bisa menembus vegetasi/terrain pada konfigurasi ini — bukan untuk mencari parameter baru yang perlu diubah dulu.

---

## Kategori parameter

### 1. Radio (wajib sama di semua node)

| Parameter | Nilai sekarang | Fungsi |
|---|---|---|
| `LORA_CHANNEL` | 70 | Kanal frekuensi. Ganti kalau kanal ramai/interferensi, atau untuk kepatuhan regulasi lokasi. |
| `LORA_ADDRESS_HIGH`/`LOW` | 0x00 / 0x00 | Alamat broadcast, biasanya tidak perlu diubah. |
| `LORA_UART_BAUD_RATE` | 9600 bps | Baud UART ESP32↔modul (lokal, bukan over-the-air). Jarang perlu diubah. |
| Air data rate | 2.4 kbps | **Paling relevan untuk NLOS** — lihat penjelasan di atas. |
| Daya pancar (TX power) | 22 dBm (maksimum) | Sudah dimaksimalkan di semua environment aktif. |

### 2. Timing mode `optimized` (uji throughput)

| Parameter | Nilai sekarang | Fungsi |
|---|---|---|
| `LORA_MIN_SEND_GAP_MS` | 600 ms | Jeda kirim minimal di pendaki, supaya RSSI terbaca valid (ambang ~500 ms). **Tidak terkait NLOS** — lihat penjelasan di atas. |
| `LORA_RECEIVE_SETTLE_MS` | 100 ms | Batas tunggu sisa byte satu paket di penerima. Perlu diuji ulang kalau air data rate/ukuran paket berubah. |

### 3. Timing mode `real` (ACK+RTT, pemakaian lapangan)

| Parameter | Nilai sekarang | Fungsi |
|---|---|---|
| `LORA_SEND_INTERVAL_MS` | 5000 ms | Rata-rata jarak antar-kirim GPS. Trade-off: frekuensi update posisi vs baterai. |
| `LORA_SEND_JITTER_PERCENT` | 20 % | Interval diacak ±20% supaya beberapa pendaki tidak terus bertabrakan. |
| `LORA_ACK_TIMEOUT_MS` | 4500 ms | Batas tunggu ACK. Kasus terburuk 2 relay ~3,6 dtk (estimasi; cek RTT di lapangan). |
| `LORA_RETRY_MIN_MS` / `LORA_RETRY_MAX_MS` | 1500 / 3500 ms | Jeda coba-ulang cepat setelah ACK tidak datang (dengan data GPS baru). |
| `LORA_FAST_RETRY_COUNT` | 2 | Maks. coba-ulang cepat berturut-turut, lalu kembali ke interval normal. |
| `LORA_ENABLE_LBT` | 1 | Listen Before Talk (dengar kanal dulu). Belum diuji di hardware; set 0 kalau kirim jadi aneh. Juga dipakai relay. |
| `LORA_TIMING_REPORT_DELAY_MS` | 30 ms | Jeda kecil sebelum kirim laporan RTT. Jarang perlu diubah. |

### 4. Relay

| Parameter | Nilai sekarang | Fungsi |
|---|---|---|
Dua varian relay memakai parameter berbeda:

| Parameter | Nilai | Dipakai oleh | Fungsi |
|---|---|---|---|
| `RELAY_FORWARD_DELAY_MS` | 600 ms | `relay_real` | Jeda dasar dengar ACK base sebelum forward. |
| `RELAY_ACK_FORWARD_DELAY_MS` | 30 ms | `relay_real` | Jeda sebelum relay teruskan ACK ke pendaki. |
| `RELAY_CACHE_TTL_MS` / `RELAY_CACHE_SIZE` | 30000 ms / 8 | `relay_optimized` | Cache dedup. |
| `LORA_MIN_SEND_GAP_MS` | 600 ms | `relay_optimized` | Jeda sebelum meneruskan (nilai yang sama dengan pendaki_optimized; tanpa menunggu ACK). |
| `RELAY_FORWARD_JITTER_MS` | 0–400 ms | `relay_real` | Tambahan acak supaya dua relay tidak memancar bersamaan. |
| `RELAY_ACK_JITTER_MS` | 0–150 ms | `relay_real` | Acak untuk ulangan ACK "kesempatan kedua". |
| `RELAY_REAL_CACHE_TTL_MS` / `RELAY_REAL_CACHE_SIZE` | 15000 ms / 32 | `relay_real` | Cache dedup; perlu ≥ (jumlah pendaki) × (TTL / interval kirim). |

### 5. GPS

| Parameter | Nilai sekarang | Fungsi |
|---|---|---|
| `GPS_MAX_FIX_AGE_MS` | 10000 ms | Fix GPS lebih tua dari ini dianggap tidak valid lagi. |

---

## Rekomendasi tuning untuk meningkatkan sistem

Urutan dari yang paling berdampak ke paling kecil, khusus untuk tujuan **meningkatkan jangkauan/keandalan di lapangan (termasuk NLOS)**:

1. **Air data rate lebih rendah** (`AIR_DATA_RATE_010_24` → `AIR_DATA_RATE_001_2` atau lebih rendah) kalau hasil uji NLOS saat ini masih sering gagal terima. Konsekuensi: throughput turun, airtime naik, perlu re-tuning `LORA_MIN_SEND_GAP_MS`/`LORA_RECEIVE_SETTLE_MS` untuk mode optimized.
2. **`LORA_ACK_TIMEOUT_MS`** (mode real) — kalau nanti dipakai lewat relay di medan NLOS, airtime paket + forward delay relay bisa lebih lama dari perkiraan; naikkan kalau muncul banyak "ACK timeout" palsu.
3. **`RELAY_FORWARD_DELAY_MS`** — tuning halus supaya relay tidak forward-dobel atau malah telat, berdasarkan hasil uji lapangan nyata dengan `base_real`.
4. **`GPS_MAX_FIX_AGE_MS`** — naikkan kalau GPS sering kehilangan fix sesaat di bawah kanopi lebat, supaya tracker tetap kirim posisi terakhir yang diketahui alih-alih kosong.
5. **`LORA_SEND_INTERVAL_MS`** (mode real) — turunkan kalau update posisi di peta terasa terlalu jarang untuk kebutuhan monitoring; naikkan kalau baterai jadi prioritas.

Parameter yang **sudah di titik optimal/maksimal dan tidak direkomendasikan diubah lagi** tanpa alasan kuat: `LORA_MIN_SEND_GAP_MS` (600 ms, sudah diverifikasi lewat sweep), TX power (sudah maksimum 22 dBm).

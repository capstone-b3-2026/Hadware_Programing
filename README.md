# ESP32 LoRa GPS Tracker (Pendaki, Base, Relay)

Firmware operasional saat ini adalah **real v2: GPS satu arah latest-wins,
hanya SOS dikonfirmasi otomatis oleh base**. Panduan terkini, hasil tes, batas
validasi, dan fitur tombol/baterai yang belum terpasang: [REAL_FIRMWARE.md](REAL_FIRMWARE.md).
Penjelasan ACK+RTT GPS di bagian historis bukan perilaku real v2.

Modul LoRa: EBYTE E220-900T22D (UART). Nilai parameter ada di [`include/config.h`](include/config.h).

## Environment

| Environment | Fungsi |
|---|---|
| `pendaki_optimized` / `base_optimized` / `relay_optimized` | Uji throughput: kirim tanpa ACK. |
| `pendaki_real` / `base_real` / `relay_real` | Default: GPS satu arah berkala, ACK hanya SOS; wire v2. Revisi ini belum di-flash. |

## Pin

Board pendaki dan base/relay punya susunan pin fisik sama; hanya label yang beda. Semua modul E220 butuh **VCC → 3V3** dan **GND → GND** sendiri walau ESP32 sudah dapat daya dari USB.

### Pendaki: LoRa

| E220 | Pin ESP32 | Catatan |
|---|---|---|
| TXD | D34 | input-only |
| RXD | D32 | |
| AUX | D35 | input-only |
| M0 | D33 | |
| M1 | D25 | wajib pin output (jangan D34/D35) |

### Pendaki: GPS dan OLED

| Modul | Pin | ESP32 |
|---|---|---|
| GPS | TX | D16 |
| GPS | RX | D17 (opsional) |
| OLED | SDA | D22 |
| OLED | SCL | D23 |

GPS dan OLED: VCC sesuai modul (GPS jangan 5 V ke pin ESP32), GND ke GND. OLED alamat `0x3C`.

### Base dan Relay: LoRa

| E220 | Pin ESP32 |
|---|---|
| TXD | D18 |
| RXD | D5 |
| AUX | D19 |
| M0 | D16 (RX2) |
| M1 | D17 (TX2) |

## Flash

```
pio run -e pendaki_optimized --target upload --upload-port COMx
pio run -e base_optimized    --target upload --upload-port COMy
pio run -e relay_optimized   --target upload --upload-port COMz
```

Ganti `_optimized` dengan `_real` untuk mode lapangan. Cek port: `pio device list`. Build saja: `pio run -e <nama>`. `pio run` tanpa `-e` membangun `pendaki_optimized`, `relay_optimized`, `base_optimized`.

Kalau muncul `Wrong boot mode` / stuck di `Connecting...` (umumnya board CP210x micro-USB): tahan **BOOT**, tap **EN/RESET** sambil masih menahan BOOT, jalankan ulang perintah upload sambil BOOT ditahan, lepas begitu proses jalan.

## Jalankan dengan website (peta live)

1. Sekali saja: `python -m pip install -r tools/requirements.txt`
2. Sambungkan **base** ke PC lewat USB. Pendaki (dan relay) cukup diberi daya, tidak perlu ke PC.
3. Tutup Serial Monitor apa pun yang membuka port base (satu port hanya bisa dibuka satu program).
4. Jalankan di terminal, ganti `COMy` dengan port base (`pio device list`):
   ```
   python tools/serial_logger.py --port COMy
   ```
   Tambahkan `--mode real` kalau base memakai firmware `base_real`.
5. Buka http://127.0.0.1:8765/ di browser. Halaman update sendiri tiap 2 detik.
6. Berhenti dengan `Ctrl+C`. Data tersimpan di `data/lora_log_*.csv`.

Di peta:
- Tiap pendaki punya warna sendiri; sidebar kanan menunjukkan paket terakhir (RSSI, satelit, rute, jarak antar-paket).
- Mode `optimized`: tiap paket jadi titik baru, dan kalau koordinat sama persis titiknya digeser sedikit membentuk kipas supaya tetap kelihatan. Mode `real`: titik hanya bertambah kalau posisi berubah.
- Titik muncul hanya kalau paket punya GPS fix. Tanpa fix, paket tetap masuk CSV tapi tidak tergambar.
- Status 🟢/🔴 di pojok atas menunjukkan koneksi ke logger. Butuh internet hanya untuk tile peta OpenStreetMap.

## Parameter

Semua node harus sama: kanal `70`, air data rate 2.4 kbps, baud UART 9600. Daya pancar `POWER_22` (22 dBm, maksimum) di semua firmware.

### Optimized

| Parameter | Nilai | Keterangan |
|---|---|---|
| `LORA_MIN_SEND_GAP_MS` | 300 ms | Jeda antar-kirim pendaki; juga jeda forward `relay_optimized`. Di bawah ~260 ms RSSI rusak. |
| `LORA_RECEIVE_SETTLE_MS` | 100 ms | Batas tunggu sisa byte satu paket di penerima. |
| `RELAY_CACHE_TTL_MS` / `RELAY_CACHE_SIZE` | 30000 ms / 8 | Cache dedup `relay_optimized`. |

### Real

| Parameter | Nilai | Keterangan |
|---|---|---|
| `LORA_SEND_INTERVAL_MS` | 5000 ms | Rata-rata jarak antar-kirim. |
| `LORA_SEND_JITTER_PERCENT` | 20 % | Interval diacak ±20%. |
| `LORA_ACK_TIMEOUT_MS` | 4500 ms | Batas tunggu ACK (estimasi, cek RTT di lapangan). |
| `LORA_RETRY_MIN_MS` / `MAX_MS` | 1500 / 3500 ms | Jeda coba-ulang cepat setelah ACK gagal. |
| `LORA_FAST_RETRY_COUNT` | 2 | Maks. coba-ulang cepat berturut-turut. |
| `LORA_TIMING_REPORT_DELAY_MS` | 30 ms | Jeda sebelum kirim laporan RTT. |
| `LORA_ENABLE_LBT` | 1 | Dengar kanal dulu sebelum kirim. Belum diuji; set 0 kalau bermasalah. |
| `RELAY_FORWARD_DELAY_MS` | 600 ms | Tunggu ACK base sebelum relay forward. |
| `RELAY_FORWARD_JITTER_MS` | 0–400 ms | Acak tambahan waktu forward. |
| `RELAY_ACK_FORWARD_DELAY_MS` / `RELAY_ACK_JITTER_MS` | 30 ms / 0–150 ms | Jeda dan acak ulangan ACK relay. |
| `RELAY_REAL_CACHE_TTL_MS` / `RELAY_REAL_CACHE_SIZE` | 15000 ms / 32 | Cache dedup `relay_real`. |

### Umum

| Parameter | Nilai | Keterangan |
|---|---|---|
| `GPS_MAX_FIX_AGE_MS` | 10000 ms | Fix GPS lebih tua dari ini dianggap tidak valid. |

Penjelasan lebih lengkap: [`PARAMETERS.md`](PARAMETERS.md), [`MODE_OPTIMIZED_VS_REAL.md`](MODE_OPTIMIZED_VS_REAL.md), [`TROUBLESHOOTING.md`](TROUBLESHOOTING.md).

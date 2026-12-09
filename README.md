# Smart Waste — Firmware Node ESP8266

Firmware untuk node tempat sampah pintar **Smart Waste**. NodeMCU ESP8266 membaca tingkat isi tong dengan sensor ultrasonik, mengunci tutup secara otomatis saat penuh, menyalakan LED indikator, dan berkomunikasi dua arah dengan edge server (Raspberry Pi 4) melalui MQTT.

## ✨ Fitur

- Pembacaan jarak **HC-SR04** dengan **median filter 5 sampel**
- Konversi jarak → **persentase isi (0–100%)**
- **Smart lock** servo MG90S dengan histeresis: kunci saat **≥ 90%**, buka saat **≤ 75%**
- Servo **attach → write → detach** (hemat daya, tanpa getaran)
- **LED merah 10 mm** menyala selama tong terkunci
- **Kontrol manual** LOCK / UNLOCK dari dashboard (dengan *manual override*)
- **Monitoring tegangan baterai** 2S Li-ion via pin A0
- Telemetri JSON via **MQTT** + konfirmasi status (ACK) setiap menerima perintah
- Logika penguncian tetap berjalan **walaupun Wi-Fi / server offline**

## 🧰 Perangkat Keras

| Komponen | Keterangan |
|---|---|
| NodeMCU v3 (ESP8266 ESP-12E) | Mikrokontroler + Wi-Fi 2,4 GHz |
| HC-SR04 | Sensor jarak ultrasonik |
| Servo MG90S | Penggerak gerendel kunci |
| LED merah 10 mm + R 220 Ω | Indikator tong penuh |
| MP1584EN (5V) | Step-down baterai → 5V |
| Baterai Li-ion 2S (7,4–8,4 V) | Catu daya node |
| R 1 kΩ + 2 kΩ | Pembagi tegangan ECHO (5V → 3,3V) |
| R 100 kΩ + 47 kΩ | Pembagi tegangan baterai → A0 |

## 📌 Pinout

| Fungsi | Pin NodeMCU | GPIO |
|---|---|---|
| HC-SR04 TRIG | D1 | 5 |
| HC-SR04 ECHO (lewat divider 1k/2k) | D2 | 4 |
| Sinyal servo MG90S | D5 | 14 |
| LED merah (lewat R 220 Ω) | D6 | 12 |
| Tegangan baterai (lewat divider) | A0 | ADC0 |

> ⚠️ Servo dan HC-SR04 diberi daya dari jalur **5V MP1584EN**, bukan dari pin 3V3 NodeMCU. Semua GND wajib disatukan.

## 📁 Struktur Folder

```
FIRMWARE ESP 8266/
├── esp8266_smart_waste.ino   # Program utama
├── config.h.example          # Template konfigurasi (salin → config.h)
├── platformio.ini            # Konfigurasi PlatformIO
└── README.md
```

## ⚙️ Konfigurasi

1. Salin `config.h.example` menjadi **`config.h`** di folder yang sama.
2. Isi bagian berikut:

| Parameter | Keterangan |
|---|---|
| `WIFI_SSID`, `WIFI_PASS` | Wi-Fi / hotspot **2,4 GHz**, WPA2 (ESP8266 tidak mendukung 5 GHz) |
| `MQTT_BROKER` | IP Raspberry Pi (cek dengan `hostname -I`) |
| `DEVICE_ID` | ID tong, default `BIN-01` |
| `BIN_DEPTH_EMPTY_CM` | Jarak sensor ke dasar tong saat **kosong** (ukur langsung) |
| `BIN_DEPTH_FULL_CM` | Jarak saat tong dianggap **100%** |
| `THRESHOLD_FULL_PERCENT` / `THRESHOLD_UNLOCK_PERCENT` | Ambang kunci / buka (default 90 / 75) |
| `SERVO_ANGLE_UNLOCKED` / `SERVO_ANGLE_LOCKED` | Sudut servo sesuai mekanik gerendel |
| `TELEMETRY_INTERVAL_MS` | Interval baca sensor + kirim data |

> 🔒 `config.h` berisi password Wi-Fi — **jangan di-commit**. Tambahkan `config.h` ke `.gitignore`.

## 🚀 Build & Upload

### Opsi A — PlatformIO (VS Code)

```bash
pio run -t upload
pio device monitor -b 115200
```

Library `PubSubClient` terpasang otomatis dari `platformio.ini`.

### Opsi B — Arduino IDE

1. Install board **ESP8266** (Boards Manager) dan library **PubSubClient by Nick O'Leary**.
2. Rename folder menjadi `esp8266_smart_waste/` (Arduino IDE mewajibkan nama folder = nama file `.ino`).
3. Pastikan `config.h` ada di folder yang sama.
4. Pilih board **NodeMCU 1.0 (ESP-12E Module)**, lalu Upload.
5. Buka Serial Monitor di **115200 baud**.

## 📡 Protokol MQTT

| Topik | Arah | Isi |
|---|---|---|
| `smartbin/status` | Node → Server | Telemetri JSON |
| `smartbin/control/BIN-01` | Server → Node | Perintah untuk unit ini |
| `smartbin/control` | Server → Semua node | Perintah global |

**Contoh telemetri:**

```json
{"id_tong":"BIN-01","level_persen":42,"distance_cm":31.1,"is_locked":0,"battery_v":8.12,"ip":"10.191.32.108"}
```

**Contoh perintah** (dikenali dari kata kunci `UNLOCK` / `LOCK`):

```json
{"command":"UNLOCK"}
```

Setiap kali menerima perintah, node langsung mengirim status terbaru sebagai ACK.

## 🔁 Logika Kerja

1. Baca 5 sampel jarak → buang nilai di luar 1–400 cm → ambil **median**.
2. Hitung level: `(EMPTY − jarak) / (EMPTY − FULL) × 100`, dibatasi 0–100%.
3. **Level ≥ 90%** → kunci + LED nyala (kecuali sedang *manual unlock*).
4. **Level ≤ 75%** → buka + LED mati (kecuali sedang *manual lock*); reset override.
5. Di antara 75–90% → status kunci **tidak berubah** (histeresis).
6. Kirim telemetri setiap `TELEMETRY_INTERVAL_MS`.

| Perintah dashboard | Efek |
|---|---|
| `UNLOCK` saat penuh | Tong dibuka, **tidak dikunci ulang** sampai level turun ≤ 75% |
| `LOCK` saat belum penuh | Tong dikunci, **tidak dibuka otomatis** sampai ada perintah UNLOCK |

## 🔋 Kalibrasi Baterai

Pin A0 NodeMCU v3 memiliki pembagi internal 220k/100k (≈ 320k ke GND) yang **paralel** dengan R 47 kΩ. Firmware sudah memperhitungkannya. Jika hasil berbeda dengan multimeter, sesuaikan `ADC_MAX_VOLT` di `readBatteryVoltage()`.

> Nilai di luar 4,0–9,5 V otomatis diganti **7,4 V** (mis. saat hanya ditenagai USB).

## 🛠️ Troubleshooting

| Gejala | Penyebab & solusi |
|---|---|
| Karakter acak di Serial Monitor | Baud belum 115200. Karakter acak sesaat saat boot itu normal (74880 baud) |
| Wi-Fi tidak tersambung | Hotspot masih 5 GHz / WPA3 → ubah ke **2,4 GHz + WPA2**. Cek dengan `netsh wlan show interfaces` |
| `rc=-2` saat koneksi MQTT | IP broker salah / beda jaringan, atau Mosquitto belum `listener 1883` + `allow_anonymous true` |
| Jarak selalu = `BIN_DEPTH_EMPTY_CM` | Sensor tidak terbaca (cek VCC 5V, TRIG/ECHO, divider ECHO) |
| ESP restart saat servo bergerak | Tegangan drop → pakai baterai (bukan USB saja), tambah kapasitor 470–1000 µF di jalur 5V |

## 👥 Tim

Yoga Andreas Hutajulu · Kenny Gabriel Manurung · Catherine Patricia Sindunata · Sintya Shavna Tamawulan

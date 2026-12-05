#ifndef CONFIG_H
#define CONFIG_H

// =============================================================================
// KONFIGURASI JARINGAN WI-FI & MQTT BROKER
// =============================================================================

// Nama Wi-Fi (SSID) dan Kata Sandi
// [WAJIB DIISI] Samakan dengan nama & password Wi-Fi / Hotspot yang terhubung ke laptop (10.214.65.231) & Raspberry Pi (10.214.65.22)
const char* WIFI_SSID = "6x";
const char* WIFI_PASS = "bolehminta";

// Alamat IP Raspberry Pi (Edge Server tempat Mosquitto broker berjalan)
// Diselaraskan dengan backend/.env (MQTT_HOST=10.214.65.22)
const char* MQTT_BROKER = "10.214.65.22";
const int   MQTT_PORT   = 1883;
const char* MQTT_USER   = ""; 
const char* MQTT_PASS   = "";

// Identitas Tempat Sampah
const char* DEVICE_ID   = "BIN-01";

// Topik MQTT
const char* TOPIC_STATUS      = "smartbin/status";
const char* TOPIC_CONTROL     = "smartbin/control/BIN-01";
const char* TOPIC_GLOBAL_CTRL = "smartbin/control";

// =============================================================================
// PINOUT NODEMCU v3 ESP8266
// =============================================================================
#define PIN_TRIG        5  // NodeMCU Pin D1 (GPIO 5) -> HC-SR04 Trig
#define PIN_ECHO        4  // NodeMCU Pin D2 (GPIO 4) -> HC-SR04 Echo
#define PIN_SERVO      14  // NodeMCU Pin D5 (GPIO 14) -> Sinyal Servo MG90S (Kabel Kuning/Oranye)
#define PIN_LED_RED    12  // NodeMCU Pin D6 (GPIO 12) -> Resistor -> Anoda LED Merah 10mm

// =============================================================================
// PARAMETER GEOMETRI TONG SAMPAH & LOGIKA
// =============================================================================
// Jarak sensor ke dasar wadah saat kosong (dalam cm)
const float BIN_DEPTH_EMPTY_CM = 50.0;

// Jarak minimum pantulan saat sampah sudah mencapai bibir wadah (100% penuh)
const float BIN_DEPTH_FULL_CM  = 5.0;

// Ambang batas persentase untuk auto-lock dan LED merah
const int   THRESHOLD_FULL_PERCENT   = 90; // Kunci otomatis saat >= 90%
const int   THRESHOLD_UNLOCK_PERCENT = 75; // Buka otomatis jika dikosongkan hingga < 75%

// Sudut Gerendel Motor Servo MG90S
const int   SERVO_ANGLE_UNLOCKED = 0;   // Gerendel ditarik ke dalam (Pintu bebas dibuka)
const int   SERVO_ANGLE_LOCKED   = 90;  // Gerendel didorong masuk ke lubang J-Hook (Terkunci)

// Interval Telemetri (ms) — diselaraskan 5000 ms (5 detik) agar responsif sekaligus hemat penulisan SQLite/SSD
const unsigned long TELEMETRY_INTERVAL_MS = 5000;

#endif // CONFIG_H

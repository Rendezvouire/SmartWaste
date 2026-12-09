/**
 * =============================================================================
 * Proyek IoT: Smart Waste 
 * Node Firmware: ESP8266 (NodeMCU v3)
 * Fitur:
 *  - Pembacaan sensor HC-SR04 dengan Median Filter (Noise Reduction)
 *  - Kalkulasi Volume Persentase (0% - 100%)
 *  - Smart Lock Gerendel Motor Servo MG90S (Attach -> Rotate -> Delay -> Detach)
 *  - Indikator LED Merah 10mm saat Penuh
 *  - Komunikasi Dua Arah MQTT (Publish Telemetri & Subscribe Kontrol Kunci)
 * =============================================================================
 */

#include <ESP8266WiFi.h>
#include <PubSubClient.h>
#include <Servo.h>
#include "config.h"

// Objek Jaringan & Servo
WiFiClient espClient;
PubSubClient mqttClient(espClient);
Servo lockServo;

// Variabel Status Sistem
bool isLocked = false;
bool manualLock = false;           // Kunci manual aktif via web (mencegah auto-unlock saat belum penuh)
bool manualUnlockOverride = false; // Buka kunci manual via web saat penuh (mencegah auto-lock ulang seketika)
int currentLevelPercent = 0;
float currentDistanceCm = 0.0;
float batteryVoltage = 7.4;

unsigned long lastTelemetryTime = 0;
unsigned long lastReconnectAttempt = 0;

// =============================================================================
// FUNGSI KONTROL GERENDEL SERVO (SMART LOCK)
// =============================================================================
void moveServoTo(int targetAngle) {
  Serial.print(F("[SERVO] Menggerakkan gerendel ke sudut: "));
  Serial.print(targetAngle);
  Serial.println(F(" derajat..."));

  // 1. Attach pin servo untuk mengirim sinyal PWM
  lockServo.attach(PIN_SERVO);
  delay(50);

  // 2. Tulis sudut rotasi
  lockServo.write(targetAngle);

  // 3. Beri waktu mekanik gerendel bergerak hingga tuntas (400 - 500 ms)
  delay(450);

  // 4. Detach pin sinyal servo untuk menghemat daya baterai & mencegah getaran/jitter
  lockServo.detach();
  Serial.println(F("[SERVO] Gerak selesai, sinyal diputus (detached) untuk efisiensi daya."));
}

void setLockState(bool lock, const char* reason) {
  if (isLocked == lock) return; // Tidak ada perubahan state

  isLocked = lock;
  if (isLocked) {
    digitalWrite(PIN_LED_RED, HIGH); // Nyalakan LED Merah 10mm
    moveServoTo(SERVO_ANGLE_LOCKED);
    Serial.print(F("🚨 [ALARM] Tong Terkunci! Alasan: "));
    Serial.println(reason);
  } else {
    digitalWrite(PIN_LED_RED, LOW);  // Matikan LED Merah
    moveServoTo(SERVO_ANGLE_UNLOCKED);
    Serial.print(F("🔓 [INFO] Tong Terbuka. Alasan: "));
    Serial.println(reason);
  }
}

// =============================================================================
// PEMBACAAN ULTRASONIK DENGAN MEDIAN FILTER
// =============================================================================
float readSingleDistance() {
  // Kirim pulsa trigger 10 mikrodetik
  digitalWrite(PIN_TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(PIN_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);

  // Ukur durasi pantulan echo (timeout 30ms = ~5 meter)
  long duration = pulseIn(PIN_ECHO, HIGH, 30000);
  if (duration == 0) {
    return -1.0; // Timeout atau out-of-range
  }

  // Rumus kecepatan suara: 343 m/s = 0.0343 cm/us -> jarak = (durasi * 0.0343) / 2
  float distance = (duration * 0.0343) / 2.0;
  return distance;
}

// Median Filter 5 Sampel untuk menghilangkan outlier/derau pantulan sampah tidak rata
float readFilteredDistance() {
  const int NUM_SAMPLES = 5;
  float samples[NUM_SAMPLES];
  int validCount = 0;

  for (int i = 0; i < NUM_SAMPLES; i++) {
    float d = readSingleDistance();
    if (d > 1.0 && d < 400.0) { // Hanya catat nilai fisik yang valid
      samples[validCount++] = d;
    }
    delay(20);
  }

  if (validCount == 0) {
    return BIN_DEPTH_EMPTY_CM; // Fallback jika sensor terhalang total
  }

  // Urutkan nilai sampel (Bubble/Insertion Sort sederhana)
  for (int i = 0; i < validCount - 1; i++) {
    for (int j = i + 1; j < validCount; j++) {
      if (samples[i] > samples[j]) {
        float temp = samples[i];
        samples[i] = samples[j];
        samples[j] = temp;
      }
    }
  }

  // Ambil nilai tengah (median)
  float medianDistance = samples[validCount / 2];
  return medianDistance;
}

// Konversi Jarak ke Persentase Volume (0% - 100%)
int calculateLevelPercent(float distanceCm) {
  if (distanceCm >= BIN_DEPTH_EMPTY_CM) {
    return 0;
  }
  if (distanceCm <= BIN_DEPTH_FULL_CM) {
    return 100;
  }

  float range = BIN_DEPTH_EMPTY_CM - BIN_DEPTH_FULL_CM;
  float filled = BIN_DEPTH_EMPTY_CM - distanceCm;
  float percent = (filled / range) * 100.0;

  int result = (int)round(percent);
  if (result < 0) result = 0;
  if (result > 100) result = 100;
  return result;
}

// Baca tegangan baterai dari pin A0
float readBatteryVoltage() {
  // Rata-rata 10 sampel ADC untuk meredam noise lonjakan arus Wi-Fi ESP8266
  long adcSum = 0;
  const int ADC_SAMPLES = 10;
  for (int i = 0; i < ADC_SAMPLES; i++) {
    adcSum += analogRead(A0);
    delay(2);
  }
  float avgADC = adcSum / (float)ADC_SAMPLES;

  // Pembagi tegangan eksternal: R1 = 100k (ke +Baterai), R2 = 47k (ke GND)
  // Pin A0 NodeMCU memiliki divider internal 220k + 100k = 320k ke GND,
  // sehingga R2 efektif = (R2 // 320k) ≈ 40.98k dan rasio pembagi riil ≈ 3.440.
  const float R1_KOHM = 100.0;
  const float R2_KOHM = 47.0;
  const float R_NODEMCU_A0_KOHM = 320.0;
  const float R2_EFF_KOHM = (R2_KOHM * R_NODEMCU_A0_KOHM) / (R2_KOHM + R_NODEMCU_A0_KOHM);
  const float DIVIDER_RATIO = (R1_KOHM + R2_EFF_KOHM) / R2_EFF_KOHM; // ~3.440

  // Tegangan penuh A0 NodeMCU (nominal 3.1V - 3.2V tergantung toleransi Vref ESP8266).
  // Jika dicek pakai multimeter nanti berbeda tipis, cukup sesuaikan angka ADC_MAX_VOLT ini.
  const float ADC_MAX_VOLT = 3.10;

  float vPinA0 = (avgADC / 1023.0) * ADC_MAX_VOLT;
  float voltage = vPinA0 * DIVIDER_RATIO;

  if (voltage < 4.0 || voltage > 9.5) {
    voltage = 7.4; // Nilai default wajar jika divider belum dirakit / hanya pakai USB
  }
  return voltage;
}

// =============================================================================
// MQTT CALLBACK (MENERIMA PERINTAH DARI WEB DASHBOARD)
// =============================================================================
void mqttCallback(char* topic, byte* payload, unsigned int length) {
  char message[128];
  if (length >= sizeof(message)) length = sizeof(message) - 1;
  memcpy(message, payload, length);
  message[length] = '\0';

  Serial.print(F("[MQTT RECV] Topik: "));
  Serial.print(topic);
  Serial.print(F(" | Pesan: "));
  Serial.println(message);

  // Parsing string payload JSON sederhana untuk kata kunci perintah
  // Contoh payload: {"command":"UNLOCK"} atau {"command":"LOCK"}
  if (strstr(message, "UNLOCK") != NULL) {
    Serial.println(F("[COMMAND] Menerima instruksi BUKA KUNCI (UNLOCK) dari web!"));
    manualLock = false;
    manualUnlockOverride = (currentLevelPercent >= THRESHOLD_FULL_PERCENT);
    setLockState(false, "Perintah Manual Web Petugas");
  } else if (strstr(message, "LOCK") != NULL) {
    Serial.println(F("[COMMAND] Menerima instruksi KUNCI MANUAL (LOCK) dari web!"));
    manualUnlockOverride = false;
    manualLock = (currentLevelPercent < THRESHOLD_FULL_PERCENT);
    setLockState(true, "Perintah Kunci Manual Web");
  }

  // Kirim status segera sebagai konfirmasi respons (ACK) ke backend
  publishStatus();
}

// =============================================================================
// PUBLISH DATA TELEMETRI KE MQTT BROKER
// =============================================================================
void publishStatus() {
  char jsonBuffer[256];
  snprintf(
    jsonBuffer,
    sizeof(jsonBuffer),
    "{\"id_tong\":\"%s\",\"level_persen\":%d,\"distance_cm\":%.1f,\"is_locked\":%d,\"battery_v\":%.2f,\"ip\":\"%s\"}",
    DEVICE_ID,
    currentLevelPercent,
    currentDistanceCm,
    isLocked ? 1 : 0,
    batteryVoltage,
    WiFi.localIP().toString().c_str()
  );

  bool success = mqttClient.publish(TOPIC_STATUS, jsonBuffer);
  if (success) {
    Serial.print(F("[MQTT PUB] Status terkirim: "));
    Serial.println(jsonBuffer);
  } else {
    Serial.println(F("[MQTT PUB ERROR] Gagal mengirim status"));
  }
}

// =============================================================================
// KONEKSI WI-FI & MQTT
// =============================================================================
void setupWiFi() {
  Serial.println();
  Serial.print(F("[WIFI] Menghubungkan ke: "));
  Serial.println(WIFI_SSID);

  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASS);

  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 30) {
    delay(500);
    Serial.print(F("."));
    attempts++;
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println();
    Serial.println(F("[WIFI] Terhubung!"));
    Serial.print(F("[WIFI] Alamat IP: "));
    Serial.println(WiFi.localIP());
  } else {
    Serial.println();
    Serial.println(F("[WIFI] Peringatan: Belum terhubung, akan mencoba lagi di loop."));
  }
}

bool reconnectMQTT() {
  if (WiFi.status() != WL_CONNECTED) {
    WiFi.reconnect();
    return false;
  }

  Serial.print(F("[MQTT] Menghubungkan ke broker: "));
  Serial.println(MQTT_BROKER);

  String clientId = "SmartWasteNode_";
  clientId += String(DEVICE_ID) + "_" + String(random(0xffff), HEX);

  bool connected = false;
  if (strlen(MQTT_USER) > 0) {
    connected = mqttClient.connect(clientId.c_str(), MQTT_USER, MQTT_PASS);
  } else {
    connected = mqttClient.connect(clientId.c_str());
  }

  if (connected) {
    Serial.println(F("[MQTT] Terhubung!"));
    // Subscribe ke topik kontrol unit & global
    mqttClient.subscribe(TOPIC_CONTROL);
    mqttClient.subscribe(TOPIC_GLOBAL_CTRL);
    Serial.print(F("[MQTT] Subscribed ke: "));
    Serial.println(TOPIC_CONTROL);
    publishStatus(); // Kirim status inisial
    return true;
  } else {
    Serial.print(F("[MQTT ERROR] Gagal terhubung, rc="));
    Serial.println(mqttClient.state());
    return false;
  }
}

// =============================================================================
// SETUP & LOOP
// =============================================================================
void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.println(F("==============================================="));
  Serial.println(F("   SMART WASTE - ESP8266 FIRMWARE     "));
  Serial.println(F("==============================================="));

  // Konfigurasi Pin I/O
  pinMode(PIN_TRIG, OUTPUT);
  pinMode(PIN_ECHO, INPUT);
  pinMode(PIN_LED_RED, OUTPUT);

  digitalWrite(PIN_TRIG, LOW);
  digitalWrite(PIN_LED_RED, LOW);

  // Inisialisasi awal servo ke posisi TERBUKA
  moveServoTo(SERVO_ANGLE_UNLOCKED);
  isLocked = false;

  // Baca sensor awal sebelum koneksi MQTT agar publish inisial tidak mengirim 0.0 cm / 7.40 V
  currentDistanceCm = readFilteredDistance();
  currentLevelPercent = calculateLevelPercent(currentDistanceCm);
  batteryVoltage = readBatteryVoltage();

  // Konfigurasi Wi-Fi & MQTT
  setupWiFi();
  mqttClient.setBufferSize(512);
  mqttClient.setServer(MQTT_BROKER, MQTT_PORT);
  mqttClient.setCallback(mqttCallback);

  randomSeed(micros());
}

void loop() {
  unsigned long currentMillis = millis();

  // 1. Tangani koneksi Wi-Fi dan MQTT secara berkala
  if (!mqttClient.connected()) {
    if (currentMillis - lastReconnectAttempt > 5000) {
      lastReconnectAttempt = currentMillis;
      if (reconnectMQTT()) {
        lastReconnectAttempt = 0;
      }
    }
  } else {
    mqttClient.loop();
  }

  // 2. Rutinitas Pembacaan Sensor & Evaluasi Ambang Batas
  if (currentMillis - lastTelemetryTime >= TELEMETRY_INTERVAL_MS) {
    lastTelemetryTime = currentMillis;

    // Baca jarak terfilter
    currentDistanceCm = readFilteredDistance();
    currentLevelPercent = calculateLevelPercent(currentDistanceCm);
    batteryVoltage = readBatteryVoltage();

    Serial.print(F("[SENSOR] Jarak: "));
    Serial.print(currentDistanceCm, 1);
    Serial.print(F(" cm | Level: "));
    Serial.print(currentLevelPercent);
    Serial.println(F("%"));

    // Evaluasi Logika Penguncian Otomatis (Smart Lock)
    if (currentLevelPercent >= THRESHOLD_FULL_PERCENT) {
      // Kondisi Penuh: Kunci wadah dan nyalakan LED (kecuali sedang dibuka paksa petugas saat pengosongan)
      if (!isLocked && !manualUnlockOverride) {
        setLockState(true, "Volume mencapai >= 90% (Penuh)");
        manualLock = false;
      }
    } else if (currentLevelPercent <= THRESHOLD_UNLOCK_PERCENT) {
      // Wadah telah dikosongkan: reset override buka kunci penuh
      manualUnlockOverride = false;
      // Buka kunci otomatis hanya jika tidak sedang dikunci manual via web
      if (isLocked && !manualLock) {
        setLockState(false, "Wadah telah dikosongkan (Level normal)");
      }
    }

    // Kirim telemetri terbaru ke Edge Server
    if (mqttClient.connected()) {
      publishStatus();
    }
  }
}

// ============================================================
//  SISTEM MONITORING KONDISI TRANSFORMATOR
//  BERBASIS SENSOR AKUSTIK MENGGUNAKAN ESP32
//  DENGAN PENGUKURAN FREKUENSI (Hz) + WiFi + WebSocket
// ============================================================
//  Mikrokontroler : ESP32
//  Sensor         : GY-MAX4466 (Mikrofon Analog)
//  Display        : LCD I2C 16x2
//  IDE            : Arduino IDE
//  Output         : WebSocket + Excel Data Streamer
// ============================================================
//  WIRING:
//  GY-MAX4466  --> ESP32
//    VCC       --> 3.3V
//    GND       --> GND
//    OUT       --> GPIO34
//
//  LCD I2C 16x2 --> ESP32
//    VCC        --> VIN (5V)
//    GND        --> GND
//    SDA        --> GPIO16
//    SCL        --> GPIO17
// ============================================================
//  LIBRARY YANG DIBUTUHKAN (Install via Library Manager):
//  1. LiquidCrystal I2C  by Frank de Brabander
//  2. WebSockets         by Markus Sattler
// ============================================================

#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <WiFi.h>
#include <WebSocketsServer.h>

// ── WiFi ─────────────────────────────────────────────────────
const char* WIFI_SSID = "For you";
const char* WIFI_PASS = "1sampai8";

// ── PIN & HARDWARE ──────────────────────────────────────────
#define MIC_PIN         34
#define SDA_PIN         16
#define SCL_PIN         17
#define LCD_ADDR        0x27
#define LCD_COLS        16
#define LCD_ROWS        2

// ── SAMPLING PARAMETER ──────────────────────────────────────
#define SAMPLE_WINDOW   1000     // 1 detik untuk hitung frekuensi
#define SERIAL_INTERVAL  500     // ms, interval kirim ke Serial
#define UPDATE_INTERVAL 2000     // ms, interval update LCD

// ── THRESHOLD (Hz) ───────────────────────────────────────────
#define THRESHOLD_NORMAL   400.0  // Hz <= 400 → NORMAL
#define THRESHOLD_WARNING  800.0  // Hz <= 800 → WARNING

// ── NOISE FILTER ─────────────────────────────────────────────
#define NOISE_THRESHOLD  50

// ── LCD BACKLIGHT BLINK ──────────────────────────────────────
#define BLINK_COUNT     3
#define BLINK_ON_MS   300
#define BLINK_OFF_MS  300

// ── MOVING AVERAGE ───────────────────────────────────────────
#define N_AVG  5

// ── OBJEK ────────────────────────────────────────────────────
LiquidCrystal_I2C lcd(LCD_ADDR, LCD_COLS, LCD_ROWS);
WebSocketsServer  webSocket(81);   // WebSocket port 81

// ── VARIABEL GLOBAL ──────────────────────────────────────────
unsigned long lastUpdate  = 0;
unsigned long lastSerial  = 0;
String        lastStatus  = "";

float  hzBuffer[N_AVG]   = {0};
int    hzIndex            = 0;
bool   bufferFull         = false;

byte waveChar[8] = {
  0b00000, 0b00100, 0b01010, 0b10001,
  0b10001, 0b01010, 0b00100, 0b00000
};

// ── Simpan IP ─────────────────────────────────────────────────
String espIP = "";

// ============================================================
//  CALLBACK WEBSOCKET
// ============================================================
void webSocketEvent(uint8_t num, WStype_t type, uint8_t* payload, size_t length) {
  switch (type) {
    case WStype_CONNECTED:
      Serial.printf("[WS] Client #%u terhubung dari %s\n", num,
        webSocket.remoteIP(num).toString().c_str());
      // Kirim info threshold saat client connect
      webSocket.sendTXT(num, "INFO,Threshold Normal=" + String(THRESHOLD_NORMAL) +
        ",Warning=" + String(THRESHOLD_WARNING));
      break;
    case WStype_DISCONNECTED:
      Serial.printf("[WS] Client #%u terputus\n", num);
      break;
    case WStype_TEXT:
      Serial.printf("[WS] Pesan dari client #%u: %s\n", num, payload);
      break;
    default:
      break;
  }
}

// ============================================================
//  SETUP
// ============================================================
void setup() {
  Serial.begin(9600);
  delay(500);

  // Init I2C & LCD
  Wire.begin(SDA_PIN, SCL_PIN);
  delay(100);
  lcd.init();
  lcd.backlight();
  lcd.createChar(0, waveChar);

  // Splash
  lcd.setCursor(0,0); lcd.print(" Monitoring     ");
  lcd.setCursor(0,1); lcd.print(" Transformator  ");
  delay(1500);
  lcd.clear();
  lcd.setCursor(0,0); lcd.print(" Sensor Akustik ");
  lcd.setCursor(0,1); lcd.print("  Connecting... ");

  // ── Koneksi WiFi ─────────────────────────────────────────
  Serial.println();
  Serial.print("Connecting to WiFi: ");
  Serial.println(WIFI_SSID);
  WiFi.begin(WIFI_SSID, WIFI_PASS);

  int retry = 0;
  while (WiFi.status() != WL_CONNECTED && retry < 30) {
    delay(500);
    Serial.print(".");
    retry++;
  }

  if (WiFi.status() == WL_CONNECTED) {
    espIP = WiFi.localIP().toString();
    Serial.println();
    Serial.println("WiFi terhubung!");
    Serial.print("IP Address: "); Serial.println(espIP);

    // Tampilkan IP di LCD
    lcd.clear();
    lcd.setCursor(0,0); lcd.print("WiFi Connected! ");
    lcd.setCursor(0,1); lcd.print(espIP);
    delay(3000);
  } else {
    Serial.println("\nWiFi GAGAL! Cek SSID/Password.");
    lcd.clear();
    lcd.setCursor(0,0); lcd.print("WiFi GAGAL!     ");
    lcd.setCursor(0,1); lcd.print("Cek SSID/Pass  ");
    delay(3000);
  }

  // ── Start WebSocket ──────────────────────────────────────
  webSocket.begin();
  webSocket.onEvent(webSocketEvent);
  Serial.println("WebSocket server started at port 81");
  Serial.println("Buka website dan ganti WS_URL ke: ws://" + espIP + ":81");

  lcd.clear();

  // ── Konfigurasi ADC ──────────────────────────────────────
  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);

  // Header Serial (untuk Excel Data Streamer juga)
  Serial.println();
  Serial.println("================================================");
  Serial.println("  Monitoring Kondisi Transformator");
  Serial.println("  IP ESP32  : " + espIP);
  Serial.println("  WS URL    : ws://" + espIP + ":81");
  Serial.println("  Normal    : Hz <= " + String(THRESHOLD_NORMAL));
  Serial.println("  Warning   : Hz <= " + String(THRESHOLD_WARNING));
  Serial.println("  Gangguan  : Hz >  " + String(THRESHOLD_WARNING));
  Serial.println("================================================");
  Serial.println("DATA,Timestamp_ms,Frekuensi_Hz,Hz_Avg,Status_Num,Status");
}

// ============================================================
//  FUNGSI: Hitung Frekuensi (Hz) via Zero Crossing
// ============================================================
float readFrequency() {
  int midpoint   = 2048;
  int crossings  = 0;
  bool lastAbove = false;
  unsigned long t0 = millis();

  int first = analogRead(MIC_PIN);
  lastAbove = (first > midpoint);

  while (millis() - t0 < SAMPLE_WINDOW) {
    int val       = analogRead(MIC_PIN);
    int amplitude = abs(val - midpoint);
    if (amplitude < NOISE_THRESHOLD) continue;
    bool nowAbove = (val > midpoint);
    if (nowAbove && !lastAbove) crossings++;
    lastAbove = nowAbove;
  }

  return (float)crossings / (SAMPLE_WINDOW / 1000.0);
}

// ============================================================
//  FUNGSI: Moving Average
// ============================================================
float movingAverage(float newVal) {
  hzBuffer[hzIndex] = newVal;
  hzIndex = (hzIndex + 1) % N_AVG;
  if (hzIndex == 0) bufferFull = true;
  int count = bufferFull ? N_AVG : hzIndex;
  float sum = 0;
  for (int i = 0; i < count; i++) sum += hzBuffer[i];
  return sum / count;
}

// ============================================================
//  FUNGSI: Tentukan Status
// ============================================================
String getStatus(float hz) {
  if (hz <= THRESHOLD_NORMAL)  return "NORMAL";
  if (hz <= THRESHOLD_WARNING) return "WARNING";
  return "GANGGUAN";
}

int getStatusNum(String status) {
  if (status == "NORMAL")  return 1;
  if (status == "WARNING") return 2;
  return 3;
}

// ============================================================
//  FUNGSI: Update LCD
// ============================================================
void updateLCD(float hzAvg, String status) {
  lcd.clear();
  lcd.setCursor(0,0);
  lcd.write(byte(0));
  lcd.print(" ");
  lcd.print(hzAvg, 1);
  lcd.print(" Hz     ");
  lcd.setCursor(0,1);
  if (status == "NORMAL")        lcd.print("Status: NORMAL  ");
  else if (status == "WARNING")  lcd.print("Status: WARNING!");
  else                           lcd.print("Status:GANGGUAN!");
}

// ============================================================
//  FUNGSI: Blink Backlight
// ============================================================
void blinkBacklight() {
  for (int i = 0; i < BLINK_COUNT; i++) {
    lcd.noBacklight(); delay(BLINK_OFF_MS);
    lcd.backlight();   delay(BLINK_ON_MS);
  }
}

// ============================================================
//  LOOP UTAMA
// ============================================================
void loop() {
  // Handle WebSocket
  webSocket.loop();

  unsigned long now = millis();

  // Baca frekuensi
  float hz      = readFrequency();
  float hzAvg   = movingAverage(hz);
  String status = getStatus(hzAvg);
  int statusNum = getStatusNum(status);

  // ── Kirim ke Serial (Excel Data Streamer) ───────────────
  if (now - lastSerial >= SERIAL_INTERVAL) {
    lastSerial = now;

    // Format CSV untuk Serial Monitor & Excel Data Streamer
    Serial.print("DATA,");
    Serial.print(now);
    Serial.print(",");
    Serial.print(hz, 2);
    Serial.print(",");
    Serial.print(hzAvg, 2);
    Serial.print(",");
    Serial.print(statusNum);
    Serial.print(",");
    Serial.println(status);

    // ── Kirim ke WebSocket (semua client) ─────────────────
    // Format sama: DATA,timestamp,raw,avg,statusNum,status
    String wsMsg = "DATA," + String(now) + "," +
                   String(hz, 2) + "," +
                   String(hzAvg, 2) + "," +
                   String(statusNum) + "," +
                   status;
    webSocket.broadcastTXT(wsMsg);
  }

  // ── Update LCD ───────────────────────────────────────────
  if (now - lastUpdate >= UPDATE_INTERVAL) {
    lastUpdate = now;

    if (status == "GANGGUAN" && lastStatus != "GANGGUAN") {
      updateLCD(hzAvg, status);
      blinkBacklight();
    } else {
      lcd.backlight();
      updateLCD(hzAvg, status);
    }
    lastStatus = status;
  }
}

// ============================================================
//  THRESHOLD YANG DIPAKAI:
//  NORMAL   :   0 – 400 Hz  → Status_Num = 1
//  WARNING  : 401 – 800 Hz  → Status_Num = 2
//  GANGGUAN : > 800 Hz      → Status_Num = 3
// ============================================================

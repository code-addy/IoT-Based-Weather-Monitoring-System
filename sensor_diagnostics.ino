/* ====================================================================
 * PROJECT: IoT Weather Monitoring Station - Hardware Diagnostic Utility
 * TARGET BOARD: Arduino UNO R4 WiFi
 *
 * Upload this BEFORE the main firmware. Open the Serial Monitor at
 * 115200 baud, set line ending to "No line ending" or "Newline", and type
 * a number to run ONE test continuously (once per second):
 *
 *   1  I2C bus scan             (BMP180 should appear at 0x77)
 *   2  BMP180 temperature/pressure
 *   3  DHT11 temperature/humidity (D2)
 *   4  MQ135 raw analog        (A0)
 *   5  Rain board raw analog   (A1)
 *   6  Wi-Fi module + network scan (runs once)
 *   7  All sensors together
 *   0  Stop / show menu
 *
 * Pins are the SAME as the main firmware:
 *   BMP180 SDA->A4, SCL->A5, VCC->3.3V | MQ135 AO->A0 | Rain AO->A1 | DHT11 DATA->D2
 * ==================================================================== */

#include <Wire.h>
#include <DHT.h>
#include <Adafruit_BMP085.h>
#include <WiFiS3.h>
#include "Arduino_LED_Matrix.h"

#define DHTPIN          2
#define DHTTYPE         DHT11
#define MQ135_PIN       A0
#define RAIN_AO_PIN     A1
#define RAIN_POWER_PIN  -1      // Same meaning as in the main firmware

const float ADC_VREF = 5.0F;    // Replace with your measured 5V-pin voltage
const int   ADC_MAX  = 16383;   // 14-bit

DHT dht(DHTPIN, DHTTYPE);
Adafruit_BMP085 bmp;
ArduinoLEDMatrix matrix;

uint8_t heartFrame[8][12] = {  // non-const: renderBitmap() needs a mutable array
  { 0, 1, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0 },
  { 1, 1, 1, 1, 0, 0, 1, 1, 1, 1, 0, 0 },
  { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0 },
  { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0 },
  { 0, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0 },
  { 0, 0, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0 },
  { 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0 },
  { 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0 }
};

char activeTest = '0';
bool bmpReady = false;

void printMenu() {
  Serial.println();
  Serial.println("---------------- DIAGNOSTIC MENU ----------------");
  Serial.println(" 1 I2C scan        2 BMP180        3 DHT11 (D2)");
  Serial.println(" 4 MQ135 (A0)      5 Rain AO (A1)  6 Wi-Fi");
  Serial.println(" 7 All sensors     0 Stop");
  Serial.println("-------------------------------------------------");
}

void setup() {
  Serial.begin(115200);
  while (!Serial && millis() < 3000);

  matrix.begin();
  matrix.renderBitmap(heartFrame, 8, 12);   // Heart on matrix = sketch is running

  analogReadResolution(14);
  pinMode(MQ135_PIN, INPUT);
  pinMode(RAIN_AO_PIN, INPUT);
#if RAIN_POWER_PIN >= 0
  pinMode(RAIN_POWER_PIN, OUTPUT);
  digitalWrite(RAIN_POWER_PIN, LOW);
#endif

  Wire.begin();
  Wire.setClock(100000);
  dht.begin();

  Serial.println("\nUNO R4 WiFi weather station - diagnostics ready.");
  printMenu();
}

// ---------------- Individual tests ----------------

// Two-sided open-circuit test (same as the main firmware): pre-charge the
// pin HIGH, sample; pull it LOW for microseconds, sample. A pin driven by a
// sensor or a pull-up resistor snaps back both times; a floating pin keeps
// each charge (~1023 then ~0).
// Repeated 3 times (any swing counts): a noisy floating pin can
// occasionally look driven, a connected one never swings.
bool pinFloating(uint8_t pin) {
  for (int i = 0; i < 3; i++) {
    pinMode(pin, INPUT_PULLUP);
    delayMicroseconds(100);
    int high10 = analogRead(pin) >> 4;
    digitalWrite(pin, LOW);
    pinMode(pin, OUTPUT);
    int low10 = analogRead(pin) >> 4;
    pinMode(pin, INPUT);
    if (high10 - low10 > 500) return true;
  }
  return false;
}

// Measures one I2C line as an analog pin. A BMP180 breakout pulls SDA/SCL
// up to ~3.3 V; with nothing connected the pin floats.
bool i2cLineOk(uint8_t pin, const char *name) {
  long sum = 0;
  analogRead(pin);
  for (int i = 0; i < 8; i++) { sum += analogRead(pin); delayMicroseconds(300); }
  long mean10 = (sum / 8) >> 4;
  bool floating = pinFloating(pin);
  float v = mean10 * ADC_VREF / 1023.0F;
  Serial.print(name); Serial.print("="); Serial.print(v, 2); Serial.print(" V ");
  if (floating)        Serial.print("(floating: nothing connected) ");
  else if (v < 2.0F)   Serial.print("(LOW: shorted to GND or pull-up missing) ");
  else                 Serial.print("(pulled up OK) ");
  return !floating && v >= 2.0F;
}

void testI2CScan() {
  // 1. Check the lines first: a scan of an empty, un-pulled-up bus is slow
  Wire.end();
  Serial.print("[I2C] Lines: ");
  bool sdaOk = i2cLineOk(A4, "SDA(A4)");
  bool sclOk = i2cLineOk(A5, "SCL(A5)");
  Serial.println();
  Wire.begin();
  Wire.setClock(100000);
  if (!sdaOk || !sclOk) {
    Serial.println("[I2C] Skipping scan -> BMP180 not powered/connected: check VCC->3.3V, GND, SDA->A4, SCL->A5");
    return;
  }

  // 2. Scan all addresses
  int found = 0;
  Serial.print("[I2C] Devices:");
  for (uint8_t addr = 1; addr < 127; addr++) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() == 0) {
      Serial.print(" 0x");
      if (addr < 16) Serial.print("0");
      Serial.print(addr, HEX);
      if (addr == 0x77) Serial.print("(BMP180)");
      found++;
    }
  }
  if (found == 0) Serial.print(" NONE -> check SDA=A4, SCL=A5, 3.3V, GND, loose breakout");
  Serial.println();
}

void testBMP() {
  if (!bmpReady) bmpReady = bmp.begin();
  if (!bmpReady) {
    Serial.println("[BMP180] NOT FOUND (run test 1 first)");
    return;
  }
  float t = bmp.readTemperature();
  float p = bmp.readPressure() / 100.0F;
  Serial.print("[BMP180] Temp: "); Serial.print(t, 1);
  Serial.print(" C | Pressure: "); Serial.print(p, 1); Serial.print(" hPa");
  if (p < 300 || p > 1100) { Serial.print("  <-- IMPLAUSIBLE, re-checking"); bmpReady = false; }
  Serial.println();
}

void testDHT() {
  float t = dht.readTemperature();
  float h = dht.readHumidity();
  if (isnan(t) || isnan(h)) {
    Serial.println("[DHT11] READ ERROR (no response / checksum) -> check D2, 5V, GND, pin order");
    return;
  }
  Serial.print("[DHT11] Temp: "); Serial.print(t, 1);
  Serial.print(" C | Humidity: "); Serial.print(h, 0); Serial.println(" %");
}

// Prints mean, min, max of 16 samples on both 14-bit and 0-1023 scales
void printAnalog(const char *tag, uint8_t pin) {
  long sum = 0; int mn = ADC_MAX, mx = 0;
  analogRead(pin);
  for (int i = 0; i < 16; i++) {
    int v = analogRead(pin);
    sum += v; if (v < mn) mn = v; if (v > mx) mx = v;
    delayMicroseconds(500);
  }
  long mean = sum / 16;
  Serial.print(tag);
  Serial.print(" raw14: "); Serial.print(mean);
  Serial.print(" (0-1023: "); Serial.print(mean >> 4);
  Serial.print(") | "); Serial.print(mean * ADC_VREF / ADC_MAX, 3);
  Serial.print(" V | spread14: "); Serial.print(mx - mn);
  Serial.println(pinFloating(pin) ? " | NOT CONNECTED (floating)" : " | connected");
}

void testMQ() {
  printAnalog("[MQ135 A0]", MQ135_PIN);
}

void testRain() {
#if RAIN_POWER_PIN >= 0
  digitalWrite(RAIN_POWER_PIN, HIGH);
  delay(20);
#endif
  printAnalog("[RAIN  A1]", RAIN_AO_PIN);
#if RAIN_POWER_PIN >= 0
  digitalWrite(RAIN_POWER_PIN, LOW);
#endif
}

void testWiFi() {
  if (WiFi.status() == WL_NO_MODULE) {
    Serial.println("[WIFI] ESP32-S3 module NOT responding");
    return;
  }
  Serial.print("[WIFI] Module OK. Firmware: ");
  Serial.print(WiFi.firmwareVersion());
  Serial.print(" (latest known to this library: ");
  Serial.print(WIFI_FIRMWARE_LATEST_VERSION);
  Serial.println(")");
  int n = WiFi.scanNetworks();
  Serial.print("[WIFI] Networks found: "); Serial.println(n);
  for (int i = 0; i < n && i < 8; i++) {
    Serial.print("       "); Serial.print(WiFi.SSID(i));
    Serial.print("  "); Serial.print(WiFi.RSSI(i)); Serial.println(" dBm");
  }
}

void loop() {
  // Read a menu choice
  while (Serial.available()) {
    char c = Serial.read();
    if (c >= '0' && c <= '7') {
      activeTest = c;
      if (c == '0') printMenu();
      else { Serial.print("\n>>> Running test "); Serial.println(c); }
    }
  }

  static unsigned long last = 0;
  if (millis() - last < 1000) return;   // DHT11 needs >= 1 s between reads
  last = millis();

  switch (activeTest) {
    case '1': testI2CScan(); break;
    case '2': testBMP(); break;
    case '3': testDHT(); break;
    case '4': testMQ(); break;
    case '5': testRain(); break;
    case '6': testWiFi(); activeTest = '0'; printMenu(); break;
    case '7':
      Serial.println("----");
      testBMP(); testDHT(); testMQ(); testRain();
      break;
    default: break;
  }
}

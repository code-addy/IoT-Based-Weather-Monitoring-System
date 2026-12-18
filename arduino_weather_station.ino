/* ====================================================================
 * PROJECT: IoT-Based Weather Monitoring System
 * TARGET BOARD: Arduino UNO R4 WiFi (Renesas RA4M1 + ESP32-S3 Wi-Fi)
 *
 * WIRING (must match the hardware exactly; see CIRCUIT_DIAGRAM.txt):
 *   Sensor        VCC      GND   Signal
 *   BMP180        3.3V     GND   SDA -> A4 (SDA), SCL -> A5 (SCL)
 *   MQ135         5V       GND   AO  -> A0        (DO not used)
 *   Rain board    5V (*)   GND   AO  -> A1        (DO not used)
 *   DHT11         5V       GND   DATA-> D2
 *   (*) Optional: power the rain board from RAIN_POWER_PIN instead of 5V
 *       so the pad is only energized while sampling (less corrosion).
 *       Read the warning next to RAIN_POWER_PIN before enabling it.
 *
 *   On the UNO R4 WiFi, A4/A5 ARE the Wire (I2C) bus: they are the same
 *   signals as the SDA/SCL header pins next to AREF. Use one or the other.
 *
 * ANALOG: the ADC runs at 14 bits (0-16383) for less quantization noise.
 *   Values are reported to the dashboard on the familiar 0-1023 scale so
 *   the existing web page keeps working; voltages are reported as well.
 *
 * WI-FI MODE:
 *   Default: ACCESS-POINT ONLY. The board creates its own network
 *   (SECRET_AP_SSID / SECRET_AP_PASS); join it and open http://192.168.4.1.
 *   No router credentials are needed or compiled in.
 *
 *   Optional router mode: add `#define USE_ROUTER_WIFI` plus SECRET_SSID and
 *   SECRET_PASS to secrets.h. Then, station mode first: the board joins the router named in secrets.h.
 *   If it cannot join within STA_CONNECT_TIMEOUT, it falls back to
 *   access-point mode (SECRET_AP_SSID) so the dashboard is still reachable.
 *   While in AP mode with no client attached, the router is retried every
 *   AP_ROUTER_RETRY_MS (covers the "router boots slower than the board
 *   after a power cut" case). Runtime reconnects use exponential back-off
 *   so a dead router does not stall sensor reads and the web server.
 *
 * DASHBOARD:
 *   dashboard.h is GENERATED from web_preview/ by tools/build_dashboard.mjs.
 *   Do not edit dashboard.h by hand.
 * ==================================================================== */

#include <WiFiS3.h>
#include "Arduino_LED_Matrix.h"
#include <Wire.h>
#include <DHT.h>
#include <Adafruit_BMP085.h>

#include "secrets.h"
#include "dashboard.h"

// ####################################################################
// ##                                                                ##
// ##   USER SETTINGS & CALIBRATION  -  change values in this block   ##
// ##                                                                ##
// ####################################################################

// ---------------- 1. PINS (must match CIRCUIT_DIAGRAM.txt) ----------
#define DHTPIN               2        // D2: DHT11 DATA
#define DHTTYPE              DHT11    // Change to DHT22 if the 4th sensor is a DHT22 (white)
#define MQ135_PIN            A0       // A0: MQ135 AO   (DO not used)
#define RAIN_AO_PIN          A1       // A1: rain board AO (DO not used)
// BMP180 uses the I2C bus: SDA = A4, SCL = A5 (fixed by the board, not set here)

// Rain-board power gating. -1 = rain board VCC wired to 5V (default).
// To reduce pad corrosion, wire rain VCC to a digital pin (e.g. 7) and put
// that pin number here.
// WARNING: an R4 pin should source no more than ~8 mA. Measure the rain
// board's current first (multimeter in series with VCC, pad WET). If it is
// above 8 mA, remove the board's red power LED or switch VCC with a transistor.
#define RAIN_POWER_PIN       -1

// ---------------- 2. ANALOG REFERENCE ------------------------------
// The ADC reference is the board's 5V rail. On USB it is often 4.7-4.9 V.
// Measure 5V-to-GND with a multimeter and enter it, so voltages are correct.
// (Raw counts, the rain threshold and the MQ135 ratio do not depend on it.)
const float ADC_VREF = 5.0F;

// ---------------- 3. DHT11 (temperature / humidity) ----------------
// Offsets are ADDED to the reading. Compare against a trusted thermometer
// / hygrometer for 30 min side by side, then enter the difference.
const float DHT_TEMP_OFFSET_C  = 0.0F;   // e.g. -1.5 if DHT11 reads 1.5 C too high
const float DHT_HUM_OFFSET_PCT = 0.0F;   // e.g. +5 if DHT11 reads 5 %RH too low

// ---------------- 4. BMP180 (pressure / temperature) ---------------
// Weather reports use SEA-LEVEL pressure. Enter your altitude in metres
// (Google Maps / a GPS app) to convert station pressure to sea level.
// 0 = report the raw station pressure.
const float ALTITUDE_M         = 0.0F;
const float BMP_TEMP_OFFSET_C  = 0.0F;   // Added to the BMP180 temperature
const float PRESS_OFFSET_HPA   = 0.0F;   // Added to pressure after comparing with PAGASA / a nearby airport

// ---------------- 5. MQ135 (air quality) ---------------------------
// The MQ135 cannot measure real ppm without lab calibration. This firmware
// compares the sensor resistance Rs with its resistance in CLEAN air (R0):
//     ratio = Rs / R0   (1.0 = as clean as the baseline, lower = dirtier)
// Rs is computed from the raw reading, so the module's load resistor cancels.
//
// MQ_BASELINE_RAW: the raw reading (0-1023 scale) in clean outdoor air
// after a full warm-up. 0 = AUTO: the firmware averages the first minute
// after warm-up and prints "Baseline learned: N" on the Serial Monitor.
// Copy N here for a fixed baseline. (Auto assumes the air is clean when the
// station starts!)
const int   MQ_BASELINE_RAW        = 0;
const unsigned long MQ135_WARMUP_MS = 120000;  // 2 min heater warm-up after power-on.
                                               // A brand-new sensor needs 24-48 h burn-in first.
// Air-quality level from the ratio (relative, not ppm):
const float MQ_RATIO_GOOD      = 0.80F;  // ratio >= 0.80 -> "Good"
const float MQ_RATIO_MODERATE  = 0.60F;  // ratio >= 0.60 -> "Moderate"
const float MQ_RATIO_POOR      = 0.40F;  // ratio >= 0.40 -> "Poor", below -> "Very Poor"

// ---------------- 6. RAIN SENSOR -----------------------------------
// AO on the 0-1023 scale: dry pad ~ 950-1023, wet pad drops (300-600 for
// drops, < 300 when soaked). Read your own dry/wet values with test 5 of
// sensor_diagnostics and set the thresholds between them.
// Hysteresis: must fall below WET to switch to "Rain", rise above DRY to clear.
const int RAIN_WET_BELOW    = 500;
const int RAIN_DRY_ABOVE    = 650;

// ---------------- 7. TEMPERATURE STATUS & COOLING FAN (actuator) ----
// The DHT11 temperature sets a status level that drives a cooling fan:
//     below TEMP_MEDIUM_C            -> "Good"    fan OFF
//     TEMP_MEDIUM_C .. TEMP_HIGH_C   -> "Medium"  fan ON (half speed with PWM)
//     TEMP_HIGH_C and above          -> "High"    fan ON full
// A level only drops once the temperature is TEMP_HYST_C below its
// threshold, so a relay does not click on/off around the limit.
// If the DHT11 has no reading, the level is "Unknown" and the fan is OFF.
const float TEMP_MEDIUM_C = 30.0F;
const float TEMP_HIGH_C   = 35.0F;
const float TEMP_HYST_C   = 0.5F;

// Fan output pin. -1 = no fan wired (status is still shown on the dashboard).
// Drive the fan through a relay module or a logic-level MOSFET, never
// directly from the pin.
#define FAN_PIN              -1
#define FAN_PWM              0   // 1 = MOSFET on a PWM pin (D3, D5, D6, D9, D10, D11): Medium = 50 %
                                 // 0 = relay / on-off: ON at Medium and High
#define FAN_ACTIVE_LOW       0   // 1 if the relay module switches ON when its IN pin is LOW

// ####################################################################
// ##            END OF USER SETTINGS (advanced below)               ##
// ####################################################################

// ---------------- Advanced: sensor IDs & ADC -----------------------
#define BMP180_I2C_ADDR      0x77
#define BMP180_CHIP_ID_REG   0xD0
#define BMP180_CHIP_ID       0x55
const uint8_t ADC_BITS     = 14;
const int     ADC_MAX      = (1 << ADC_BITS) - 1;   // 16383
const uint8_t ADC_TO_10BIT = ADC_BITS - 10;         // shift to report 0-1023
const unsigned long RAIN_SETTLE_MS = 20;            // Wait after powering the rain board

// ---------------- Advanced: timing (non-blocking, millis()) --------
const unsigned long SENSOR_READ_INTERVAL   = 2500;   // Read sensors every 2.5 s (DHT11 needs >= 1 s)
const unsigned long WIFI_CHECK_MIN         = 10000;  // First Wi-Fi recovery attempt after 10 s
const unsigned long WIFI_CHECK_MAX         = 160000; // Back-off ceiling between recovery attempts
const unsigned long AP_ROUTER_RETRY_MS     = 300000; // In AP fallback, retry the router every 5 min
const unsigned long STALE_TIMEOUT          = 8000;   // Last good value is shown as "stale" for up to 8 s
const unsigned long BMP_RETRY_INTERVAL     = 5000;   // Re-initialize a missing BMP180 every 5 s
const unsigned long STA_CONNECT_TIMEOUT    = 20000;  // Router join timeout at boot
const unsigned long STA_RECONNECT_TIMEOUT  = 4000;   // Shorter blocking window for runtime reconnects
const uint8_t       MQ_BASELINE_SAMPLES    = 24;     // Auto-baseline: 24 reads x 2.5 s = 1 min

// ---------------- Advanced: validation limits (0-1023 scale) -------
// DHT limits are PLAUSIBILITY limits, not the DHT11's rated accuracy range
// (0-50 C, 20-90 %RH). Tropical humidity regularly exceeds 90 %RH; that is
// a real reading and must not be shown as a sensor fault.
const float DHT_TEMP_MIN = -10.0F, DHT_TEMP_MAX = 60.0F;
const float DHT_HUM_MIN  = 1.0F,   DHT_HUM_MAX  = 100.0F;
const float PRESS_MIN    = 300.0F, PRESS_MAX    = 1100.0F; // Plausible station pressure (hPa)
const int   MQ_ADC_MIN   = 10,     MQ_ADC_MAX   = 1018;    // Rails = short / open circuit
const uint8_t ANALOG_SAMPLES = 8;   // Burst samples per analog reading
const int     MQ_NOISE_MAX   = 25;  // Max spread within a burst; more = floating/unstable
const int RAIN_SHORT_BELOW  = 10;   // ~0 V: rain board unpowered, GND short or wrong pin
const int RAIN_NOISE_MAX    = 40;
const int FLOAT_SWING_MIN   = 500;  // High-vs-low pre-charge difference that marks a pin as floating
const uint8_t FLOAT_TRIALS  = 3;    // Repeats of the floating test (any swing = floating)

// ---------------- Advanced: web server -----------------------------
const unsigned long REQUEST_TIMEOUT_MS = 300;   // Max wait for the HTTP request line
const unsigned long SEND_TIMEOUT_MS    = 5000;  // Max time to stream the dashboard page
const size_t        MAX_REQUEST_LINE   = 128;
const size_t        SEND_CHUNK_SIZE    = 512;

// --------------------------------------------------------------------
// Global Hardware & Server Objects
// --------------------------------------------------------------------
DHT dht(DHTPIN, DHTTYPE);
Adafruit_BMP085 bmp;
ArduinoLEDMatrix matrix;
WiFiServer server(80);

// The R4's main stack is only 1 KB (BSP_CFG_STACK_MAIN_BYTES = 0x400) and
// the core disables stack-overflow detection, so large buffers live here
// instead of on the stack.
static char jsonBuf[1700];

// --------------------------------------------------------------------
// Per-sensor state machine (same states are used by the dashboard)
//
//   INIT   -> no read attempted yet
//   OK     -> latest read was valid
//   WARMUP -> latest read valid, but sensor still warming up (MQ135 only)
//   STALE  -> latest read failed, last valid value is < STALE_TIMEOUT old
//   FAULT  -> no valid read for > STALE_TIMEOUT (or never); value is null
// --------------------------------------------------------------------
enum SensorState { ST_INIT, ST_OK, ST_WARMUP, ST_STALE, ST_FAULT };

struct SensorHealth {
  SensorState state;
  bool everOk;
  unsigned long lastSuccess;
  const char *detail;       // Short reason for the latest failure ("" if none)
};

// Result of one analog burst (see sampleAnalog)
struct AnalogBurst { int mean10; int spread10; float volts; };

SensorHealth dhtHealth  = { ST_INIT, false, 0, "" };
SensorHealth bmpHealth  = { ST_INIT, false, 0, "" };
SensorHealth mqHealth   = { ST_INIT, false, 0, "" };
SensorHealth rainHealth = { ST_INIT, false, 0, "" };

// Last valid readings (only reported while state is OK / WARMUP / STALE)
float lastTemperature = NAN;
float lastHumidity    = NAN;
float lastPressure    = NAN;   // Sea-level pressure if ALTITUDE_M > 0, else station pressure
float lastStationPressure = NAN;
float lastBmpTemperature  = NAN;
int   lastAirRaw      = -1;    // 0-1023 scale
float lastAirVolts    = NAN;
float lastAirRatio    = NAN;   // Rs/R0 (needs a baseline)

// MQ135 clean-air baseline (0-1023 scale). From MQ_BASELINE_RAW, or learned
// automatically from the first minute after warm-up when that is 0.
float    mqBaseline        = (float)MQ_BASELINE_RAW;
long     mqBaselineSum     = 0;
uint8_t  mqBaselineCount   = 0;
int   lastRainRaw     = -1;    // 0-1023 scale
int   lastRainState   = -1;    // 0: No Rain, 1: Rain Detected

// Temperature status + cooling-fan actuator (see USER SETTINGS section 7)
enum TempLevel { TL_UNKNOWN, TL_GOOD, TL_MEDIUM, TL_HIGH };
TempLevel tempLevel = TL_UNKNOWN;
uint8_t   fanDuty   = 0;       // 0-100 %

bool bmpAvailable = false;
// MQ135 warm-up is timed from when the sensor is first seen connected (at
// boot or when plugged in later), because its heater starts cold then.
bool mqConnected  = false;
bool mqWarmupDone = false;
unsigned long mqWarmStart = 0;
unsigned long lastBmpRetry = 0;

// Wi-Fi state
enum WifiMode { WIFI_STATION, WIFI_AP, WIFI_NONE };
WifiMode wifiMode = WIFI_NONE;
bool wifiModulePresent = true;
unsigned long wifiReconnectAttempts = 0;
unsigned long wifiCheckInterval = WIFI_CHECK_MIN;

// Timing Counters
unsigned long lastSensorReadTime = 0;
unsigned long lastWiFiCheckTime  = 0;
unsigned long lastApRouterRetry  = 0;

// --------------------------------------------------------------------
// LED Matrix 12x8 Bitmap Icons
// --------------------------------------------------------------------
uint8_t iconConnecting[8][12] = {
  { 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0 },
  { 0, 0, 1, 1, 0, 0, 0, 0, 1, 1, 0, 0 },
  { 0, 1, 0, 0, 1, 1, 1, 1, 0, 0, 1, 0 },
  { 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0 },
  { 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0 },
  { 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0 },
  { 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0 },
  { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }
};

uint8_t iconReadyCloud[8][12] = {
  { 0, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 0 },
  { 0, 0, 1, 1, 0, 0, 0, 1, 0, 0, 0, 0 },
  { 0, 1, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0 },
  { 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0 },
  { 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0 },
  { 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0 },
  { 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 0 },
  { 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0 }
};

uint8_t iconError[8][12] = {
  { 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1 },
  { 0, 1, 1, 0, 0, 0, 0, 0, 0, 1, 1, 0 },
  { 0, 0, 1, 1, 0, 0, 0, 0, 1, 1, 0, 0 },
  { 0, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 0 },
  { 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0 },
  { 0, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 0 },
  { 0, 0, 1, 1, 0, 0, 0, 0, 1, 1, 0, 0 },
  { 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1 }
};

// --------------------------------------------------------------------
// Forward Function Declarations
// --------------------------------------------------------------------
void initializeSensors();
void readSensorData();
void updateActuator();
void writeFan(uint8_t duty);
void connectToWiFi();
bool startAccessPoint();
bool wifiHealthy();
void reconnectWiFi();
void maybeRetryRouterFromAP(unsigned long now);
void showWifiIcon(bool ok);
AnalogBurst sampleAnalog(uint8_t pin);
void handleWebRequests();
void serveDashboard(WiFiClient &client);
void serveDataJSON(WiFiClient &client);
void sendSimpleResponse(WiFiClient &client, const char *status, const char *body);

// ====================================================================
// SETUP: Runs Once on Boot
// ====================================================================
void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n=============================================");
  Serial.println("  IoT Weather Monitoring Station Starting... ");
  Serial.println("  Target: Arduino UNO R4 WiFi                ");
  Serial.println("=============================================");

  matrix.begin();
  matrix.renderBitmap(iconConnecting, 8, 12);

  analogReadResolution(ADC_BITS);
  pinMode(MQ135_PIN, INPUT);
  pinMode(RAIN_AO_PIN, INPUT);
#if RAIN_POWER_PIN >= 0
  pinMode(RAIN_POWER_PIN, OUTPUT);
  digitalWrite(RAIN_POWER_PIN, LOW);   // Pad unpowered between samples
#endif
#if FAN_PIN >= 0
  pinMode(FAN_PIN, OUTPUT);
  writeFan(0);                         // Fan OFF until the first temperature reading
#endif

  initializeSensors();
  connectToWiFi();

  if (wifiMode != WIFI_NONE) {
    server.begin();
    Serial.println("[HTTP] Web server started on port 80.");
  }

  readSensorData();
  lastSensorReadTime = millis();
  lastWiFiCheckTime  = millis();
  lastApRouterRetry  = millis();

  showWifiIcon(wifiHealthy());
}

// ====================================================================
// LOOP: Main Super-Loop
// ====================================================================
void loop() {
  unsigned long currentMillis = millis();

  // 1. Periodic non-blocking sensor acquisition (also updates sensor states)
  if (currentMillis - lastSensorReadTime >= SENSOR_READ_INTERVAL) {
    lastSensorReadTime = currentMillis;
    readSensorData();
  }

  // 2. Wi-Fi recovery with exponential back-off
  if (wifiModulePresent && currentMillis - lastWiFiCheckTime >= wifiCheckInterval) {
    lastWiFiCheckTime = currentMillis;
    if (wifiHealthy()) {
      wifiCheckInterval = WIFI_CHECK_MIN;
      maybeRetryRouterFromAP(currentMillis);
    } else {
      reconnectWiFi();
      if (wifiHealthy()) {
        wifiCheckInterval = WIFI_CHECK_MIN;
      } else {
        wifiCheckInterval = min(wifiCheckInterval * 2, WIFI_CHECK_MAX);
        Serial.print("[WIFI] Next recovery attempt in ");
        Serial.print(wifiCheckInterval / 1000);
        Serial.println(" s.");
      }
    }
  }

  // 3. Handle incoming web requests
  if (wifiMode != WIFI_NONE) handleWebRequests();
}

// ====================================================================
// Sensor state helpers
// ====================================================================
void updateHealth(SensorHealth &s, bool readOk, const char *failDetail, unsigned long now) {
  if (readOk) {
    s.everOk = true;
    s.lastSuccess = now;
    s.state = ST_OK;
    s.detail = "";
  } else {
    s.detail = failDetail;
    s.state = (s.everOk && (now - s.lastSuccess) <= STALE_TIMEOUT) ? ST_STALE : ST_FAULT;
  }
}

bool hasValue(const SensorHealth &s) {
  return s.state == ST_OK || s.state == ST_WARMUP || s.state == ST_STALE;
}

const char *stateCode(SensorState st) {
  switch (st) {
    case ST_OK:     return "ok";
    case ST_WARMUP: return "warmup";
    case ST_STALE:  return "stale";
    case ST_FAULT:  return "fault";
    default:        return "init";
  }
}

const char *stateLabel(SensorState st) {
  switch (st) {
    case ST_OK:     return "Online";
    case ST_WARMUP: return "Warming Up";
    case ST_STALE:  return "Data Stale";
    case ST_FAULT:  return "Sensor Fault";
    default:        return "Initializing";
  }
}

// Reads the BMP180 chip-ID register; returns true only if a BMP180/BMP085 answers.
bool bmpPresent() {
  Wire.beginTransmission(BMP180_I2C_ADDR);
  Wire.write(BMP180_CHIP_ID_REG);
  if (Wire.endTransmission() != 0) return false;
  if (Wire.requestFrom((uint8_t)BMP180_I2C_ADDR, (size_t)1) != 1) return false;
  return Wire.read() == BMP180_CHIP_ID;
}

// Burst-samples an analog pin at 14 bits.
// Returns the mean and the spread (max - min), both on the 0-1023 scale,
// plus the mean voltage.
AnalogBurst sampleAnalog(uint8_t pin) {
  int minAdc = ADC_MAX, maxAdc = 0;
  long sumAdc = 0;
  analogRead(pin);                       // Discard first sample after switching channel
  for (uint8_t i = 0; i < ANALOG_SAMPLES; i++) {
    int v = analogRead(pin);
    if (v < minAdc) minAdc = v;
    if (v > maxAdc) maxAdc = v;
    sumAdc += v;
    delayMicroseconds(500);
  }
  long mean14 = sumAdc / ANALOG_SAMPLES;
  AnalogBurst b;
  b.mean10   = (int)(mean14 >> ADC_TO_10BIT);
  b.spread10 = (maxAdc - minAdc) >> ADC_TO_10BIT;
  b.volts    = (float)mean14 * ADC_VREF / (float)ADC_MAX;
  return b;
}

// Open-circuit test for an analog input (two-sided, independent of level).
//  1. Pre-charge the pin HIGH with the internal pull-up, sample at once.
//  2. Pull it LOW for a few microseconds, sample at once.
// analogRead() switches the pin back to analog mode before sampling, which
// releases the pull-up / output driver. A pin driven by a sensor (a few
// kOhm source) snaps back to its real voltage in well under a microsecond,
// so both samples match. A floating pin keeps each charge: ~1023 then ~0.
// The LOW pulse lasts only a few microseconds and sinks at most ~1-5 mA
// from a sensor output, which is harmless.
// A floating pin with strong electrical noise pickup can occasionally look
// driven, so the test runs FLOAT_TRIALS times and any swing counts. A
// connected sensor never swings, so repeating cannot cause a false alarm.
bool analogPinFloating(uint8_t pin) {
  bool floating = false;
  for (uint8_t i = 0; i < FLOAT_TRIALS && !floating; i++) {
    pinMode(pin, INPUT_PULLUP);
    delayMicroseconds(100);
    int high10 = analogRead(pin) >> ADC_TO_10BIT;
    digitalWrite(pin, LOW);
    pinMode(pin, OUTPUT);
    int low10 = analogRead(pin) >> ADC_TO_10BIT;
    pinMode(pin, INPUT);
    floating = (high10 - low10) > FLOAT_SWING_MIN;
  }
  return floating;
}

// MQ135 resistance ratio Rs/R0 from raw readings (0-1023 scale).
// The module forms a divider: sensor Rs from VCC to AO, load RL from AO to
// GND, so Rs = RL * (1023 - raw) / raw. Dividing by the same expression for
// the baseline cancels RL and VCC. Higher pollution -> lower Rs -> lower ratio.
float mqRatio(int raw) {
  if (raw <= 0 || mqBaseline <= 0.0F) return NAN;
  float rs = (1023.0F - raw) / (float)raw;
  float r0 = (1023.0F - mqBaseline) / mqBaseline;
  return rs / r0;
}

// Air-quality level text, or nullptr when not available yet
const char *mqLevel() {
  if (!mqWarmupDone || isnan(lastAirRatio)) return nullptr;
  if (lastAirRatio >= MQ_RATIO_GOOD)     return "Good";
  if (lastAirRatio >= MQ_RATIO_MODERATE) return "Moderate";
  if (lastAirRatio >= MQ_RATIO_POOR)     return "Poor";
  return "Very Poor";
}

// ====================================================================
// Temperature status + cooling-fan actuator
// ====================================================================
const char *tempLevelName(TempLevel lv) {
  switch (lv) {
    case TL_GOOD:   return "Good";
    case TL_MEDIUM: return "Medium";
    case TL_HIGH:   return "High";
    default:        return nullptr;
  }
}

// Temperature at which a level starts (MEDIUM / HIGH)
float levelStartC(TempLevel lv) {
  return lv == TL_HIGH ? TEMP_HIGH_C : TEMP_MEDIUM_C;
}

void writeFan(uint8_t duty) {
#if FAN_PIN >= 0
#if FAN_PWM
  int v = map(duty, 0, 100, 0, 255);
  analogWrite(FAN_PIN, FAN_ACTIVE_LOW ? 255 - v : v);
#else
  bool on = duty > 0;
  digitalWrite(FAN_PIN, (on != (bool)FAN_ACTIVE_LOW) ? HIGH : LOW);
#endif
#else
  (void)duty;   // No fan wired: status only
#endif
}

void updateActuator() {
  TempLevel lv = TL_UNKNOWN;
  if (hasValue(dhtHealth) && !isnan(lastTemperature)) {
    float t = lastTemperature;
    lv = (tempLevel == TL_UNKNOWN) ? TL_GOOD : tempLevel;
    while (lv < TL_HIGH && t >= levelStartC((TempLevel)(lv + 1))) lv = (TempLevel)(lv + 1);
    while (lv > TL_GOOD && t < levelStartC(lv) - TEMP_HYST_C)    lv = (TempLevel)(lv - 1);
  }

  uint8_t duty = 0;
  if (lv == TL_HIGH)        duty = 100;
  else if (lv == TL_MEDIUM) duty = FAN_PWM ? 50 : 100;

  if (lv != tempLevel) {
    Serial.print("[ACTUATOR] Temperature status: ");
    Serial.print(tempLevelName(lv) ? tempLevelName(lv) : "Unknown (no DHT11 reading)");
    Serial.print(" -> cooling fan ");
    if (duty == 0) Serial.println("OFF");
    else { Serial.print("ON "); Serial.print(duty); Serial.println(" %"); }
  }
  tempLevel = lv;
  fanDuty = duty;
  writeFan(duty);
}

// ====================================================================
// FUNCTION: initializeSensors()
// ====================================================================
void initializeSensors() {
  Serial.println("[INIT] Initializing environmental sensors...");

  dht.begin();
  Serial.println("[INIT] DHT11 on D2 initialized (first valid read takes ~2 s).");

  Wire.begin();                // SDA = A4, SCL = A5 on the UNO R4 WiFi
  Wire.setClock(100000);       // Standard mode: most tolerant of long breadboard wires
  bmpAvailable = bmp.begin();
  lastBmpRetry = millis();
  if (bmpAvailable) {
    Serial.println("[INIT] BMP180 found at 0x77 and initialized.");
  } else {
    Serial.println("[WARN] BMP180 not detected at 0x77! Check SDA->A4, SCL->A5, VCC->3.3V, GND.");
  }

  Serial.print("[INIT] MQ135 on A0 (14-bit ADC, reported 0-1023). Warm-up: ");
  Serial.print(MQ135_WARMUP_MS / 1000);
  Serial.println(" s.");
  if (MQ_BASELINE_RAW > 0) { Serial.print("[INIT] MQ135 clean-air baseline (fixed): "); Serial.println(MQ_BASELINE_RAW); }
  else Serial.println("[INIT] MQ135 baseline: AUTO (learned 1 min after warm-up; keep the air clean then).");
  Serial.print("[INIT] Altitude for sea-level pressure: "); Serial.print(ALTITUDE_M, 0);
  Serial.println(ALTITUDE_M > 0.0F ? " m" : " m (station pressure reported; set ALTITUDE_M)");
  Serial.print("[INIT] Rain board AO on A1. Power gating: ");
#if RAIN_POWER_PIN >= 0
  Serial.print("ON (D"); Serial.print(RAIN_POWER_PIN); Serial.println(")");
#else
  Serial.println("OFF (VCC on 5V)");
#endif
}

// ====================================================================
// FUNCTION: readSensorData()
// Independent verification for each sensor; never reports fake data.
// Worst-case blocking time ~70 ms (BMP180 conversion + analog bursts).
// ====================================================================
void readSensorData() {
  unsigned long now = millis();

  // ------------------------------------------------------------------
  // A. DHT11 Temperature & Relative Humidity
  // ------------------------------------------------------------------
  float h = dht.readHumidity();
  float t = dht.readTemperature(); // Celsius
  const char *dhtFail = "";
  if (isnan(h) || isnan(t)) {
    dhtFail = "No response / checksum error";
  } else if (t < DHT_TEMP_MIN || t > DHT_TEMP_MAX || h < DHT_HUM_MIN || h > DHT_HUM_MAX) {
    dhtFail = "Implausible value (-10..60 C, 1..100 %RH)";
  }
  bool dhtOk = (dhtFail[0] == '\0');
  if (dhtOk) {
    // Range check above uses the RAW reading; calibration offsets apply after.
    lastTemperature = t + DHT_TEMP_OFFSET_C;
    lastHumidity    = constrain(h + DHT_HUM_OFFSET_PCT, 0.0F, 100.0F);
  }
  updateHealth(dhtHealth, dhtOk, dhtFail, now);

  // ------------------------------------------------------------------
  // B. BMP180 Atmospheric Pressure Sensor
  // ------------------------------------------------------------------
  if (!bmpAvailable && (now - lastBmpRetry >= BMP_RETRY_INTERVAL)) {
    lastBmpRetry = now;
    if (bmp.begin()) {
      bmpAvailable = true;
      Serial.println("[BMP180] Sensor re-initialized.");
    }
  }

  const char *bmpFail = "";
  float p = NAN, bt = NAN;
  if (!bmpAvailable) {
    bmpFail = "Not detected on I2C bus";
  } else if (!bmpPresent()) {
    bmpFail = "Not detected on I2C bus";
    bmpAvailable = false;
    lastBmpRetry = now;
  } else {
    bt = bmp.readTemperature();      // Celsius
    p  = bmp.readPressure() / 100.0F; // Pa to hPa (station pressure)
    if (isnan(p) || p < PRESS_MIN || p > PRESS_MAX) {
      bmpFail = "Out of plausible range (300-1100 hPa)";
      bmpAvailable = false;   // Force a full re-init (calibration may be corrupt)
      lastBmpRetry = now;
    }
  }
  bool bmpOk = (bmpFail[0] == '\0');
  if (bmpOk) {
    lastStationPressure = p + PRESS_OFFSET_HPA;
    lastBmpTemperature  = bt + BMP_TEMP_OFFSET_C;
    // Barometric formula (standard atmosphere): P0 = P / (1 - h/44330)^5.255
    lastPressure = (ALTITUDE_M > 0.0F)
                 ? lastStationPressure / pow(1.0F - ALTITUDE_M / 44330.0F, 5.255F)
                 : lastStationPressure;
  }
  updateHealth(bmpHealth, bmpOk, bmpFail, now);

  // ------------------------------------------------------------------
  // C. MQ135 Air Quality Sensor (raw ADC, 0-1023 scale; NOT ppm / AQI)
  // ------------------------------------------------------------------
  // Rails indicate a short or open heater/ground. A large spread within
  // the burst indicates a floating (unplugged) input. A floating pin can
  // still look stable, so the connection is reported as unverifiable.
  AnalogBurst mq = sampleAnalog(MQ135_PIN);
  const char *mqFail = "";
  if (mq.mean10 < MQ_ADC_MIN || mq.mean10 > MQ_ADC_MAX) {
    mqFail = "ADC at rail (short / open circuit)";
  } else if (analogPinFloating(MQ135_PIN)) {
    mqFail = "Not connected (A0 floating)";
  } else if (mq.spread10 > MQ_NOISE_MAX) {
    mqFail = "Unstable signal (input may be floating)";
  }
  bool mqOk = (mqFail[0] == '\0');
  if (mqOk) { lastAirRaw = mq.mean10; lastAirVolts = mq.volts; }
  updateHealth(mqHealth, mqOk, mqFail, now);
  if (mqOk && !mqConnected) {
    // Sensor just appeared (boot or hot-plug): the heater is cold, start warm-up
    mqConnected = true;
    mqWarmupDone = false;
    mqWarmStart = now;
    mqBaselineSum = 0;            // Discard any partial auto-baseline
    mqBaselineCount = 0;
  }
  if (mqHealth.state == ST_FAULT) mqConnected = false;   // Gone for > STALE_TIMEOUT
  if (mqConnected && !mqWarmupDone && now - mqWarmStart >= MQ135_WARMUP_MS) mqWarmupDone = true;
  if (mqOk && !mqWarmupDone) mqHealth.state = ST_WARMUP;

  // Auto-baseline: average the first MQ_BASELINE_SAMPLES good reads after warm-up
  if (mqOk && mqWarmupDone && mqBaseline <= 0.0F) {
    mqBaselineSum += mq.mean10;
    if (++mqBaselineCount >= MQ_BASELINE_SAMPLES) {
      mqBaseline = (float)mqBaselineSum / mqBaselineCount;
      Serial.print("[MQ135] Baseline learned: ");
      Serial.print((int)(mqBaseline + 0.5F));
      Serial.println("  -> put this in MQ_BASELINE_RAW for a fixed baseline.");
    }
  }
  if (mqOk && mqWarmupDone && mqBaseline > 0.0F) lastAirRatio = mqRatio(mq.mean10);

  // ------------------------------------------------------------------
  // D. Rain board analog output (A1) with hysteresis
  // ------------------------------------------------------------------
#if RAIN_POWER_PIN >= 0
  digitalWrite(RAIN_POWER_PIN, HIGH);
  delay(RAIN_SETTLE_MS);
#endif
  AnalogBurst rn = sampleAnalog(RAIN_AO_PIN);
  bool rainFloating = analogPinFloating(RAIN_AO_PIN);
#if RAIN_POWER_PIN >= 0
  digitalWrite(RAIN_POWER_PIN, LOW);
#endif

  const char *rainFail = "";
  if (rn.mean10 < RAIN_SHORT_BELOW) {
    rainFail = "AO at 0 V (board unpowered / short)";
  } else if (rainFloating) {
    rainFail = "Not connected (A1 floating)";
  } else if (rn.spread10 > RAIN_NOISE_MAX) {
    rainFail = "Unstable signal (input may be floating)";
  }
  bool rainOk = (rainFail[0] == '\0');
  if (rainOk) {
    lastRainRaw = rn.mean10;
    if (rn.mean10 < RAIN_WET_BELOW)       lastRainState = 1;
    else if (rn.mean10 > RAIN_DRY_ABOVE)  lastRainState = 0;
    else if (lastRainState < 0)           lastRainState = 0;   // First read in the dead band
    // Otherwise inside the hysteresis band: keep previous state
  }
  updateHealth(rainHealth, rainOk, rainFail, now);

  // ------------------------------------------------------------------
  // E. Temperature status -> cooling fan
  // ------------------------------------------------------------------
  updateActuator();

  // Debug Serial Output
  Serial.print("[DATA] Temp: ");
  if (hasValue(dhtHealth)) { Serial.print(lastTemperature, 1); Serial.print(" C"); }
  else { Serial.print("null"); }
  Serial.print(" | Hum: ");
  if (hasValue(dhtHealth)) { Serial.print(lastHumidity, 0); Serial.print(" %"); }
  else { Serial.print("null"); }
  Serial.print(" ["); Serial.print(stateLabel(dhtHealth.state)); Serial.print("]");

  Serial.print(" | Press: ");
  if (hasValue(bmpHealth)) { Serial.print(lastPressure, 1); Serial.print(" hPa"); }
  else { Serial.print("null"); }
  Serial.print(" ["); Serial.print(stateLabel(bmpHealth.state)); Serial.print("]");

  Serial.print(" | MQ135: ");
  Serial.print(mq.mean10); Serial.print(" ("); Serial.print(mq.volts, 2);
  Serial.print(" V, spread "); Serial.print(mq.spread10); Serial.print(")");
  if (hasValue(mqHealth) && mqLevel() != nullptr) {
    Serial.print(" ratio "); Serial.print(lastAirRatio, 2);
    Serial.print(" = "); Serial.print(mqLevel());
  }
  Serial.print(" ["); Serial.print(stateLabel(mqHealth.state));
  if (mqHealth.detail[0]) { Serial.print(": "); Serial.print(mqHealth.detail); }
  Serial.print("]");

  Serial.print(" | Rain AO: ");
  Serial.print(rn.mean10); Serial.print(" -> ");
  if (!hasValue(rainHealth)) Serial.print("Unknown");
  else Serial.print(lastRainState == 1 ? "Rain Detected" : "No Rain");
  Serial.print(" ["); Serial.print(stateLabel(rainHealth.state));
  if (rainHealth.detail[0]) { Serial.print(": "); Serial.print(rainHealth.detail); }
  Serial.print("]");

  Serial.print(" | Status: ");
  Serial.print(tempLevelName(tempLevel) ? tempLevelName(tempLevel) : "Unknown");
  Serial.print(", fan ");
  if (fanDuty == 0) Serial.println("OFF");
  else { Serial.print(fanDuty); Serial.println(" %"); }
}

// renderBitmap is a macro, so it cannot take a ?: expression
void showWifiIcon(bool ok) {
  if (ok) matrix.renderBitmap(iconReadyCloud, 8, 12);
  else    matrix.renderBitmap(iconError, 8, 12);
}

// ====================================================================
// Wi-Fi: station mode first, access-point fallback
// ====================================================================
bool startAccessPoint() {
  WiFi.disconnect();
  delay(200);
  uint8_t apStatus = WiFi.beginAP(SECRET_AP_SSID, SECRET_AP_PASS);
  if (apStatus == WL_AP_LISTENING) {
    wifiMode = WIFI_AP;
    Serial.print("[WIFI] Access point ready. Join network: ");
    Serial.println(SECRET_AP_SSID);
    Serial.print("[WIFI] Dashboard: http://");
    Serial.println(WiFi.softAPIP());
    return true;
  }
  Serial.println("[WIFI] Access point could not start.");
  return false;
}

// Waits briefly for DHCP, then logs the address
void reportStationConnected(const char *prefix) {
  unsigned long t0 = millis();
  while (WiFi.localIP() == IPAddress(0, 0, 0, 0) && millis() - t0 < 5000) delay(100);
  wifiMode = WIFI_STATION;
  Serial.print(prefix);
  Serial.println(WiFi.localIP());
  Serial.print("[WIFI] Signal strength: ");
  Serial.print(WiFi.RSSI());
  Serial.println(" dBm (better than -70 is reliable)");
}

void connectToWiFi() {
  if (WiFi.status() == WL_NO_MODULE) {
    // Do not halt: the sensors and Serial output still work without Wi-Fi.
    Serial.println("[ERROR] ESP32-S3 Wi-Fi module not responding. Running offline (Serial only).");
    wifiModulePresent = false;
    wifiMode = WIFI_NONE;
    matrix.renderBitmap(iconError, 8, 12);
    return;
  }

  String fv = WiFi.firmwareVersion();
  if (fv < WIFI_FIRMWARE_LATEST_VERSION) {
    Serial.print("[WIFI] Firmware ");
    Serial.print(fv);
    Serial.print(" is older than ");
    Serial.print(WIFI_FIRMWARE_LATEST_VERSION);
    Serial.println(". Update it (IDE: Tools > Firmware Updater) if Wi-Fi is unstable.");
  }

#ifdef USE_ROUTER_WIFI
  Serial.print("[WIFI] Joining router: ");
  Serial.println(SECRET_SSID);
  WiFi.setTimeout(STA_CONNECT_TIMEOUT);       // WiFi.begin() blocks up to this long
  if (WiFi.begin(SECRET_SSID, SECRET_PASS) == WL_CONNECTED) {
    reportStationConnected("[WIFI] Connected. Dashboard: http://");
  } else {
    Serial.println("[WIFI] Could not join router. Starting fallback access point...");
    if (!startAccessPoint()) wifiMode = WIFI_NONE;
  }
  WiFi.setTimeout(STA_RECONNECT_TIMEOUT);     // Keep runtime reconnects short
#else
  // Access-point only: no router credentials are compiled in.
  Serial.println("[WIFI] Access-point mode (no router configured).");
  if (!startAccessPoint()) wifiMode = WIFI_NONE;
#endif
}

// A healthy link means: station associated, or AP up (with or without clients).
bool wifiHealthy() {
  if (!wifiModulePresent) return false;
  uint8_t st = WiFi.status();
  if (wifiMode == WIFI_STATION) return st == WL_CONNECTED;
  if (wifiMode == WIFI_AP)      return st == WL_AP_LISTENING || st == WL_AP_CONNECTED;
  return false;
}

void reconnectWiFi() {
  wifiReconnectAttempts++;
  Serial.print("[WIFI] Link lost (status ");
  Serial.print(WiFi.status());
  Serial.print("). Recovery attempt #");
  Serial.println(wifiReconnectAttempts);
  matrix.renderBitmap(iconConnecting, 8, 12);

  bool ok = false;
#ifdef USE_ROUTER_WIFI
  if (wifiMode == WIFI_AP) {
    ok = startAccessPoint();
  } else {
    // Station mode, or nothing came up at boot: try the router (blocks <= STA_RECONNECT_TIMEOUT)
    WiFi.disconnect();
    ok = (WiFi.begin(SECRET_SSID, SECRET_PASS) == WL_CONNECTED);
    if (ok) {
      reportStationConnected("[WIFI] Reconnected. Dashboard: http://");
      server.begin();
    }
  }
#else
  ok = startAccessPoint();
  if (ok) server.begin();
#endif
  showWifiIcon(ok);
}

// In AP fallback with nobody connected, periodically try the router again.
void maybeRetryRouterFromAP(unsigned long now) {
#ifndef USE_ROUTER_WIFI
  (void)now;   // No router configured: stay in access-point mode
  return;
#else
  if (wifiMode != WIFI_AP) return;
  if (now - lastApRouterRetry < AP_ROUTER_RETRY_MS) return;
  lastApRouterRetry = now;
  if (WiFi.status() == WL_AP_CONNECTED) return;   // Don't kick an active dashboard user

  Serial.println("[WIFI] AP mode: retrying the router...");
  matrix.renderBitmap(iconConnecting, 8, 12);
  if (WiFi.begin(SECRET_SSID, SECRET_PASS) == WL_CONNECTED) {
    reportStationConnected("[WIFI] Router joined. Dashboard: http://");
    server.begin();
    showWifiIcon(true);
  } else {
    Serial.println("[WIFI] Router still unavailable. Restoring access point.");
    showWifiIcon(startAccessPoint());
  }
#endif
}

// ====================================================================
// FUNCTION: handleWebRequests()
// Reads only the request line (bounded by REQUEST_TIMEOUT_MS), parses
// method + path, then routes. One client at a time.
// ====================================================================
void handleWebRequests() {
  WiFiClient client = server.available();
  if (!client) return;

  char line[MAX_REQUEST_LINE + 1];
  size_t len = 0;
  bool gotLine = false;
  unsigned long start = millis();

  while (client.connected() && millis() - start < REQUEST_TIMEOUT_MS) {
    if (!client.available()) continue;
    char c = client.read();
    if (c == '\n') { gotLine = true; break; }
    if (c != '\r' && len < MAX_REQUEST_LINE) line[len++] = c;
  }
  line[len] = '\0';

  if (!gotLine) {
    client.stop();
    return;
  }

  // Request line: METHOD SP PATH SP VERSION
  char *method = strtok(line, " ");
  char *path   = method ? strtok(NULL, " ") : NULL;
  if (path) {
    char *query = strchr(path, '?');
    if (query) *query = '\0';
  }

  if (!method || !path) {
    sendSimpleResponse(client, "400 Bad Request", "Bad Request");
  } else if (strcmp(method, "GET") != 0) {
    sendSimpleResponse(client, "405 Method Not Allowed", "Method Not Allowed");
  } else if (strcmp(path, "/data") == 0) {
    serveDataJSON(client);
  } else if (strcmp(path, "/") == 0 || strcmp(path, "/index.html") == 0) {
    serveDashboard(client);
  } else {
    sendSimpleResponse(client, "404 Not Found", "Not Found");
  }

  // Discard any remaining request headers that already arrived
  while (client.available()) client.read();
  client.stop();
}

void sendSimpleResponse(WiFiClient &client, const char *status, const char *body) {
  client.print("HTTP/1.1 ");
  client.println(status);
  client.println("Content-Type: text/plain");
  client.println("Connection: close");
  client.println();
  client.println(body);
}

// ====================================================================
// FUNCTION: serveDashboard(client)
// Streams the page from flash in chunks; retries a chunk that fails to
// send and gives up after SEND_TIMEOUT_MS.
// ====================================================================
void serveDashboard(WiFiClient &client) {
  const size_t totalLen = sizeof(INDEX_HTML) - 1;

  client.println("HTTP/1.1 200 OK");
  client.println("Content-Type: text/html; charset=UTF-8");
  client.print("Content-Length: ");
  client.println(totalLen);
  client.println("Connection: close");
  client.println();

  const uint8_t *ptr = (const uint8_t *)INDEX_HTML;
  size_t sent = 0;
  uint8_t failures = 0;
  unsigned long start = millis();

  while (sent < totalLen) {
    if (!client.connected() || millis() - start > SEND_TIMEOUT_MS) break;
    size_t len = totalLen - sent;
    if (len > SEND_CHUNK_SIZE) len = SEND_CHUNK_SIZE;
    size_t n = client.write(ptr + sent, len);
    if (n == 0) {
      if (++failures > 5) break;
      delay(5);
      continue;
    }
    failures = 0;
    sent += n;
  }

  if (sent < totalLen) {
    Serial.print("[HTTP] Dashboard send incomplete: ");
    Serial.print(sent);
    Serial.print(" / ");
    Serial.print(totalLen);
    Serial.println(" bytes.");
  }
}

// ====================================================================
// FUNCTION: serveDataJSON(client)
// Real-time telemetry. Values are null unless the sensor has a value
// (state ok / warmup / stale). "age" is seconds since the last valid read.
// Field names are unchanged from the original firmware so the dashboard
// keeps working; airQualityVolts and rainRaw are additional fields.
// ====================================================================
void formatFloat(char *buf, size_t size, float v, bool valid, uint8_t decimals) {
  if (!valid || isnan(v)) { strncpy(buf, "null", size); buf[size - 1] = '\0'; return; }
  char tmp[16];
  dtostrf(v, 1, decimals, tmp);
  strncpy(buf, tmp, size);
  buf[size - 1] = '\0';
}

void formatAge(char *buf, size_t size, const SensorHealth &s, unsigned long now) {
  if (!s.everOk) snprintf(buf, size, "null");
  else snprintf(buf, size, "%lu", (now - s.lastSuccess) / 1000UL);
}

void serveDataJSON(WiFiClient &client) {
  unsigned long now = millis();

  char tempStr[16], humStr[16], pressStr[16], airStr[16], airVStr[16], rainStr[8], rainRawStr[8];
  formatFloat(tempStr,  sizeof(tempStr),  lastTemperature, hasValue(dhtHealth), 1);
  formatFloat(humStr,   sizeof(humStr),   lastHumidity,    hasValue(dhtHealth), 1);
  formatFloat(pressStr, sizeof(pressStr), lastPressure,    hasValue(bmpHealth), 1);
  formatFloat(airVStr,  sizeof(airVStr),  lastAirVolts,    hasValue(mqHealth),  2);
  char ratioStr[16], levelStr[16], stPressStr[16], bmpTStr[16];
  formatFloat(ratioStr,   sizeof(ratioStr),   lastAirRatio,        hasValue(mqHealth) && mqLevel() != nullptr, 2);
  formatFloat(stPressStr, sizeof(stPressStr), lastStationPressure, hasValue(bmpHealth), 1);
  formatFloat(bmpTStr,    sizeof(bmpTStr),    lastBmpTemperature,  hasValue(bmpHealth), 1);
  if (hasValue(mqHealth) && mqLevel() != nullptr) snprintf(levelStr, sizeof(levelStr), "\"%s\"", mqLevel());
  else strcpy(levelStr, "null");
  if (hasValue(mqHealth)) snprintf(airStr, sizeof(airStr), "%d", lastAirRaw);
  else strcpy(airStr, "null");
  if (!hasValue(rainHealth)) { strcpy(rainStr, "null"); strcpy(rainRawStr, "null"); }
  else {
    strcpy(rainStr, lastRainState == 1 ? "true" : "false");
    snprintf(rainRawStr, sizeof(rainRawStr), "%d", lastRainRaw);
  }

  char dhtAge[12], bmpAge[12], mqAge[12], rainAge[12];
  formatAge(dhtAge,  sizeof(dhtAge),  dhtHealth,  now);
  formatAge(bmpAge,  sizeof(bmpAge),  bmpHealth,  now);
  formatAge(mqAge,   sizeof(mqAge),   mqHealth,   now);
  formatAge(rainAge, sizeof(rainAge), rainHealth, now);

  const char *modeStr = (wifiMode == WIFI_STATION) ? "station" : (wifiMode == WIFI_AP ? "ap" : "none");
  char rssiStr[12];
  if (wifiMode == WIFI_STATION) snprintf(rssiStr, sizeof(rssiStr), "%ld", (long)WiFi.RSSI());
  else strcpy(rssiStr, "null");   // RSSI has no meaning when the board is the access point

  char tempLevelStr[12], medStr[12], highStr[12];
  if (tempLevelName(tempLevel)) snprintf(tempLevelStr, sizeof(tempLevelStr), "\"%s\"", tempLevelName(tempLevel));
  else strcpy(tempLevelStr, "null");
  formatFloat(medStr,  sizeof(medStr),  TEMP_MEDIUM_C, true, 1);
  formatFloat(highStr, sizeof(highStr), TEMP_HIGH_C,   true, 1);

  long warmupLeft = 0;
  if (mqConnected && !mqWarmupDone) {
    unsigned long warmed = now - mqWarmStart;
    if (warmed < MQ135_WARMUP_MS) warmupLeft = (long)((MQ135_WARMUP_MS - warmed) / 1000UL);
  }

  int n = snprintf(jsonBuf, sizeof(jsonBuf),
    "{"
    "\"uptime\":%lu,"
    "\"temperature\":%s,"
    "\"humidity\":%s,"
    "\"pressure\":%s,"
    "\"airQualityRaw\":%s,"
    "\"airQualityVolts\":%s,"
    "\"airQualityRatio\":%s,"
    "\"airQualityLevel\":%s,"
    "\"stationPressure\":%s,"
    "\"bmpTemperature\":%s,"
    "\"rainfall\":%s,"
    "\"rainRaw\":%s,"
    "\"tempLevel\":%s,"
    "\"actuator\":{\"device\":\"Cooling Fan\",\"on\":%s,\"duty\":%u,\"pin\":%d,\"mediumC\":%s,\"highC\":%s},"
    "\"sensors\":{"
      "\"dht11\":{\"state\":\"%s\",\"status\":\"%s\",\"detail\":\"%s\",\"age\":%s},"
      "\"bmp180\":{\"state\":\"%s\",\"status\":\"%s\",\"detail\":\"%s\",\"age\":%s},"
      "\"mq135\":{\"state\":\"%s\",\"status\":\"%s\",\"detail\":\"%s\",\"age\":%s,"
        "\"verifiable\":false,\"unit\":\"raw ADC (0-1023), not ppm or AQI\",\"warmupRemaining\":%ld},"
      "\"rain\":{\"state\":\"%s\",\"status\":\"%s\",\"detail\":\"%s\",\"age\":%s,\"verifiable\":false}"
    "},"
    "\"wifi\":{\"mode\":\"%s\",\"rssi\":%s}"
    "}",
    now / 1000UL,
    tempStr, humStr, pressStr, airStr, airVStr, ratioStr, levelStr, stPressStr, bmpTStr, rainStr, rainRawStr,
    tempLevelStr, fanDuty > 0 ? "true" : "false", (unsigned)fanDuty, (int)FAN_PIN, medStr, highStr,
    stateCode(dhtHealth.state),  stateLabel(dhtHealth.state),  dhtHealth.detail,  dhtAge,
    stateCode(bmpHealth.state),  stateLabel(bmpHealth.state),  bmpHealth.detail,  bmpAge,
    stateCode(mqHealth.state),   stateLabel(mqHealth.state),   mqHealth.detail,   mqAge, warmupLeft,
    stateCode(rainHealth.state), stateLabel(rainHealth.state), rainHealth.detail, rainAge,
    modeStr, rssiStr
  );
  if (n < 0 || n >= (int)sizeof(jsonBuf)) {
    sendSimpleResponse(client, "500 Internal Server Error", "JSON buffer overflow");
    return;
  }

  client.println("HTTP/1.1 200 OK");
  client.println("Content-Type: application/json");
  client.println("Cache-Control: no-store");
  client.println("Access-Control-Allow-Origin: *");
  client.print("Content-Length: ");
  client.println(n);
  client.println("Connection: close");
  client.println();
  client.write((const uint8_t *)jsonBuf, (size_t)n);
}

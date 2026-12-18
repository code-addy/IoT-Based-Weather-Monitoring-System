# IoT Weather Monitoring System using Arduino UNO R4 WiFi

An **Arduino UNO R4 WiFi** reads four environmental sensors (DHT11, BMP180, MQ135, LM393 rain sensor) and serves a live web dashboard directly from the board. No cloud service and no internet connection are needed. The dashboard draws its own charts, so it works offline too.

---

## 📂 Project Structure

```
Weather Monitoring/
│
├── arduino_weather_station/              # Main Arduino firmware
│   ├── arduino_weather_station.ino       # UNO R4 WiFi sketch
│   ├── dashboard.h                       # GENERATED from web_preview/ (do not edit)
│   ├── secrets.h                         # Your Wi-Fi credentials (gitignored)
│   └── secrets.h.example                 # Template for secrets.h
│
├── web_preview/                          # Dashboard source (single source of truth)
│   ├── index.html                        # Page markup
│   ├── style.css                         # Dark-mode stylesheet
│   └── app.js                            # Polling, canvas charts, sensor states, simulator
│
├── tools/
│   └── build_dashboard.mjs               # Inlines web_preview/ into dashboard.h
│
├── sensor_diagnostics/                   # Run first: tests each sensor on Serial
├── CIRCUIT_DIAGRAM.txt                   # Wiring schematic & breadboard guide
├── PROJECT_REPORT.md                     # College project report
└── README.md                             # This file
```

---

## 📶 How the Board Connects (Wi-Fi Mode)

1. **Station mode (normal):** at boot the board joins the 2.4 GHz network in `secrets.h` (`SECRET_SSID` / `SECRET_PASS`). The Serial Monitor prints the dashboard address, e.g. `http://192.168.1.105`. Any phone, tablet or PC on the same network can open it. If the router drops out later, the board tries to rejoin every 10 seconds.
2. **Fallback access point:** if the router cannot be joined within about 20 seconds at boot, the board creates its own network called `SECRET_AP_SSID` (default `WeatherStation_AP`). Join that network with `SECRET_AP_PASS`, then open the address printed on Serial (usually `http://192.168.4.1`). To try the router again, reboot the board.

The dashboard's **Wi-Fi** field shows the signal strength (dBm) in station mode. In access-point mode it shows "Board access point (signal n/a)", because the board itself is the network.

---

## ⚡ Quick Start Guide

### Step 1: Configure Wi-Fi
1. Install the **Arduino IDE** (v2.2+) and open `arduino_weather_station/arduino_weather_station.ino`.
2. Copy `secrets.h.example` to `secrets.h` (a placeholder `secrets.h` is already included).
3. Replace `"YOUR_WIFI_SSID_HERE"` and `"YOUR_WIFI_PASSWORD_HERE"` with your 2.4 GHz Wi-Fi network credentials (router or smartphone hotspot).
4. Change `SECRET_AP_PASS` to your own password of 8 or more characters.

`secrets.h` is listed in `.gitignore`. Never commit it.

### Step 2: Install Required Libraries
`Tools` → `Manage Libraries...` (or `Ctrl+Shift+I`):
- **`DHT sensor library`** by Adafruit
- **`Adafruit Unified Sensor`** by Adafruit
- **`Adafruit BMP085 Library`** by Adafruit

`WiFiS3` and `Arduino_LED_Matrix` come with the Arduino UNO R4 Boards package.

### Step 3: Wire the Sensors
See [`CIRCUIT_DIAGRAM.txt`](./CIRCUIT_DIAGRAM.txt):
- **DHT11**: VCC → 5V, GND → GND, DATA → **D2**
- **Rain board (LM393 + pad)**: VCC → 5V, GND → GND, AO → **A1** (DO not used)
- **MQ135 Gas Sensor**: VCC → 5V, GND → GND, AO → **A0** (DO not used)
- **BMP180 Barometer**: VCC → **3.3V**, GND → GND, SDA → **A4**, SCL → **A5** (same signals as the SDA/SCL header pins)

Optionally, upload `sensor_diagnostics/sensor_diagnostics.ino` first to check each sensor on the Serial Monitor.

### Step 4: Upload and Monitor
1. `Tools` → `Board` → `Arduino Renesas UNO R4 Boards` → `Arduino UNO R4 WiFi`, and select the COM port.
2. Click **Upload**.
3. Open the **Serial Monitor** at **115200 baud** and note the dashboard address.

### Step 5: Open the Dashboard
Browse to `http://<BOARD_IP>/` from a device on the same network (or on the fallback access point). Readings refresh every 3 seconds. Temperature and humidity are charted over the last 20 updates.

---

## 🔎 Reading the Dashboard

Every sensor follows the same states, in both the firmware and the dashboard:

| State | Badge | Meaning |
| :--- | :--- | :--- |
| `init` | Initializing | No reading attempted yet |
| `ok` | Online | Latest reading was valid |
| `warmup` | Warming Up | Valid reading, but the MQ135 heater is still warming up (first 2 minutes after power-on) |
| `stale` | Data Stale | Latest reading failed. The last valid value (under 8 s old) is still shown, dimmed. |
| `fault` | Sensor Fault | No valid reading for over 8 s. The value is hidden and the reason is shown. |

- **"updated N s ago"** shows how long ago the sensor's last valid reading was taken. The board has no real-time clock, so the dashboard shows ages rather than times of day.
- **DHT11** readings are rejected only if physically implausible (below -10 or above 60 °C, or outside 1–100 %RH). Humidity above 90 %RH is common in the tropics and is shown as a normal reading, even though the DHT11 is less accurate there.
- **MQ135** values are **raw ADC counts on a 0–1023 scale** (sampled at 14 bits; `airQualityVolts` gives the voltage), **not ppm or an air-quality index**. A burst-noise check flags floating or unstable inputs, but a disconnected pin can still look stable, so the badge reads **"Online · Unverified"**.
- **Rain sensor** is read from its analog output (A1, `rainRaw`, ~1000 dry, lower when wet). A reading near 0 V is reported as a fault (board unpowered or shorted), and an unconnected A0/A1 is detected by briefly pre-charging the pin with its pull-up (a floating pin stays high, a real sensor output does not). Its badge also reads "Online · Unverified".

### `/data` JSON
```json
{
  "uptime": 512,
  "temperature": 27.4, "humidity": 63.0, "pressure": 1012.6,
  "airQualityRaw": 331, "rainfall": false,
  "sensors": {
    "dht11":  { "state": "ok", "status": "Online", "detail": "", "age": 1 },
    "bmp180": { "state": "fault", "status": "Sensor Fault", "detail": "Not detected on I2C bus", "age": null },
    "mq135":  { "state": "ok", "status": "Online", "detail": "", "age": 1,
                "verifiable": false, "unit": "raw ADC (0-1023), not ppm or AQI", "warmupRemaining": 0 },
    "rain":   { "state": "ok", "status": "Online", "detail": "", "age": 1, "verifiable": false }
  },
  "wifi": { "mode": "station", "rssi": -61 }
}
```
`age` is the number of seconds since the last valid reading (`null` if there has never been one). `wifi.rssi` is `null` in access-point mode.

---

## 🌐 Browser Preview (Without Hardware)
Double-click `web_preview/index.html`. It opens in **Demo Simulator** mode, which produces the same JSON as the board. The fault buttons let you disconnect sensors (watch them go Online → Data Stale → Sensor Fault), toggle rain, and simulate a reboot (to see the MQ135 warm-up). Choose **Arduino Board (Live)** and enter the board's IP to view real data instead.

---

## 🛠️ Changing the Dashboard
`web_preview/` is the only source for the dashboard. After editing `index.html`, `style.css` or `app.js`, regenerate the embedded copy and re-upload the sketch:

```
node tools/build_dashboard.mjs          # writes arduino_weather_station/dashboard.h
node tools/build_dashboard.mjs --check  # fails if dashboard.h is out of date
```

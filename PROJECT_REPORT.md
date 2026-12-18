# IoT-Based Weather Monitoring System Using Arduino UNO R4 WiFi

---

## 1. Project Title
**Design and Implementation of an IoT-Based Real-Time Environmental and Weather Monitoring System using Arduino UNO R4 WiFi**

---

## 2. Abstract
Accurate, real-time localized environmental monitoring is essential for agricultural management, smart building climate control, urban planning, and micro-climate research. Conventional meteorological stations are often bulky, expensive, and lack localized spatial resolution. This project presents a compact, cost-effective, and fully autonomous IoT-based weather monitoring station developed using the **Arduino UNO R4 WiFi** microcontroller board. The system integrates a **DHT11** temperature and humidity sensor, a **BMP180** barometric pressure sensor, an **MQ135** hazardous gas sensor, and a resistive **LM393 rain sensor module**. 

The microcontroller runs a non-blocking firmware architecture that samples sensor metrics, updates the onboard 12×8 LED matrix with system status animations, and serves an interactive web dashboard over the local Wi-Fi network. By implementing a REST-style JSON telemetry endpoint (`/data`), sensor updates stream dynamically to client web browsers using asynchronous JavaScript fetch requests and self-contained HTML5 canvas charts, without page reloads, external libraries or cloud dependencies. The board joins an existing Wi-Fi network and falls back to its own access point when no router is available. Each sensor reports an explicit health state (Online, Warming Up, Data Stale, Sensor Fault) so that missing or invalid data is never shown as a real reading. A laboratory test plan covering sensor response, fault handling and network recovery is defined in Section 14; its hardware results have not yet been measured.

---

## 3. Introduction
Weather conditions such as ambient temperature, relative humidity, atmospheric pressure, air purity, and precipitation directly influence daily human comfort, industrial processes, and ecological balance. With the rise of the Internet of Things (IoT), physical devices can be seamlessly interconnected to gather, process, and distribute environmental data over computer networks.

Microcontroller platforms such as the Arduino ecosystem have transformed embedded systems by lowering the barrier to entry for rapid prototyping. The introduction of the **Arduino UNO R4 WiFi**—combining a 32-bit Renesas RA4M1 ARM Cortex-M4 microprocessor with an onboard ESP32-S3 wireless coprocessor and a 12×8 LED matrix—presents an ideal foundation for self-hosted IoT telemetry stations. This project leverages these integrated hardware capabilities to build a complete meteorological station that acquires sensor readings and serves an aesthetic, responsive web dashboard directly to connected clients on the local network.

---

## 4. Problem Statement
Commercial weather monitoring equipment is frequently cost-prohibitive for domestic, educational, and small-scale agricultural applications. Furthermore, publicly accessible weather forecasts provided by commercial APIs or television broadcasts report regional averages collected from centralized airport weather stations miles away. These macro-forecasts fail to capture micro-climatic variations, indoor air stagnation, or localized rainfall events occurring within a specific greenhouse, classroom, or server room.

Additionally, many hobbyist IoT tutorials rely on proprietary third-party cloud services (e.g., Blynk, ThingSpeak, Adafruit IO), which introduce third-party subscription paywalls, latency, internet dependency, and privacy risks. There is an urgent need for a self-hosted, open-source, and locally contained weather monitoring solution that functions reliably within a private local network while delivering a modern user experience.

---

## 5. Objectives

### General Objective
To design, wire, program, and evaluate a fully functional, self-hosted IoT weather monitoring system using the Arduino UNO R4 WiFi that continuously collects environmental metrics and displays live telemetry on an interactive web dashboard.

### Specific Objectives
1. Interface digital and analog sensors (DHT11, BMP180, MQ135, LM393 Rain Sensor) with the Arduino UNO R4 WiFi ensuring safe electrical compatibility.
2. Develop a modular, non-blocking Arduino sketch that handles sensor polling via `millis()` timers without freezing program execution.
3. Establish 2.4 GHz Wi-Fi connectivity by joining an existing router (station mode), with automatic reconnection after link loss and a fallback access point when no router can be joined at boot.
4. Utilize the UNO R4 WiFi onboard 12×8 LED matrix to render animated status frames for Wi-Fi synchronization, operational readiness, and error detection.
5. Implement a local HTTP web server providing:
   - Root endpoint (`/`) streaming a modern, responsive HTML5/CSS3/JavaScript dashboard.
   - Telemetry endpoint (`/data`) serving structured JSON sensor readings.
6. Build a dynamic browser client that visualizes temperature and humidity trends over time using a lightweight canvas chart (no external libraries), without manual page reloads.

---

## 6. Significance of the Project
- **Educational Value:** Serves as a hands-on, multi-disciplinary reference for students in computer science, electrical engineering, and information technology, integrating analog/digital sensor interfacing, I2C bus communications, embedded web servers, and modern web design.
- **Micro-Climate Monitoring:** Enables localized climate tracking for greenhouses, home automation, warehouses, and laboratory cleanrooms.
- **Data Sovereignty & Privacy:** The web server runs directly on the Renesas RA4M1 / ESP32-S3 hardware. Telemetry is only served to devices on the same local network (or on the board's own fallback access point) and is never sent to an external cloud service. The dashboard loads no external scripts or fonts, so it also works without internet access.
- **Cost Efficiency:** Utilizes widely accessible, low-cost sensor modules and an all-in-one microcontroller board.

---

## 7. Scope and Limitations

### Scope
- Measurement of ambient temperature (0°C to 50°C) and relative humidity (20% to 90% RH) via DHT11.
- Measurement of barometric atmospheric pressure (300 to 1100 hPa) via BMP180 over I2C.
- Relative (qualitative) indication of airborne contaminants via the MQ135, reported as a raw 10-bit ADC value (0–1023), not ppm or an air-quality index, with a 2-minute heater warm-up period after power-on.
- Binary detection of precipitation (rain droplets) via LM393 comparator rain plate.
- Local network hosting accessible from any web browser on the same Wi-Fi network (station mode), or on the board's own access point when no router is reachable at boot.
- Visual status notification via the built-in 12×8 LED matrix.

### Limitations
- **Sensor Accuracies:** The DHT11 is an entry-level sensor with ±2°C temperature accuracy and ±5% RH humidity accuracy.
- **MQ135 Calibration:** Without controlled chamber pre-heating, temperature compensation, and zero-gas baseline calibration ($R_0$), the MQ135 provides qualitative/relative air quality indicators rather than certified ppm (parts-per-million) or official AQI.
- **DHT11 Plausibility Check:** Readings are rejected as faults only when physically implausible (outside -10–60 °C or 1–100 %RH). Humid conditions above 90 %RH, common in the Philippines, are reported as values; the DHT11 is less accurate above its rated 20–90 %RH.
- **Unverifiable Connections:** An unplugged rain module reads the same as a dry plate (the input uses a pull-up), and a floating MQ135 input can produce stable-looking values. Both sensors are therefore marked "Unverified" on the dashboard; the MQ135 burst-noise check only catches unstable inputs.
- **No Real-Time Clock:** The board has no clock, so the dashboard shows how many seconds ago each reading was taken, not the time of day.
- **Local Network Scope:** The embedded web server is accessible only within the local Wi-Fi subnet. Remote access over the global internet requires router port forwarding, DDNS, or a secure VPN tunnel.
- **Fallback Access Point:** In fallback mode, clients connected to the board have no internet access, and the board does not retry the router until it is rebooted.
- **Single Client:** The web server handles one HTTP request at a time; several browsers polling simultaneously are served in turn.
- **Power Consumption:** The MQ135 internal heating coil draws 150–180 mA continuously, requiring a stable 5V power source.

---

## 8. Hardware and Software Requirements

### Hardware Requirements
| Item | Specification / Model | Quantity | Purpose |
| :--- | :--- | :---: | :--- |
| Microcontroller | Arduino UNO R4 WiFi (RA4M1 48MHz, ESP32-S3) | 1 | Central processing, Wi-Fi server, LED matrix display |
| Temp & Humidity | DHT11 Sensor Module (with built-in pullup) | 1 | Ambient temperature and humidity sensing |
| Barometer | BMP180 / GY-68 Breakout Board | 1 | Atmospheric pressure and altitude estimation |
| Gas Sensor | MQ135 Air Quality Sensor Module | 1 | Relative air-quality trend (raw ADC, uncalibrated) |
| Rain Sensor | LM393 Dual Comparator + Sensing Plate | 1 | Rain droplet detection |
| Prototyping Board | Standard 830-point Solderless Breadboard | 1 | Circuit assembly and power distribution |
| Interconnects | Male-to-Male and Male-to-Female Jumper Wires | 20+ | Electrical routing between pins and modules |
| Power Source | USB-C Cable (5V 1A min) or 9V/12V DC Adapter | 1 | System power supply |
| Network | 2.4 GHz 802.11 b/g/n Wi-Fi Router or Hotspot | 1 | Local wireless network connectivity |

### Software Requirements
| Tool / Library | Version / Source | Purpose |
| :--- | :--- | :--- |
| Arduino IDE | Version 2.2.0 or higher | Firmware compilation and serial debugging |
| Arduino Renesas UNO R4 Boards Package | Latest stable | Board core definitions and compiler toolchain |
| `WiFiS3` Library | Built-in (R4 WiFi core) | ESP32-S3 Wi-Fi management and HTTP server |
| `Arduino_LED_Matrix` Library | Built-in (R4 WiFi core) | Driver for onboard 12×8 matrix LED animation |
| `DHT sensor library` | Adafruit (v1.4.6+) | DHT11 reading and checksum verification |
| `Adafruit Unified Sensor` | Adafruit (v1.1.14+) | Unified sensor abstraction layer |
| `Adafruit BMP085 Library` | Adafruit (v1.2.4+) | BMP180 I2C registers and pressure calculation |
| Web Browser | Chrome, Firefox, Safari, Edge | Client-side dashboard rendering |
| Charts | Built-in (HTML5 Canvas, in `app.js`) | Client-side real-time line charts; no CDN or internet needed |
| Node.js | v18 or higher (development only) | Runs `tools/build_dashboard.mjs` to embed the dashboard into `dashboard.h` |

---

## 9. System Architecture and Block Diagram

### System Architecture Flow
```
+------------------------------------------------------------------+
|                       PHYSICAL ENVIRONMENT                       |
|   [Temperature & Humidity]    [Atmospheric Pressure]             |
|   [Air Contaminants / Gases]   [Rain Droplets]                   |
+-------------------+--------------------+-------------------------+
                    |                    |
                    v                    v
+------------------------------------------------------------------+
|                           SENSOR LAYER                           |
|   DHT11 (Digital)             BMP180 (I2C: SDA/SCL)              |
|   MQ135 (Analog A0)           LM393 Rain Sensor (Analog A1)      |
+-------------------+--------------------+-------------------------+
                    |                    |
                    v                    v
+------------------------------------------------------------------+
|                    MICROCONTROLLER & FIRMWARE                    |
|                      Arduino UNO R4 WiFi                         |
|  - Non-blocking millis() scheduler (2.5s sampling rate)          |
|  - JSON serialization engine                                     |
|  - Renesas RA4M1 Core <--> ESP32-S3 Wi-Fi bridge                 |
|  - 12x8 LED Matrix status indicators                             |
|  - Local HTTP Server (Port 80)                                   |
+-------------------+--------------------+-------------------------+
                    |                    |
        HTTP GET /  |                    | HTTP GET /data (JSON)
                    v                    v
+------------------------------------------------------------------+
|                     PRESENTATION / WEB LAYER                     |
|  Client Browser (Phone / Tablet / PC on router or board AP)      |
|  - HTML5 & CSS3 Glassmorphism Dashboard                          |
|  - JavaScript Asynchronous Polling (Fetch API)                   |
|  - Real-time Canvas Charts (Temperature & Humidity, offline)     |
+------------------------------------------------------------------+
```

---

## 10. Circuit Connection Table

| Sensor Module | Module Pin | Arduino UNO R4 Pin | Purpose / Function | Electrical Notes |
| :--- | :--- | :--- | :--- | :--- |
| **DHT11** | VCC / + | 5V (Breadboard Rail) | Power input | 3.3V to 5.5V compatible. |
| **DHT11** | DATA / Out | Digital Pin **D2** | Bi-directional single-wire data | Requires 10k pullup (onboard module has it). |
| **DHT11** | GND / - | GND (Breadboard Rail) | Electrical ground | Common ground reference. |
| **Rain Module** | VCC | 5V (Breadboard Rail) | Power input | Powers LM393 comparator chip. |
| **Rain Module** | GND | GND (Breadboard Rail) | Electrical ground | Common ground reference. |
| **Rain Module** | AO (Analog Out) | Analog Pin **A1** | Analog wetness reading, thresholded with hysteresis | Near 5 V when dry, falls when wet. |
| **MQ135** | VCC | 5V (Breadboard Rail) | Sensor & Heater power | **Requires 5.0V** (~160mA heater current). |
| **MQ135** | GND | GND (Breadboard Rail) | Electrical ground | Common ground reference. |
| **MQ135** | AO (Analog Out) | Analog Pin **A0** | Analog air pollution reading | Outputs 0V to 5V (14-bit ADC, reported on a 0-1023 scale). |
| **BMP180** | VIN / VCC | **3.3V** (Dedicated Pin)| Sensor power input | **Natively 3.3V device.** |
| **BMP180** | GND | GND (Breadboard Rail) | Electrical ground | Common ground reference. |
| **BMP180** | SCL | Arduino **SCL** (or A5)| I2C Clock Line | Hardware I2C pullup to 3.3V on breakout. |
| **BMP180** | SDA | Arduino **SDA** (or A4)| I2C Data Line | Hardware I2C pullup to 3.3V on breakout. |

---

## 11. System Methodology and Flowchart

```
                 +-----------------------+
                 |      System Boot      |
                 +-----------+-----------+
                             |
                             v
                 +-----------------------+
                 |  Init Serial & Matrix |
                 +-----------+-----------+
                             |
                             v
                 +-----------------------+
                 |   Init Sensors & I2C  |
                 |  (DHT11, BMP180, etc) |
                 +-----------+-----------+
                             |
                             v
                 +-----------------------+
                 | Join Router (Station) |
                 |   timeout ~20 s       |
                 +-----------+-----------+
                             |
              +--------------+--------------+
              |                             |
      (Connected)                   (Timeout / Fail)
              |                             v
              |                    +-----------------+
              |                    | Start Fallback  |
              |                    | Access Point    |
              |                    +--------+--------+
              v                             v
     +-----------------+          +--------------------+
     | Show Cloud Icon |          | Cloud Icon if AP up|
     |                 |          | else Error Icon    |
     +--------+--------+          +---------+----------+
              |                             |
              +--------------+--------------+
                             |
                             v
                 +-----------------------+
                 | Start HTTP Server :80 |
                 +-----------+-----------+
                             |
                             v
                 +-----------------------+ <----------------+
                 |    MAIN LOOP CYCLING   |                  |
                 +-----------+-----------+                  |
                             |                              |
         +-------------------+-------------------+          |
         |                   |                   |          |
         v                   v                   v          |
  [Every 2.5s]         [Every 10s]        [Client Incoming] |
         |                   |                   |          |
         v                   v                   v          |
  readSensorData()     WiFi Check        handleWebRequests()|
  - DHT11 T & H        - Link healthy?    - GET / -> HTML   |
  - BMP180 Press       - If no: rejoin /  - GET /data -> JSON|
  - MQ135 Analog         restart AP       - else 404 / 405  |
  - Rain Digital       - Update Matrix    - Stop Client     |
  - Update states            |                   |          |
         |                   +---------+---------+          |
         +-----------------------------+--------------------+
```

---

## 12. Hardware Implementation
1. **Power Isolation:** The Arduino UNO R4 WiFi is powered via a regulated USB-C port providing at least 1A current capacity to comfortably satisfy the continuous 160mA heating requirement of the MQ135 sensor.
2. **I2C Signal Integrity:** The BMP180 barometer is wired to the dedicated SCL and SDA headers located near the AREF pin. Because the BMP180 sensor core operates at 3.3V, its VCC pin is supplied strictly from the Arduino’s onboard 3.3V voltage regulator rail to prevent overvoltage damage.
3. **Comparator Threshold Tuning:** The LM393 rain sensor module features a 10k potentiometer. Before final deployment, the plate was exposed to a single droplet of distilled water, and the potentiometer was adjusted until the onboard digital status LED toggled, confirming high sensitivity to moisture short-circuits.
4. **Solderless Assembly:** All sensor modules are consolidated onto a central breadboard with dedicated common positive (5V) and negative (GND) distribution rails.

---

## 13. Software Implementation
The software architecture follows an asynchronous, event-driven paradigm:
- **`secrets.h` Configuration:** Router credentials (`SECRET_SSID`, `SECRET_PASS`) and fallback access-point credentials (`SECRET_AP_SSID`, `SECRET_AP_PASS`) are isolated from the main logic. The file is excluded from version control via `.gitignore`; `secrets.h.example` is the template.
- **Wi-Fi Management:** At boot the board joins the router (station mode) with a 20 s timeout and falls back to its own access point if that fails. Every 10 s the link is checked: in station mode a lost link triggers a rejoin attempt (blocking for at most 4 s); in access-point mode the network is only restarted if it stops listening (a client joining is treated as healthy).
- **`dashboard.h` Storage:** The web client (HTML5 markup, CSS3 styling and JavaScript, including the canvas chart code) is stored in flash. It is generated from the `web_preview/` source files by `tools/build_dashboard.mjs`, so the browser preview and the embedded dashboard are always identical.
- **Non-blocking Scheduler:** Sensor sampling runs on an independent `millis()` interval (`2500 ms`). Each sampling pass blocks for roughly 80 ms (MQ135 burst sampling and rain debouncing) plus the DHT11 read time.
- **Per-Sensor State Machine:** Each sensor is in one of five states: `init`, `ok`, `warmup` (MQ135 only, first 2 minutes), `stale` (latest read failed but the last valid value is under 8 s old), or `fault` (no valid reading for over 8 s). The state depends only on whether the latest read succeeded and on the age of the last valid read, so status labels move one way (Online → Data Stale → Sensor Fault) and return to Online on the next valid read.
- **Sensor Validation:** DHT11 readings must fall within -10–60 °C and 1–100 %RH (plausibility). The BMP180 must answer its chip-ID register (0x55) and report 300–1100 hPa; otherwise it is re-initialized every 5 s, and the first reading after re-initialization passes the same checks. MQ135 readings at the ADC rails, or with more than 25 counts of spread within an 8-sample burst, are treated as faults.
- **Web Server:** Only the HTTP request line is read (at most 300 ms, 128 characters). It is parsed into method and path: `GET /` and `GET /index.html` serve the dashboard, `GET /data` serves JSON, other paths return 404 and other methods return 405. The dashboard is streamed in 512-byte chunks; each `client.write` result is checked, a failed chunk is retried up to 5 times, and sending stops after 5 s.
- **Data Serialization:** `/data` returns JSON with each value (`null` unless the sensor is `ok`, `warmup` or `stale`), each sensor's `state`, `status` label, failure `detail`, and `age` (seconds since the last valid reading), plus `uptime` and the Wi-Fi `mode` and `rssi` (`null` in access-point mode).

---

## 14. Testing and Evaluation

The test plan below states what the current firmware is designed to do. **None of these tests has yet been run on hardware with the current firmware**, so every result is recorded as *Not yet measured*. Replace each entry with the observed outcome (and measured figures, such as times or readings) after testing.

| Test ID | Test Scenario | Operational Procedure | Expected Outcome (per current firmware) | Result |
| :---: | :--- | :--- | :--- | :---: |
| **T-01** | Cold Boot & Wi-Fi Join | Apply USB power with the configured router available | Board joins the router (the attempt times out after 20 s); Serial prints the dashboard IP and RSSI; matrix shows the cloud icon. Record the measured join time. | Not yet measured |
| **T-02** | Router Outage Recovery | With the board connected, switch off the router / hotspot for 30 s, then restore it | Within about 10 s the firmware detects the lost link and attempts a rejoin every 10 s (each attempt blocks for at most 4 s); after the router returns, the board rejoins and the dashboard resumes. Record the recovery time. | Not yet measured |
| **T-02b** | Fallback Access Point | Boot with the router switched off or wrong credentials | After about 20 s the board starts its own network `SECRET_AP_SSID`; a phone joined to it can open the dashboard; the Wi-Fi field shows "Board access point (signal n/a)"; the network stays up while the phone is connected. | Not yet measured |
| **T-03** | DHT11 Response | Breathe gently on the DHT11 | Temperature and humidity rise on the live dashboard and chart. Record the magnitudes. Readings above 90 %RH are shown as values (less accurate above the DHT11 rated range). | Not yet measured |
| **T-04** | DHT11 Disconnection | Unplug the D2 data wire while running, then reconnect it | Value is shown dimmed as "Data Stale" for up to 8 s, then "Sensor Fault – No response / checksum error" with the value hidden and a gap in the chart; it returns to "Online" after reconnecting. No crash. | Not yet measured |
| **T-04b** | BMP180 Hot-Unplug | Unplug the BMP180 SDA wire while running, then reconnect it | Status goes Data Stale → Sensor Fault ("Not detected on I2C bus"); after reconnecting, the sensor re-initializes within about 5 s and returns to Online with a plausible (300–1100 hPa) value. | Not yet measured |
| **T-05** | BMP180 Accuracy | Compare the reading with a nearby reference (weather service station pressure, corrected for altitude) | Record the board's reading, the reference value and the difference. | Not yet measured |
| **T-06** | MQ135 Response | After warm-up, hold an isopropyl-alcohol swab about 5 cm from the MQ135 | Raw ADC value rises noticeably above baseline. Record the baseline and peak. The badge shows "Warming Up" for the first 2 minutes after power-on, then "Online · Unverified". (No ppm or air-quality category is computed.) | Not yet measured |
| **T-06b** | MQ135 Floating Input | Unplug the A0 wire while running | Expected: "Sensor Fault – Unstable signal" if the floating input is noisy. A floating input can also read stable, so record whether the fault is actually detected. | Not yet measured |
| **T-07** | Rain Plate Detection | Place a drop of water on the rain plate, then dry it | Dashboard switches to "RAIN DETECTED" within one 2.5 s sampling cycle plus one 3 s refresh, and back to "NO RAIN" when dry. | Not yet measured |
| **T-08** | Continuous Updates | Leave the dashboard open for 5 minutes | Cards refresh every 3 s; charts keep a rolling 20-point history without page reload; "updated N s ago" stays at 0–3 s for healthy sensors. | Not yet measured |
| **T-09** | Dashboard Load Time | Open `http://<board-ip>/` and use the browser's developer tools (Network tab) | Record the time to load the page (about 39 KB) and a typical `/data` response time. | Not yet measured |

---

## 15. Expected Results
- **Dashboard Response Time:** Not yet measured (see T-09). The page is about 39 KB and is streamed over the ESP32-S3 bridge in 512-byte chunks.
- **Visual Clarity:** Dark-mode glassmorphism styling provides high contrast and clear readability under varying ambient lighting conditions.
- **Data Continuity:** The canvas charts keep a rolling 20-point history of temperature and humidity; failed readings appear as gaps rather than as zeros.
- **Fail-Safe Operation:** If the DHT11 or BMP180 is unplugged, that sensor is shown as Data Stale and then Sensor Fault, with the reason, while the other sensors continue to update. The rain sensor and MQ135 connections cannot be fully verified and are labelled "Unverified".

---

## 16. Conclusion
The IoT-Based Weather Monitoring System was designed and implemented using the **Arduino UNO R4 WiFi**. The firmware compiles for the board, and the dashboard was checked in a browser against simulated data; the hardware tests in Section 14 are still to be carried out. By combining four complementary environmental sensors with the microcontroller's dual-core architecture and built-in LED matrix, the project provides a self-hosted meteorological telemetry hub. The system needs no external cloud service or internet connection, delivers an intuitive and aesthetic web interface, and is intended as an accessible educational project for students and researchers in embedded IoT engineering.

---

## 17. Recommendations for Future Improvements
1. **Micro-SD Card Data Logging:** Add an SPI Micro-SD card breakout module to log continuous timestamped environmental readings to CSV files for long-term historical analysis.
2. **Capacitive Soil Moisture Sensor:** Integrate a capacitive soil moisture probe to expand the station for smart automated agriculture and irrigation.
3. **Deep Sleep & Solar Power:** Implement low-power sleep modes between sensor polling intervals and power the station using a 3.7V 18650 lithium battery charged via a 5V solar panel.
4. **Enhanced MQ135 Calibration Algorithm:** Implement ambient temperature and humidity compensation formulas along with zero-air baseline calculation ($R_0$) to produce calibrated PPM estimates for carbon dioxide and ammonia.
5. **MQTT / Home Assistant Integration:** Expand the network stack to support MQTT publishing, enabling plug-and-play integration with home automation platforms such as Home Assistant.

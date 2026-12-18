// ====================================================================
// app.js - Weather Monitoring Dashboard Controller
//
// SINGLE SOURCE: this file, index.html and style.css are inlined into
// arduino_weather_station/dashboard.h by `node tools/build_dashboard.mjs`.
// Edit here, then rebuild. Do not edit dashboard.h by hand.
//
// No external libraries or CDNs: charts are drawn on <canvas> below, so the
// page works on a network without internet (e.g. the board's fallback AP).
// ====================================================================

const POLL_MS = 2500;         // Dashboard refresh interval
const FETCH_TIMEOUT_MS = 2500; // Abort a request that takes longer than this
const MAX_DATA_POINTS = 20;    // Rolling chart history
const STALE_TIMEOUT_MS = 8000; // Must match STALE_TIMEOUT in the firmware
const SIM_WARMUP_S = 120;      // Must match MQ135_WARMUP_MS in the firmware
const SIM_MQ_BASELINE = 300;   // Simulator's clean-air raw value

// Same formula and thresholds as the firmware (USER SETTINGS section 5)
function mqRatio(raw, baseline) {
  if (!(raw > 0) || !(baseline > 0)) return NaN;
  return ((1023 - raw) / raw) / ((1023 - baseline) / baseline);
}
function airLevel(ratio) {
  if (isNaN(ratio)) return null;
  if (ratio >= 0.80) return 'Good';
  if (ratio >= 0.60) return 'Moderate';
  if (ratio >= 0.40) return 'Poor';
  return 'Very Poor';
}

// Temperature level (Good / Medium / High): same thresholds and logic as the
// firmware (USER SETTINGS section 7). Used by the simulator only; the board
// sends its own "tempLevel" in /data.
const TEMP_MEDIUM_C = 30.0;
const TEMP_HIGH_C = 35.0;
const TEMP_HYST_C = 0.5;
const TEMP_LEVELS = ['Good', 'Medium', 'High'];

// A level drops only when the temperature is TEMP_HYST_C below its start
function nextTempLevel(prev, t) {
  if (typeof t !== 'number') return null;
  const start = [-Infinity, TEMP_MEDIUM_C, TEMP_HIGH_C];
  let i = prev ? TEMP_LEVELS.indexOf(prev) : 0;
  while (i < 2 && t >= start[i + 1]) i++;
  while (i > 0 && t < start[i] - TEMP_HYST_C) i--;
  return TEMP_LEVELS[i];
}

// When the page is served by the board itself, show its live data.
// Opened as a local file (web_preview), run the demo simulator instead.
const servedByBoard = location.protocol === 'http:' || location.protocol === 'https:';
const MODE = servedByBoard ? 'arduino' : 'simulated';

const timeLabels = [];
const tempData = [];
const humData = [];

let tempChart = null;
let humChart = null;
let isFetching = false;
let pollInterval = null;

// UI Elements
const simPanel = document.getElementById('sim-fault-panel');
const livePill = document.getElementById('live-indicator');
const liveDot = document.getElementById('live-dot');
const connText = document.getElementById('conn-text');
const errBanner = document.getElementById('error-banner');

// ====================================================================
// Minimal offline line chart (canvas): rolling history, auto-scaled
// y-axis with "nice" ticks, and gaps where a reading is null.
// ====================================================================
const CHART_FONT = "11px 'Outfit', -apple-system, BlinkMacSystemFont, sans-serif";
const CHART_MUTED = '#94a3b8';
const CHART_GRID = 'rgba(255, 255, 255, 0.07)';

function niceTicks(min, max, count) {
  const span = max - min;
  const raw = span / count;
  const mag = Math.pow(10, Math.floor(Math.log10(raw)));
  const norm = raw / mag;
  const step = (norm < 1.5 ? 1 : norm < 3 ? 2 : norm < 7 ? 5 : 10) * mag;
  const lo = Math.floor(min / step) * step;
  const hi = Math.ceil(max / step) * step;
  const ticks = [];
  for (let v = lo; v <= hi + step / 2; v += step) ticks.push(Number(v.toFixed(10)));
  return { ticks, step };
}

class LineChart {
  constructor(canvas, color, fill, minSpan) {
    this.canvas = canvas;
    this.color = color;
    this.fill = fill;
    this.minSpan = minSpan; // Smallest y-range shown, so flat data isn't magnified
    this.labels = [];
    this.values = [];
    window.addEventListener('resize', () => this.draw());
  }

  setData(labels, values) {
    this.labels = labels;
    this.values = values;
    this.draw();
  }

  draw() {
    const c = this.canvas;
    const wrap = c.parentElement;
    const w = wrap.clientWidth;
    const h = wrap.clientHeight;
    if (!w || !h) return;
    const dpr = window.devicePixelRatio || 1;
    c.width = Math.round(w * dpr);
    c.height = Math.round(h * dpr);
    c.style.width = w + 'px';
    c.style.height = h + 'px';

    const g = c.getContext('2d');
    g.setTransform(dpr, 0, 0, dpr, 0, 0);
    g.clearRect(0, 0, w, h);
    g.font = CHART_FONT;

    const n = this.values.length;
    const present = this.values.filter((v) => v !== null);
    if (!present.length) {
      g.fillStyle = CHART_MUTED;
      g.textAlign = 'center';
      g.textBaseline = 'middle';
      g.fillText(n ? 'No valid readings in history' : 'Waiting for data...', w / 2, h / 2);
      return;
    }

    // Auto-scale
    let min = Math.min(...present);
    let max = Math.max(...present);
    if (max - min < this.minSpan) {
      const mid = (max + min) / 2;
      min = mid - this.minSpan / 2;
      max = mid + this.minSpan / 2;
    }
    const { ticks, step } = niceTicks(min, max, 4);
    min = ticks[0];
    max = ticks[ticks.length - 1];
    const decimals = step >= 1 ? 0 : Math.ceil(-Math.log10(step));

    const pad = { l: 44, r: 12, t: 10, b: 24 };
    const pw = w - pad.l - pad.r;
    const ph = h - pad.t - pad.b;
    const xAt = (i) => pad.l + (n <= 1 ? pw / 2 : (i * pw) / (n - 1));
    const yAt = (v) => pad.t + ph - ((v - min) / (max - min)) * ph;

    // Grid lines + y labels
    g.strokeStyle = CHART_GRID;
    g.lineWidth = 1;
    g.fillStyle = CHART_MUTED;
    g.textAlign = 'right';
    g.textBaseline = 'middle';
    for (const t of ticks) {
      const y = Math.round(yAt(t)) + 0.5;
      g.beginPath();
      g.moveTo(pad.l, y);
      g.lineTo(w - pad.r, y);
      g.stroke();
      g.fillText(t.toFixed(decimals), pad.l - 6, y);
    }

    // X labels: first, middle, last
    g.textBaseline = 'top';
    const xIdx = n >= 5 ? [0, Math.floor((n - 1) / 2), n - 1] : n > 1 ? [0, n - 1] : [0];
    xIdx.forEach((i, k) => {
      g.textAlign = xIdx.length === 1 ? 'center' : k === 0 ? 'left' : k === xIdx.length - 1 ? 'right' : 'center';
      g.fillText(this.labels[i] || '', xAt(i), h - pad.b + 6);
    });

    // Split into runs of consecutive non-null values (null = gap)
    const runs = [];
    let run = [];
    this.values.forEach((v, i) => {
      if (v === null) {
        if (run.length) runs.push(run);
        run = [];
      } else {
        run.push(i);
      }
    });
    if (run.length) runs.push(run);

    for (const r of runs) {
      if (r.length > 1) {
        // Area fill
        g.beginPath();
        g.moveTo(xAt(r[0]), pad.t + ph);
        r.forEach((i) => g.lineTo(xAt(i), yAt(this.values[i])));
        g.lineTo(xAt(r[r.length - 1]), pad.t + ph);
        g.closePath();
        g.fillStyle = this.fill;
        g.fill();
        // Line
        g.beginPath();
        r.forEach((i, k) => (k ? g.lineTo : g.moveTo).call(g, xAt(i), yAt(this.values[i])));
        g.strokeStyle = this.color;
        g.lineWidth = 2;
        g.lineJoin = 'round';
        g.stroke();
      }
      // Points (an isolated reading is still visible as a dot)
      g.fillStyle = this.color;
      for (const i of r) {
        g.beginPath();
        g.arc(xAt(i), yAt(this.values[i]), r.length > 1 ? 2.5 : 3.5, 0, Math.PI * 2);
        g.fill();
      }
    }
  }
}

function initCharts() {
  tempChart = new LineChart(document.getElementById('tempChart'), '#f97316', 'rgba(249, 115, 22, 0.12)', 2);
  humChart = new LineChart(document.getElementById('humChart'), '#06b6d4', 'rgba(6, 182, 212, 0.12)', 5);
  tempChart.draw();
  humChart.draw();
}

// ====================================================================
// Sensor state machine (mirrors the firmware)
//   init   -> no read yet
//   ok     -> latest read valid
//   warmup -> latest read valid, sensor warming up (MQ135)
//   stale  -> latest read failed, last valid value < 8 s old (still shown)
//   fault  -> no valid read for > 8 s (or never); value is null
// ====================================================================
const STATE_LABELS = {
  init: 'Initializing',
  ok: 'Online',
  warmup: 'Warming Up',
  stale: 'Data Stale',
  fault: 'Sensor Fault'
};

function newHealth() {
  return { state: 'init', everOk: false, lastSuccessMs: 0, detail: '' };
}

function updateHealth(h, readOk, failDetail, nowMs) {
  if (readOk) {
    h.everOk = true;
    h.lastSuccessMs = nowMs;
    h.state = 'ok';
    h.detail = '';
  } else {
    h.detail = failDetail;
    h.state = h.everOk && nowMs - h.lastSuccessMs <= STALE_TIMEOUT_MS ? 'stale' : 'fault';
  }
}

function hasValue(state) {
  return state === 'ok' || state === 'warmup' || state === 'stale';
}

// ====================================================================
// Demo simulator: produces exactly the firmware's /data JSON shape
// ====================================================================

// Random walk that mimics a real indoor link: small jitter of +/-2 dBm,
// a gentle pull back toward -58 dBm, an occasional larger dip (someone
// walking past, a door closing), clamped to a plausible -45..-80 dBm.
function nextSimRssi() {
  let r = sim.rssi + (Math.random() * 4 - 2) + (-58 - sim.rssi) * 0.15;
  if (Math.random() < 0.08) r -= 4 + Math.random() * 6;
  sim.rssi = Math.min(-45, Math.max(-80, r));
  return Math.round(sim.rssi);
}
// Simulator "Heat" button: added to the simulated temperature
const SIM_HEAT = [
  { name: 'Normal', offset: 0 },   // ~25-30 C -> Good
  { name: 'Warm', offset: 5 },     // ~30-35 C -> Medium
  { name: 'Hot', offset: 10 }      // ~35-40 C -> High
];
const sim = {
  uptime: 0,
  step: 0,
  faults: { dht: false, bmp: false, mq: false },
  rainWet: false,
  heat: 0,            // Index into SIM_HEAT (Normal / Warm / Hot)
  tempLevel: null,
  rssi: -58,         // Simulated Wi-Fi signal, drifts on every poll
  health: null,
  last: {}
};

function simReset() {
  sim.uptime = 0;
  sim.health = { dht11: newHealth(), bmp180: newHealth(), mq135: newHealth(), rain: newHealth() };
  sim.last = { temperature: null, humidity: null, pressure: null, air: null, rain: null };
}
simReset();

function simSensorJson(h, nowMs, extra) {
  return Object.assign({
    state: h.state,
    status: STATE_LABELS[h.state],
    detail: h.detail,
    age: h.everOk ? Math.floor((nowMs - h.lastSuccessMs) / 1000) : null
  }, extra || {});
}

function generateSimulatedData() {
  sim.uptime += POLL_MS / 1000;
  sim.step += 0.1;
  const nowMs = sim.uptime * 1000;
  const H = sim.health;
  const L = sim.last;

  // DHT11
  const dhtOk = !sim.faults.dht;
  if (dhtOk) {
    L.temperature = Number((27.5 + SIM_HEAT[sim.heat].offset + Math.sin(sim.step * 0.4) * 2.2 + (Math.random() * 0.3 - 0.15)).toFixed(1));
    L.humidity = Number((64 + Math.cos(sim.step * 0.3) * 6 + (Math.random() * 0.5 - 0.25)).toFixed(1));
  }
  updateHealth(H.dht11, dhtOk, 'No response / checksum error', nowMs);

  // BMP180
  const bmpOk = !sim.faults.bmp;
  if (bmpOk) L.pressure = Number((1012.3 + Math.sin(sim.step * 0.15) * 1.5 + (Math.random() * 0.2 - 0.1)).toFixed(1));
  updateHealth(H.bmp180, bmpOk, 'Not detected on I2C bus', nowMs);

  // MQ135
  const mqOk = !sim.faults.mq;
  if (mqOk) L.air = Math.floor(320 + Math.sin(sim.step * 0.5) * 45 + Math.random() * 15);
  updateHealth(H.mq135, mqOk, 'Unstable signal (input may be floating)', nowMs);
  if (mqOk && sim.uptime < SIM_WARMUP_S) H.mq135.state = 'warmup';

  // Rain
  L.rain = sim.rainWet;
  sim.tempLevel = nextTempLevel(sim.tempLevel, hasValue(H.dht11.state) ? L.temperature : null);
  updateHealth(H.rain, true, '', nowMs);

  return {
    uptime: sim.uptime,
    temperature: hasValue(H.dht11.state) ? L.temperature : null,
    humidity: hasValue(H.dht11.state) ? L.humidity : null,
    pressure: hasValue(H.bmp180.state) ? L.pressure : null,
    airQualityRaw: hasValue(H.mq135.state) ? L.air : null,
    airQualityLevel: (hasValue(H.mq135.state) && sim.uptime >= SIM_WARMUP_S) ? airLevel(mqRatio(L.air, SIM_MQ_BASELINE)) : null,
    rainfall: hasValue(H.rain.state) ? L.rain : null,
    tempLevel: sim.tempLevel,
    sensors: {
      dht11: simSensorJson(H.dht11, nowMs),
      bmp180: simSensorJson(H.bmp180, nowMs),
      mq135: simSensorJson(H.mq135, nowMs, {
        verifiable: false,
        unit: 'raw ADC (0-1023), not ppm or AQI',
        warmupRemaining: Math.max(0, SIM_WARMUP_S - sim.uptime)
      }),
      rain: simSensorJson(H.rain, nowMs, { verifiable: false })
    },
    wifi: { mode: 'simulated', rssi: nextSimRssi() }
  };
}

// Simulator buttons
function bindToggle(id, onClick) {
  const btn = document.getElementById(id);
  btn.addEventListener('click', () => {
    onClick(btn);
    fetchWeatherData();
  });
}

function setToggle(btn, faulty, okText, faultText) {
  btn.className = faulty ? 'btn-toggle fault' : 'btn-toggle active';
  btn.textContent = faulty ? faultText : okText;
}

bindToggle('toggle-dht-fault', (b) => {
  sim.faults.dht = !sim.faults.dht;
  setToggle(b, sim.faults.dht, 'DHT11: Normal', 'DHT11: Disconnected');
});
bindToggle('toggle-bmp-fault', (b) => {
  sim.faults.bmp = !sim.faults.bmp;
  setToggle(b, sim.faults.bmp, 'BMP180: Normal', 'BMP180: Disconnected');
});
bindToggle('toggle-mq-fault', (b) => {
  sim.faults.mq = !sim.faults.mq;
  setToggle(b, sim.faults.mq, 'MQ135: Normal', 'MQ135: Floating Input');
});
bindToggle('toggle-rain-fault', (b) => {
  sim.rainWet = !sim.rainWet;
  setToggle(b, sim.rainWet, 'Rain: No Rain', 'Rain: Detected');
});

bindToggle('toggle-heat', (b) => {
  sim.heat = (sim.heat + 1) % SIM_HEAT.length;
  b.className = sim.heat === 0 ? 'btn-toggle active' : 'btn-toggle fault';
  b.textContent = 'Heat: ' + SIM_HEAT[sim.heat].name;
});

// Simulator only: clicking the NO RAIN / RAIN DETECTED badge toggles rain,
// exactly like the "Rain" toolbar button (which stays in sync).
document.getElementById('val-rain-container').addEventListener('click', (e) => {
  if (MODE !== 'simulated' || !e.target.classList.contains('badge-rain-val')) return;
  document.getElementById('toggle-rain-fault').click();
});

// ====================================================================
// Rendering helpers
// ====================================================================
function formatUptime(seconds) {
  const h = Math.floor(seconds / 3600);
  const m = Math.floor((seconds % 3600) / 60);
  const s = Math.floor(seconds % 60);
  return `${h}h ${m}m ${s}s`;
}

function formatAge(age) {
  if (age === null || age === undefined) return 'No valid reading yet';
  if (age < 60) return `updated ${age} s ago`;
  return `updated ${Math.floor(age / 60)} m ${age % 60} s ago`;
}

// --------------------------------------------------------------------
// Live 1-second ticker for "updated N s ago" and system uptime.
// The board reports age/uptime only when polled (every POLL_MS), so the
// page counts up locally between polls from the last values received.
// --------------------------------------------------------------------
const ageStamps = {};                 // element id -> { age, at }
let uptimeStamp = null;               // { uptime, at }
let linkOnline = false;               // Uptime only advances while the board answers

function elapsedS(at) {
  return Math.floor((Date.now() - at) / 1000);
}

function currentUptime() {
  if (!uptimeStamp) return null;
  return uptimeStamp.uptime + (linkOnline ? elapsedS(uptimeStamp.at) : 0);
}

function renderAge(id) {
  const s = ageStamps[id];
  const age = (s && s.age !== null && s.age !== undefined) ? s.age + elapsedS(s.at) : null;
  let text = formatAge(age);
  const up = currentUptime();
  if (up !== null) text += ` · uptime ${formatUptime(up)}`;
  document.getElementById(id).textContent = text;
}

function setAge(id, age) {
  ageStamps[id] = { age, at: Date.now() };
  renderAge(id);
}

function tickClocks() {
  for (const id in ageStamps) renderAge(id);
  const up = currentUptime();
  if (up !== null) document.getElementById('stat-uptime').textContent = formatUptime(up);
}
setInterval(tickClocks, 1000);

// A sensor with a valid reading (ok, or MQ135 warming up) shows a plain
// green "Online" badge. Problems (stale / fault) keep their own badges.
function isOnlineState(state) {
  return state === 'ok' || state === 'warmup';
}

function badgeClass(state) {
  if (isOnlineState(state)) return 'online';
  if (state === 'fault') return 'disconnected';
  return 'stale'; // init, stale
}

function badgeText(info) {
  if (isOnlineState(info.state)) return 'Online';
  return info.status || STATE_LABELS[info.state] || 'Unknown';
}

function setBadge(elemId, info) {
  const badge = document.getElementById(elemId);
  badge.textContent = badgeText(info);
  badge.className = 'status-badge ' + badgeClass(info.state);
  badge.title = info.detail || '';
}

function el(tag, className, text) {
  const e = document.createElement(tag);
  if (className) e.className = className;
  if (text !== undefined) e.textContent = text;
  return e;
}

// Value area of a card: number + unit, or the state label + reason
function renderValue(containerId, value, info, unit, decimals) {
  const box = document.getElementById(containerId);
  box.replaceChildren();
  box.classList.toggle('is-stale', info.state === 'stale');
  if (value !== null && value !== undefined && !isNaN(value)) {
    box.append(el('span', '', Number(value).toFixed(decimals)), el('span', 'unit', unit));
    return;
  }
  const cls = info.state === 'fault' ? 'disconnected' : 'stale';
  box.append(el('span', 'card-unavailable-text ' + cls, info.state === 'init' ? 'Waiting...' : badgeText(info)));
  if (info.detail) box.append(el('span', 'card-detail', info.detail));
}

const UNKNOWN_SENSOR = { state: 'fault', status: 'No Data', detail: 'Missing from response', age: null };

const CARDS = [
  { sensor: 'dht11', field: 'temperature', box: 'val-temp-container', badge: 'badge-dht-status', time: 'time-dht', unit: '°C', decimals: 1 },
  { sensor: 'dht11', field: 'humidity', box: 'val-hum-container', badge: 'badge-hum-status', time: 'time-hum', unit: '%', decimals: 0 },
  { sensor: 'bmp180', field: 'pressure', box: 'val-press-container', badge: 'badge-bmp-status', time: 'time-bmp', unit: 'hPa', decimals: 1 },
  { sensor: 'mq135', field: 'airQualityRaw', box: 'val-air-container', badge: 'badge-mq-status', time: 'time-mq', unit: 'raw ADC', decimals: 0 }
];

function renderRain(data, info) {
  setBadge('badge-rain-status', info);
  setAge('time-rain', info.age);
  const box = document.getElementById('val-rain-container');
  box.replaceChildren();
  box.classList.toggle('is-stale', info.state === 'stale');
  if (data.rainfall === true) box.append(el('span', 'badge-rain-val wet', 'RAIN DETECTED'));
  else if (data.rainfall === false) box.append(el('span', 'badge-rain-val dry', 'NO RAIN'));
  else {
    box.append(el('span', 'card-unavailable-text disconnected', badgeText(info)));
    if (info.detail) box.append(el('span', 'card-detail', info.detail));
  }
}

// Temperature level badge, beside the DHT11 "Online" badge
const LEVEL_BADGE = { Good: 'online', Medium: 'stale', High: 'disconnected' };

function renderTempLevel(level) {
  const b = document.getElementById('badge-temp-level');
  b.hidden = !level;
  if (!level) return;
  b.textContent = level;
  b.className = 'status-badge ' + (LEVEL_BADGE[level] || 'stale');
  b.title = `Good < ${TEMP_MEDIUM_C} °C · Medium ${TEMP_MEDIUM_C}–${TEMP_HIGH_C} °C · High ≥ ${TEMP_HIGH_C} °C`;
}

function renderWifi(wifi) {
  const out = document.getElementById('stat-wifi');
  if (!wifi) out.textContent = '--';
  else if (wifi.mode === 'station') out.textContent = `${wifi.rssi} dBm (joined router)`;
  else if (wifi.mode === 'ap') out.textContent = 'Board access point (signal n/a)';
  else if (wifi.mode === 'simulated') out.textContent = `${wifi.rssi} dBm (simulated)`;
  else out.textContent = 'Not connected';
}

function setConnectionUi(online, mode) {
  // Freeze the uptime counter at its last known value while the board is unreachable
  if (!online && linkOnline && uptimeStamp) uptimeStamp = { uptime: currentUptime(), at: Date.now() };
  linkOnline = online;
  const color = online ? '16, 185, 129' : '239, 68, 68';
  const hex = online ? '#10b981' : '#ef4444';
  livePill.style.background = `rgba(${color}, 0.15)`;
  livePill.style.borderColor = `rgba(${color}, 0.3)`;
  livePill.style.color = hex;
  liveDot.style.background = hex;
  if (online) {
    connText.textContent = 'ONLINE';
    errBanner.style.display = 'none';
  } else {
    connText.textContent = 'OFFLINE / RETRYING';
    errBanner.style.display = 'flex';
    document.getElementById('error-message').textContent =
      `Cannot reach the Arduino at ${location.host}. Verify board power, Wi-Fi link, and IP.`;
  }
}

// ====================================================================
// Main Data Fetch Loop
// ====================================================================
async function fetchWeatherData() {
  if (isFetching) return;
  isFetching = true;
  const mode = MODE;

  try {
    let data;
    if (mode === 'simulated') {
      data = generateSimulatedData();
    } else {
      const ctrl = new AbortController();
      const timer = setTimeout(() => ctrl.abort(), FETCH_TIMEOUT_MS);
      try {
        const response = await fetch('/data', { cache: 'no-store', signal: ctrl.signal });
        if (!response.ok) throw new Error('HTTP Status: ' + response.status);
        data = await response.json();
      } finally {
        clearTimeout(timer);
      }
    }

    setConnectionUi(true, mode);
    if (data.uptime !== undefined) uptimeStamp = { uptime: data.uptime, at: Date.now() };
    const s = data.sensors || {};

    for (const card of CARDS) {
      const info = s[card.sensor] || UNKNOWN_SENSOR;
      setBadge(card.badge, info);
      setAge(card.time, info.age);
      renderValue(card.box, data[card.field], info, card.unit, card.decimals);
      // MQ135: relative air-quality level under the raw value (after warm-up + baseline)
      if (card.sensor === 'mq135' && data.airQualityLevel && data[card.field] !== null) {
        const lv = data.airQualityLevel;
        document.getElementById(card.box).append(
          el('span', 'air-level level-' + lv.toLowerCase().replace(' ', '-'), 'Air: ' + lv));
      }
    }
    renderRain(data, s.rain || UNKNOWN_SENSOR);
    renderTempLevel(data.temperature !== null ? data.tempLevel : null);

    // Footer
    tickClocks();
    renderWifi(data.wifi);
    document.getElementById('stat-lastupdate').textContent = new Date().toLocaleTimeString();

    // Charts (null keeps a gap instead of plotting 0)
    if (timeLabels.length >= MAX_DATA_POINTS) {
      timeLabels.shift();
      tempData.shift();
      humData.shift();
    }
    timeLabels.push(new Date().toLocaleTimeString([], { hour: '2-digit', minute: '2-digit', second: '2-digit' }));
    tempData.push(typeof data.temperature === 'number' ? data.temperature : null);
    humData.push(typeof data.humidity === 'number' ? data.humidity : null);
    tempChart.setData(timeLabels, tempData);
    humChart.setData(timeLabels, humData);
  } catch (err) {
    console.error('Fetch error:', err);
    setConnectionUi(false, mode);
  } finally {
    isFetching = false;
  }
}

// ====================================================================
// Startup, background pause
// ====================================================================

window.addEventListener('DOMContentLoaded', () => {
  // The fault-injection toolbar only applies to the simulator
  simPanel.style.display = MODE === 'arduino' ? 'none' : 'flex';
  document.body.classList.toggle('sim-mode', MODE === 'simulated');
  initCharts();
  fetchWeatherData();
  pollInterval = setInterval(fetchWeatherData, POLL_MS);
});

document.addEventListener('visibilitychange', () => {
  if (document.hidden) {
    if (pollInterval) {
      clearInterval(pollInterval);
      pollInterval = null;
    }
  } else {
    fetchWeatherData();
    if (!pollInterval) pollInterval = setInterval(fetchWeatherData, POLL_MS);
  }
});

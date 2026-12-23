/*
  Rui Santos & Sara Santos - Random Nerd Tutorials
  Complete project details at https://RandomNerdTutorials.com/esp32-web-server-air-quality-dashboard/
  Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files.
  The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.
*/
#include <WiFi.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <LittleFS.h>
#include <Wire.h>
#include <SensirionI2cScd4x.h>
#include <time.h>

// REPLACE WITH YOUR NETWORK CREDENTIALS
const char* ssid = "REPLACE_WITH_YOUR_SSID";
const char* password = "REPLACE_WITH_YOUR_PASSWORD";

// SCD41 GPIOs (ESP32-S3 default I2C pins)
#define SDA_PIN 8
#define SCL_PIN 9

// NTP server
const char* ntpServer = "pool.ntp.org";
const long gmtOffset_sec = 3600;      // Change to your timezone
const int daylightOffset_sec = 0;

// Timer to check if the SCD41 has new readings (the sensor takes a new measurement every 5 seconds)
unsigned long previousCheck = 0;
const long checkInterval = 1000;  // 1 second

// Timer to log the readings to the .csv file
unsigned long previousLog = 0;
const long logInterval = 300000;  // 5 minutes
bool firstLog = true;             // The first reading is logged as soon as the board starts

// CSV file stored in LittleFS
const char* dataFile = "/scd41_log.csv";
const char* tempFile = "/scd41_temp.csv";
const char* csvHeader = "co2,temp_c,temp_f,humidity,time,day";
#define MAX_LOG_SIZE  640000     // When the file reaches this size (in bytes), the oldest readings are deleted
#define KEEP_LOG_SIZE 480000     // Size (in bytes) of the most recent readings to keep

// Create AsyncWebServer object on port 80 and an Event Source on /events
AsyncWebServer server(80);
AsyncEventSource events("/events");
// SCD41
SensirionI2cScd4x scd41;

// Latest sensor readings
uint16_t co2 = 0;
float temperature = 0;
float humidity = 0;
bool newReading = false;                // true when there's a reading that wasn't logged yet

volatile bool deleteRequested = false;  // true when you click on the Delete all data button

// Web page served for the air quality dashboard
const char INDEX_HTML[] PROGMEM = R"HTMLPAGE(
<!DOCTYPE html>
<html lang="en">
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <meta name="color-scheme" content="light only">
  <title>Air Quality Monitor</title>
  <link rel="icon" href="data:,">
  <script src="https://cdn.jsdelivr.net/npm/chart.js@4.4.1/dist/chart.umd.min.js"></script>
  <script src="https://cdn.jsdelivr.net/npm/chartjs-plugin-zoom@2.0.1/dist/chartjs-plugin-zoom.min.js"></script>
  <style>
    :root {
      --page:#f0f4f2; --card:#ffffff; --text:#17211d; --text-dim:#5a6862; --line:#e0e7e3; --empty:#eef2f0;
      --good:#00997a; --moderate:#db8400; --poor:#c62f3a; --temp:#a8479b; --hum:#257de0;
    }
    * { box-sizing:border-box; }
    body { margin:0; padding:24px; background:var(--page); color:var(--text); font-family:system-ui, -apple-system, "Segoe UI", Roboto, sans-serif; font-size:15px; line-height:1.45; }
    .page { max-width:1180px; margin:auto; display:grid; grid-template-columns:minmax(0, 1fr); gap:16px; }
    h1, h2, p { margin:0; }
    h1 { font-size:24px; letter-spacing:-0.01em; }
    h2 { font-size:16px; }
    .dim { color:var(--text-dim); font-size:13.5px; }
    .card { background:var(--card); border:1px solid var(--line); border-radius:16px; padding:20px; }
    .bar { display:flex; flex-wrap:wrap; align-items:center; justify-content:space-between; gap:12px; }
    .group { display:flex; flex-wrap:wrap; align-items:center; gap:10px; }

    /* Buttons */
    button { font:inherit; font-weight:600; color:var(--text); background:var(--card); border:1px solid var(--line); border-radius:10px; padding:9px 16px; cursor:pointer; transition:background 0.15s; }
    button:hover { background:var(--empty); }
    button:focus-visible { outline:2px solid var(--text); outline-offset:2px; }
    button.danger { color:var(--poor); }
    button.solid { background:var(--poor); border-color:var(--poor); color:white; }
    .switch { display:inline-flex; background:#dfe7e3; border-radius:12px; padding:3px; }
    .switch button { background:none; border:none; border-radius:9px; padding:7px 16px; color:var(--text-dim); }
    .switch button[aria-pressed=true] { background:var(--card); color:var(--text); box-shadow:0 1px 2px rgba(23,33,29,0.16); }

    /* Connection status */
    .status { display:inline-flex; align-items:center; gap:8px; font-weight:600; }
    .status::before { content:""; width:9px; height:9px; border-radius:50%; background:#9aa8a1; }
    .status.online::before { background:var(--good); }

    /* Current air quality */
    .now { --level:#9aa8a1; display:grid; grid-template-columns:300px minmax(0, 1fr) auto; align-items:center; gap:36px; padding:24px 32px; transition:background 0.6s; background:color-mix(in srgb, var(--level) 9%, var(--card)); border-color:color-mix(in srgb, var(--level) 28%, var(--card)); }
    .gauge { width:100%; display:block; }
    .gauge path { fill:none; stroke-width:13; stroke-linecap:round; opacity:0.28; transition:opacity 0.6s; }
    .gauge path.active { opacity:1; }
    .gauge text { text-anchor:middle; fill:var(--text); }
    .gauge .needle { transform-origin:130px 130px; transition:transform 0.8s cubic-bezier(0.2, 0.8, 0.2, 1); }
    .verdict { display:flex; align-items:center; gap:12px; font-size:34px; font-weight:700; letter-spacing:-0.02em; line-height:1.1; }
    .verdict svg { width:34px; height:34px; flex:none; }
    .tip { margin:10px 0 6px; font-size:17px; max-width:34ch; }
    .live { display:grid; gap:18px; margin:0; min-width:150px; }
    .live dt { color:var(--text-dim); font-size:13.5px; }
    .live dd { margin:0; font-size:28px; font-weight:650; letter-spacing:-0.01em; line-height:1.2; }

    /* Summary */
    .summary { display:grid; grid-template-columns:repeat(3, minmax(0, 1fr)) minmax(0, 1.7fr); gap:16px; }
    .summary .card { padding:16px 20px; }
    .value { font-size:26px; font-weight:650; letter-spacing:-0.01em; line-height:1.3; }
    .split { display:flex; gap:2px; height:8px; margin:8px 0; }
    .split div { border-radius:4px; min-width:3px; }
    .legend { display:flex; flex-wrap:wrap; gap:4px 16px; font-size:13.5px; color:var(--text-dim); }
    .legend span { display:inline-flex; align-items:center; gap:6px; white-space:nowrap; }
    .legend i { width:10px; height:10px; border-radius:3px; }

    /* Charts */
    .pair { display:grid; grid-template-columns:repeat(2, minmax(0, 1fr)); gap:16px; }
    .plot { position:relative; height:210px; margin-top:12px; }
    .plot.tall { height:320px; }
    .plot canvas { touch-action:pan-y; }
    .empty .plot canvas { visibility:hidden; }
    .empty .plot::after { content:"There are no readings yet. New readings are added every 5 minutes."; position:absolute; inset:0; display:grid; place-content:center; text-align:center; padding:20px; color:var(--text-dim); background:var(--empty); border-radius:10px; }

    /* Last 7 days */
    .days { display:grid; gap:4px; margin:18px 0 14px; }
    .day { display:grid; grid-template-columns:92px minmax(0, 1fr) 84px 84px 96px; align-items:center; gap:12px; font-size:14px; }
    .day > span:nth-child(n+3) { text-align:right; font-variant-numeric:tabular-nums; white-space:nowrap; }
    .day.head { color:var(--text-dim); font-size:13px; }
    .day b { font-weight:600; white-space:nowrap; }
    .day small { display:none; color:var(--text-dim); font-size:13px; }
    .hours { display:grid; grid-template-columns:repeat(24, minmax(0, 1fr)); gap:2px; }
    .hours i { height:30px; border-radius:4px; background:var(--empty); }
    .hours i[data-tip]:hover { outline:2px solid var(--text); }
    .hours span { white-space:nowrap; }
    .heat0 { background:color-mix(in srgb, var(--good) 26%, white) !important; }
    .heat1 { background:color-mix(in srgb, var(--good) 60%, white) !important; }
    .heat2 { background:color-mix(in srgb, var(--moderate) 52%, white) !important; }
    .heat3 { background:var(--moderate) !important; }
    .heat4 { background:var(--poor) !important; }
    #tooltip { position:fixed; z-index:5; pointer-events:none; background:var(--text); color:white; border-radius:8px; padding:8px 12px; font-size:13px; transform:translate(-50%, calc(-100% - 10px)); white-space:nowrap; }
    #tooltip b { display:block; font-size:15px; }
    #tooltip[hidden] { display:none; }

    dialog { border:none; border-radius:16px; padding:24px; max-width:380px; color:var(--text); box-shadow:0 20px 60px rgba(23,33,29,0.3); }
    dialog::backdrop { background:rgba(23,33,29,0.45); }
    dialog p { margin:8px 0 20px; }
    dialog .group { justify-content:flex-end; }

    @media (max-width:980px) {
      .now { grid-template-columns:260px minmax(0, 1fr); gap:24px; }
      .live { grid-column:1 / -1; grid-template-columns:repeat(3, 1fr); border-top:1px solid color-mix(in srgb, var(--level) 28%, var(--card)); padding-top:16px; }
      .summary { grid-template-columns:repeat(3, minmax(0, 1fr)); }
      .summary .wide { grid-column:1 / -1; }
    }
    @media (max-width:680px) {
      body { padding:12px; }
      .page { gap:12px; }
      .card { padding:16px; }
      .now, .pair { grid-template-columns:minmax(0, 1fr); }
      .now { text-align:center; padding:20px 16px; gap:16px; }
      .gauge { max-width:280px; margin:auto; }
      .verdict { justify-content:center; }
      .tip { margin-inline:auto; }
      .live { min-width:0; }
      .live dd { font-size:20px; }
      .value { font-size:17px; white-space:nowrap; }
      .summary { gap:8px; }
      .summary .card { padding:12px; }
      .plot.tall { height:260px; }
      .ranges, .ranges .switch { width:100%; }
      .ranges .switch button { flex:1; padding-inline:6px; }
      .day { grid-template-columns:minmax(0, 1fr) auto; gap:2px 8px; margin-bottom:8px; }
      .day > span { display:none; }
      .day small { display:inline; }
      .day .hours { grid-column:1 / -1; }
      .day.head { margin:0; }
      .day.head b, .day.head small { display:none; }
      .hours i { height:26px; border-radius:3px; }
    }
    @media (hover:none) { .hint { display:none; } }
    @media (prefers-reduced-motion:reduce) { * { transition:none !important; } }
  </style>
</head>
<body>
  <main class="page empty" id="page">
    <header class="bar">
      <div>
        <h1>Air Quality Monitor</h1>
        <p class="dim">ESP32 with SCD41 CO&#8322; sensor</p>
      </div>
      <div class="group">
        <span class="status" id="status" role="status">Connecting</span>
        <div class="switch" id="units">
          <button data-unit="C">&deg;C</button>
          <button data-unit="F">&deg;F</button>
        </div>
      </div>
    </header>

    <section class="card now" id="now">
      <svg class="gauge" viewBox="0 0 260 158" role="img" aria-labelledby="gaugeValue">
        <g id="gaugeLevels"></g>
        <g class="needle" id="needle" style="transform:rotate(0deg)" visibility="hidden"><circle cx="30" cy="130" r="11" fill="var(--level)" stroke="white" stroke-width="4"/></g>
        <text x="130" y="122" font-size="58" font-weight="700" letter-spacing="-2" id="gaugeValue">--</text>
        <text x="130" y="146" font-size="14" style="fill:var(--text-dim)">ppm CO&#8322;</text>
      </svg>
      <div>
        <div class="verdict" id="verdict">Waiting for readings</div>
        <p class="tip" id="tip"></p>
        <p class="dim" id="trend"></p>
      </div>
      <dl class="live">
        <div><dt>Temperature</dt><dd id="liveTemp">--</dd></div>
        <div><dt>Humidity</dt><dd id="liveHum">--</dd></div>
        <div><dt>Updated</dt><dd id="liveTime">--</dd></div>
      </dl>
    </section>

    <div class="bar ranges">
      <div class="switch" id="ranges">
        <button data-hours="3">3 hours</button>
        <button data-hours="24">24 hours</button>
        <button data-hours="168">7 days</button>
      </div>
      <div class="group">
        <span class="dim" id="period"></span>
        <button id="resetZoom" hidden>Reset zoom</button>
      </div>
    </div>

    <section class="summary">
      <div class="card"><div class="dim">Average CO&#8322;</div><div class="value" id="avg">--</div><div class="dim" id="avgNote"></div></div>
      <div class="card"><div class="dim">Highest CO&#8322;</div><div class="value" id="max">--</div><div class="dim" id="maxTime"></div></div>
      <div class="card"><div class="dim">Lowest CO&#8322;</div><div class="value" id="min">--</div><div class="dim" id="minTime"></div></div>
      <div class="card wide"><div class="dim">Time in each level</div><div class="split" id="split" style="margin-top:14px"></div><div class="legend" id="splitLegend"></div></div>
    </section>

    <section class="card">
      <div class="bar"><h2>CO&#8322; (ppm)</h2><span class="dim hint">Drag on a chart to zoom in</span></div>
      <div class="plot tall"><canvas id="co2Chart" role="img" aria-label="CO2 over time"></canvas></div>
    </section>
    <div class="pair">
      <section class="card">
        <h2 id="tempTitle">Temperature (&deg;C)</h2>
        <div class="plot"><canvas id="tempChart" role="img" aria-label="Temperature over time"></canvas></div>
      </section>
      <section class="card">
        <h2>Humidity (%)</h2>
        <div class="plot"><canvas id="humChart" role="img" aria-label="Humidity over time"></canvas></div>
      </section>
    </div>

    <section class="card">
      <h2>Last 7 days, hour by hour</h2>
      <p class="dim" id="worstHour">Average CO&#8322; for each hour of the day.</p>
      <div class="days" id="days"></div>
      <div class="legend" id="heatLegend"></div>
    </section>

    <footer class="bar">
      <p class="dim" id="logInfo"></p>
      <div class="group">
        <button id="download">Download CSV</button>
        <button id="delete" class="danger">Delete all data</button>
      </div>
    </footer>
  </main>

  <div id="tooltip" hidden></div>
  <dialog id="deleteDialog">
    <h2>Delete all data?</h2>
    <p>This deletes all the readings stored in the .csv file. You can't undo this.</p>
    <form method="dialog" class="group">
      <button value="cancel">Cancel</button>
      <button value="delete" class="solid">Delete all data</button>
    </form>
  </dialog>

  <script>
    // CO2 thresholds in ppm
    const GOOD_CO2 = 1000;   // Below this value the air quality is good
    const POOR_CO2 = 2000;   // Above this value the air quality is poor
    const GAUGE_MIN = 400;   // Values displayed on the gauge
    const GAUGE_MAX = 3000;

    const MINUTE = 60000, HOUR = 60 * MINUTE, DAY = 24 * HOUR;
    const MAX_GAP = 15 * MINUTE;  // Longer gaps without readings are ignored
    const COLORS = { good: '#00997a', moderate: '#db8400', poor: '#c62f3a', temp: '#a8479b', hum: '#257de0', text: '#17211d', dim: '#5a6862', grid: '#e6ece9' };

    const LEVELS = [
      { name: 'Good',     min: 0,        max: GOOD_CO2, color: COLORS.good,     tip: 'The air is fresh. Nothing to do here.',
        icon: '<circle cx="12" cy="12" r="11"/><path d="M7 12.5l3.5 3.5L17 9"/>' },
      { name: 'Moderate', min: GOOD_CO2, max: POOR_CO2, color: COLORS.moderate, tip: 'The air is getting stuffy. Open a window to let some fresh air in.',
        icon: '<path d="M12 1.5L23.5 22H.5z"/><path d="M12 9v6M12 18.4v.1"/>' },
      { name: 'Poor',     min: POOR_CO2, max: Infinity, color: COLORS.poor,     tip: 'The room needs ventilation. Open the windows now.',
        icon: '<path d="M7.5 1h9L23 7.5v9L16.5 23h-9L1 16.5v-9z"/><path d="M12 6.5v7M12 17.2v.1"/>' }
    ];
    const HEAT = [400, (400 + GOOD_CO2) / 2, GOOD_CO2, (GOOD_CO2 + POOR_CO2) / 2, POOR_CO2];  // First value of each heatmap color

    let allData = [];        // All the readings stored in the .csv file
    let arrived = null;      // Last reading received while the .csv file was loading
    let live = null;         // Latest reading sent by the ESP32
    let lastSeen = 0;        // When we received the latest reading
    let hours = 24;          // Selected time range
    let zoomed = null;       // Selected section of the charts: { from, to }
    let unit = localStorage.getItem('unit') || 'C';
    let charts = {};

    const byId = id => document.getElementById(id);
    const setText = (id, text) => { byId(id).textContent = text; };
    const getLevel = co2 => LEVELS.find(l => co2 < l.max);
    const toUnit = c => unit === 'C' ? c : c * 9 / 5 + 32;
    const average = arr => arr.reduce((a, b) => a + b, 0) / arr.length;

    // Functions to format the numbers and dates
    const two = n => String(n).padStart(2, '0');
    const fmtPpm = n => Math.round(n).toLocaleString('en-US');
    const startOfDay = t => new Date(t).setHours(0, 0, 0, 0);
    const fmtClock = t => `${two(new Date(t).getHours())}:${two(new Date(t).getMinutes())}`;
    const fmtDay = t => {
      const d = new Date(t);
      return `${['Sun', 'Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat'][d.getDay()]}, ${['Jan', 'Feb', 'Mar', 'Apr', 'May', 'Jun', 'Jul', 'Aug', 'Sep', 'Oct', 'Nov', 'Dec'][d.getMonth()]} ${d.getDate()}`;
    };
    const fmtDate = t => `${fmtDay(t)} at ${fmtClock(t)}`;
    const fmtDuration = ms => {
      const mins = Math.round(ms / MINUTE);
      return mins < 60 ? `${mins}m` : `${Math.floor(mins / 60)}h ${mins % 60}m`;
    };

    // Convert a line of the .csv file into an object
    function parseLine(line) {
      const [co2, temp_c, temp_f, hum, time, day] = line.trim().split(',');
      const t = new Date(`${day}T${time}`).getTime();
      if (isNaN(t) || isNaN(parseFloat(co2))) return null;
      return { co2: parseFloat(co2), temp: parseFloat(temp_c), hum: parseFloat(hum), t };
    }

    // Add a new reading (if it isn't already on the list)
    function addReading(reading) {
      if (!allData.some(r => r.t === reading.t)) allData.push(reading);
    }

    async function loadCSVData() {
      arrived = null;
      try {
        const response = await fetch('/data');
        if (!response.ok) throw new Error('Request failed: /data');
        const lines = (await response.text()).trim().split('\n');
        allData = lines.slice(1).map(parseLine).filter(r => r !== null).sort((a, b) => a.t - b.t);
        if (arrived) addReading(arrived);
        zoomed = null;
        updatePage();
      } catch (e) { console.error('Error:', e); }
    }

    // ----- Current air quality -----
    const gaugePosition = co2 => (Math.min(Math.max(co2, GAUGE_MIN), GAUGE_MAX) - GAUGE_MIN) / (GAUGE_MAX - GAUGE_MIN) * 180;

    function createGauge() {
      const point = (angle, r) => {
        const a = (180 - angle) * Math.PI / 180;
        return `${(130 + r * Math.cos(a)).toFixed(1)} ${(130 - r * Math.sin(a)).toFixed(1)}`;
      };
      const arcs = LEVELS.map((l, i) => {
        const from = gaugePosition(l.min) + (i > 0 ? 5 : 0);
        const to = gaugePosition(l.max) - (i < LEVELS.length - 1 ? 5 : 0);
        return `<path d="M${point(from, 100)} A100 100 0 0 1 ${point(to, 100)}" stroke="${l.color}"/>`;
      });
      const labels = [GOOD_CO2, POOR_CO2].map(v => {
        const [x, y] = point(gaugePosition(v), 119).split(' ');
        return `<text x="${x}" y="${y}" font-size="11.5" style="fill:var(--text-dim)">${fmtPpm(v)}</text>`;
      });
      byId('gaugeLevels').innerHTML = arcs.join('') + labels.join('');
    }

    function updateNow() {
      const last = allData[allData.length - 1];
      const r = live || last;
      if (!r) return;
      const level = getLevel(r.co2);

      byId('now').style.setProperty('--level', level.color);
      byId('gaugeLevels').querySelectorAll('path').forEach((path, i) => path.classList.toggle('active', LEVELS[i] === level));
      byId('needle').setAttribute('visibility', 'visible');
      byId('needle').style.transform = `rotate(${gaugePosition(r.co2)}deg)`;
      setText('gaugeValue', fmtPpm(r.co2));
      byId('verdict').innerHTML = `<svg viewBox="0 0 24 24" fill="${level.color}" stroke="white" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">${level.icon.replace('/>', ' stroke="none"/>')}</svg>${level.name}`;
      setText('tip', level.tip);
      setText('liveTemp', `${toUnit(r.temp).toFixed(1)}°${unit}`);
      setText('liveHum', `${r.hum.toFixed(0)}%`);
      setText('liveTime', live ? live.updated : fmtClock(r.t));

      // Compare with the readings from one hour ago
      const before = last ? allData.filter(d => Math.abs(last.t - HOUR - d.t) < 5 * MINUTE) : [];
      if (before.length === 0) { setText('trend', ''); return; }
      const change = r.co2 - average(before.map(d => d.co2));
      setText('trend', Math.abs(change) < 30 ? 'Steady over the last hour' : `${change > 0 ? 'Up' : 'Down'} ${fmtPpm(Math.abs(change))} ppm in the last hour`);
    }

    // ----- Charts -----
    // Reduce the number of points to draw. It keeps the min and max values, so that all peaks are displayed
    function getPoints(readings, getValue) {
      const size = Math.ceil(readings.length / 350);
      const points = [];
      for (let start = 0, end; start < readings.length; start = end) {
        const isGap = i => readings[i].t - readings[i - 1].t > MAX_GAP;
        if (start > 0 && isGap(start)) points.push({ x: readings[start].t, y: NaN });  // Don't draw a line when there's no data
        for (end = start + 1; end < readings.length && end - start < size && !isGap(end); end++);
        const group = readings.slice(start, end).map(r => ({ x: r.t, y: getValue(r) }));
        const min = group.reduce((a, b) => b.y < a.y ? b : a);
        const max = group.reduce((a, b) => b.y > a.y ? b : a);
        points.push(...(min === max ? [min] : [min, max].sort((a, b) => a.x - b.x)));
      }
      const last = readings[readings.length - 1];
      if (last && points[points.length - 1].x !== last.t) points.push({ x: last.t, y: getValue(last) });
      return points;
    }

    // Vertical gradient that changes color at each CO2 threshold
    function levelGradient(chart, alpha) {
      const { ctx, chartArea, scales } = chart;
      if (!chartArea) return COLORS.good;
      const gradient = ctx.createLinearGradient(0, chartArea.bottom, 0, chartArea.top);
      const position = v => Math.min(Math.max((chartArea.bottom - scales.y.getPixelForValue(v)) / (chartArea.bottom - chartArea.top), 0), 1);
      LEVELS.forEach(l => {
        gradient.addColorStop(position(l.min), l.color + alpha);
        gradient.addColorStop(position(Math.min(l.max, 1e6)), l.color + alpha);
      });
      return gradient;
    }

    // Time labels: choose an interval that fits the chart
    function buildTimeTicks(scale) {
      const steps = [5 * MINUTE, 10 * MINUTE, 15 * MINUTE, 30 * MINUTE, HOUR, 2 * HOUR, 3 * HOUR, 6 * HOUR, 12 * HOUR, DAY];
      const step = steps.find(s => (scale.max - scale.min) / s <= Math.max(scale.width / 78, 2)) || DAY;
      scale.ticks = [];
      for (let t = startOfDay(scale.min); t <= scale.max; t += step) if (t >= scale.min) scale.ticks.push({ value: t });
    }

    // Draws the threshold lines, the vertical line on the cursor position, and a dot on the latest reading
    let hoverTime = null;
    const isWide = chart => chart.canvas.parentNode.clientWidth > 500;  // On small screens, there's no space for the threshold names
    const extrasPlugin = {
      id: 'extras',
      beforeDatasetsDraw(chart) {
        const { ctx, chartArea: area, scales: { x, y } } = chart;
        const line = (x1, y1, x2, y2, dash) => {
          ctx.strokeStyle = COLORS.dim; ctx.lineWidth = dash.length ? 1.5 : 1; ctx.setLineDash(dash);
          ctx.beginPath(); ctx.moveTo(x1, y1); ctx.lineTo(x2, y2); ctx.stroke();
        };
        ctx.save();
        if (chart.canvas.id === 'co2Chart') {
          ctx.font = `12px ${Chart.defaults.font.family}`; ctx.fillStyle = COLORS.dim;
          LEVELS.slice(1).filter(l => l.min < y.max).forEach(l => {
            const top = y.getPixelForValue(l.min);
            line(area.left, top, area.right, top, [6, 4]);
            if (isWide(chart)) {
              ctx.fillText(l.name, area.right + 10, top - 2);
              ctx.fillText(`${fmtPpm(l.min)} ppm`, area.right + 10, top + 13);
            }
          });
        }
        if (hoverTime !== null && hoverTime >= x.min && hoverTime <= x.max) line(x.getPixelForValue(hoverTime), area.top, x.getPixelForValue(hoverTime), area.bottom, []);
        ctx.restore();
      },
      afterDatasetsDraw(chart) {
        const data = chart.data.datasets[0].data, last = data[data.length - 1];
        const { ctx, scales: { x, y } } = chart;
        if (!last || last.x !== allData[allData.length - 1].t) return;
        ctx.save();
        ctx.fillStyle = chart.canvas.id === 'co2Chart' ? getLevel(last.y).color : chart.data.datasets[0].borderColor;
        ctx.strokeStyle = 'white'; ctx.lineWidth = 2;
        ctx.beginPath(); ctx.arc(x.getPixelForValue(last.x), y.getPixelForValue(last.y), 5, 0, 2 * Math.PI); ctx.fill(); ctx.stroke();
        ctx.restore();
      },
      // Highlight the same time on the three charts
      afterEvent(chart, { event }) {
        if (event.type !== 'mousemove' && event.type !== 'mouseout') return;
        const active = event.type === 'mouseout' ? [] : chart.getActiveElements();
        const time = active.length ? chart.data.datasets[0].data[active[0].index].x : null;
        if (time === hoverTime) return;
        hoverTime = time;
        Object.values(charts).filter(c => c !== chart).forEach(other => {
          let nearest = -1;
          other.data.datasets[0].data.forEach((p, i, data) => {
            if (time !== null && !isNaN(p.y) && (nearest < 0 || Math.abs(p.x - time) < Math.abs(data[nearest].x - time))) nearest = i;
          });
          const elements = nearest < 0 ? [] : [{ datasetIndex: 0, index: nearest }];
          other.setActiveElements(elements);
          other.tooltip.setActiveElements(elements, { x: 0, y: 0 });
          other.update('none');
        });
        chart.draw();
      }
    };

    function createChart(canvasId, color, fill, format, yScale) {
      return new Chart(byId(canvasId), {
        type: 'line',
        data: { datasets: [{ data: [], borderColor: color, backgroundColor: fill, fill: 'start', borderWidth: 2, borderJoinStyle: 'round', pointRadius: 0, pointHoverRadius: 5, pointHoverBorderWidth: 2, pointHoverBorderColor: 'white', pointHoverBackgroundColor: ctx => ctx.parsed && canvasId === 'co2Chart' ? getLevel(ctx.parsed.y || 0).color : color }] },
        options: {
          responsive: true,
          maintainAspectRatio: false,
          animation: false,
          parsing: false,
          interaction: { mode: 'nearest', axis: 'x', intersect: false },
          layout: { padding: { top: 6, right: 8 } },
          scales: {
            x: { type: 'linear', afterBuildTicks: buildTimeTicks, grid: { display: false }, border: { color: '#c3ccc7' },
                 ticks: { maxRotation: 0, autoSkip: false, callback: t => t === startOfDay(t) ? fmtDay(t) : fmtClock(t) } },
            y: { grid: { color: COLORS.grid }, border: { display: false }, ticks: { maxTicksLimit: 6, padding: 8 }, ...yScale }
          },
          plugins: {
            legend: { display: false },
            tooltip: { backgroundColor: COLORS.text, titleFont: { size: 15 }, padding: 10, cornerRadius: 8, displayColors: false,
                       callbacks: { title: items => items.length ? format(items[0].parsed.y) : '', label: item => fmtDate(item.parsed.x) } },
            zoom: { zoom: { mode: 'x', drag: { enabled: true, threshold: 8, backgroundColor: 'rgba(23,33,29,0.10)' },
                            onZoomComplete: ({ chart }) => zoomTo(chart.scales.x.min, chart.scales.x.max) } }
          }
        },
        plugins: [extrasPlugin]
      });
    }

    function createCharts() {
      Chart.defaults.font.family = getComputedStyle(document.body).fontFamily;
      Chart.defaults.font.size = 12;
      Chart.defaults.color = COLORS.dim;
      charts.co2 = createChart('co2Chart', ctx => levelGradient(ctx.chart, 'ff'), ctx => levelGradient(ctx.chart, '1f'), v => `${fmtPpm(v)} ppm, ${getLevel(v).name.toLowerCase()}`, { suggestedMin: 400, suggestedMax: GOOD_CO2 * 1.15 });
      charts.temp = createChart('tempChart', COLORS.temp, COLORS.temp + '17', v => `${v.toFixed(1)}°${unit}`, { grace: '15%' });
      charts.hum = createChart('humChart', COLORS.hum, COLORS.hum + '17', v => `${v.toFixed(1)}%`, { grace: '15%' });
    }

    // Hide the tooltips and the vertical line
    function clearHover() {
      hoverTime = null;
      Object.values(charts).forEach(chart => {
        chart.setActiveElements([]);
        chart.tooltip.setActiveElements([], { x: 0, y: 0 });
      });
    }

    function zoomTo(from, to) {
      if (to - from < 30 * MINUTE) to = from + 30 * MINUTE;
      zoomed = { from, to };
      updateRange();
    }

    // ----- Charts and summary for the selected time range -----
    function updateRange() {
      const last = allData[allData.length - 1];
      byId('page').classList.toggle('empty', !last);
      byId('resetZoom').hidden = !zoomed;
      document.querySelectorAll('#ranges button').forEach(b => b.setAttribute('aria-pressed', !zoomed && +b.dataset.hours === hours));

      const { from, to } = zoomed || { from: (last ? last.t : Date.now()) - hours * HOUR, to: last ? last.t : Date.now() };
      const readings = allData.filter(r => r.t >= from && r.t <= to);

      const draw = (chart, getValue) => {
        chart.data.datasets[0].data = getPoints(readings, getValue);
        Object.assign(chart.options.scales.x, { min: from, max: to });
        chart.update();
      };
      clearHover();
      setText('tempTitle', `Temperature (°${unit})`);
      charts.co2.options.layout.padding = { top: 6, right: isWide(charts.co2) ? 76 : 8 };
      draw(charts.co2, r => r.co2);
      draw(charts.temp, r => toUnit(r.temp));
      draw(charts.hum, r => r.hum);

      if (readings.length === 0) {
        ['avg', 'max', 'min'].forEach(id => setText(id, '--'));
        ['avgNote', 'maxTime', 'minTime', 'splitLegend', 'period'].forEach(id => setText(id, ''));
        byId('split').innerHTML = '';
        return;
      }
      const min = readings.reduce((a, b) => b.co2 < a.co2 ? b : a);
      const max = readings.reduce((a, b) => b.co2 > a.co2 ? b : a);
      const avg = average(readings.map(r => r.co2));
      setText('period', `${fmtDate(readings[0].t)} to ${fmtDate(readings[readings.length - 1].t)}`);
      setText('avg', `${fmtPpm(avg)} ppm`);
      setText('avgNote', getLevel(avg).name);
      setText('max', `${fmtPpm(max.co2)} ppm`);
      setText('maxTime', fmtDate(max.t));
      setText('min', `${fmtPpm(min.co2)} ppm`);
      setText('minTime', fmtDate(min.t));

      const times = LEVELS.map(l => timeInLevel(readings, l.min, l.max));
      byId('split').innerHTML = LEVELS.map((l, i) => times[i] ? `<div style="flex:${times[i]}; background:${l.color}"></div>` : '').join('');
      byId('splitLegend').innerHTML = LEVELS.map((l, i) => `<span><i style="background:${l.color}"></i>${l.name} ${fmtDuration(times[i])}</span>`).join('');
    }

    // Time with the CO2 between two values
    function timeInLevel(readings, min, max) {
      let total = 0;
      for (let i = 1; i < readings.length; i++) {
        const gap = readings[i].t - readings[i - 1].t;
        if (gap <= MAX_GAP && readings[i - 1].co2 >= min && readings[i - 1].co2 < max) total += gap;
      }
      return total;
    }

    // ----- Last 7 days, hour by hour -----
    function updateDays() {
      const last = allData[allData.length - 1];
      const firstDay = last ? startOfDay(startOfDay(last.t) - 5.5 * DAY) : 0;
      const days = new Map();
      const byHour = Array.from({ length: 24 }, () => []);
      allData.filter(r => r.t >= firstDay).forEach(r => {
        const day = startOfDay(r.t), hour = new Date(r.t).getHours();
        if (!days.has(day)) days.set(day, { readings: [], byHour: Array.from({ length: 24 }, () => []) });
        days.get(day).readings.push(r);
        days.get(day).byHour[hour].push(r.co2);
        byHour[hour].push(r.co2);
      });

      const head = `<div class="day head"><b>Day</b><div class="hours">${[...Array(24).keys()].map(h => `<span>${h % 6 === 0 ? two(h) + ':00' : ''}</span>`).join('')}</div><span>Average</span><span>Highest</span><span>Over ${fmtPpm(GOOD_CO2)}</span></div>`;
      const rows = [...days].reverse().map(([day, d]) => {
        const cells = d.byHour.map((values, h) => {
          if (values.length === 0) return '<i></i>';
          const avg = average(values);
          const heat = HEAT.filter(v => avg >= v).length - 1;
          return `<i class="heat${Math.max(heat, 0)}" data-tip="${fmtPpm(avg)} ppm" data-time="${fmtDay(day)}, ${two(h)}:00 to ${two((h + 1) % 24)}:00"></i>`;
        }).join('');
        const avg = fmtPpm(average(d.readings.map(r => r.co2)));
        const max = fmtPpm(Math.max(...d.readings.map(r => r.co2)));
        const over = fmtDuration(timeInLevel(d.readings, GOOD_CO2, Infinity));
        return `<div class="day"><b>${fmtDay(day)}</b><small>average ${avg}, highest ${max}</small><div class="hours">${cells}</div><span>${avg}</span><span>${max}</span><span>${over}</span></div>`;
      }).join('');
      byId('days').innerHTML = head + rows;

      const full = byHour.map((values, h) => ({ h, avg: values.length ? average(values) : 0 }));
      const worst = full.reduce((a, b) => b.avg > a.avg ? b : a);
      setText('worstHour', days.size > 1 ? `The CO₂ is usually higher between ${two(worst.h)}:00 and ${two((worst.h + 1) % 24)}:00, with ${fmtPpm(worst.avg)} ppm on average.` : 'Average CO₂ for each hour of the day.');
    }

    function updatePage() {
      updateNow();
      updateRange();
      updateDays();
      setText('logInfo', allData.length ? `${allData.length.toLocaleString('en-US')} readings stored since ${fmtDate(allData[0].t)}` : 'No readings stored yet');
    }

    function setUnit(newUnit) {
      unit = newUnit;
      localStorage.setItem('unit', unit);
      document.querySelectorAll('#units button').forEach(b => b.setAttribute('aria-pressed', b.dataset.unit === unit));
      updateNow();
      updateRange();
    }

    function setupControls() {
      byId('units').addEventListener('click', e => { if (e.target.dataset.unit) setUnit(e.target.dataset.unit); });
      byId('ranges').addEventListener('click', e => {
        if (!e.target.dataset.hours) return;
        hours = +e.target.dataset.hours;
        zoomed = null;
        updateRange();
      });
      byId('resetZoom').addEventListener('click', () => { zoomed = null; updateRange(); });
      byId('download').addEventListener('click', () => { window.location.href = '/download'; });
      byId('delete').addEventListener('click', () => { byId('deleteDialog').returnValue = ''; byId('deleteDialog').showModal(); });
      byId('deleteDialog').addEventListener('close', () => {
        if (byId('deleteDialog').returnValue === 'delete') fetch('/delete', { method: 'POST' });
      });

      // Tooltip with the value of each hour
      byId('days').addEventListener('pointerover', e => {
        const { tip, time } = e.target.dataset;
        byId('tooltip').hidden = !tip;
        if (!tip) return;
        const box = e.target.getBoundingClientRect();
        byId('tooltip').innerHTML = `<b>${tip}</b>${time}`;
        const half = byId('tooltip').offsetWidth / 2 + 8;
        byId('tooltip').style.left = Math.min(Math.max(box.left + box.width / 2, half), document.documentElement.clientWidth - half) + 'px';
        byId('tooltip').style.top = box.top + 'px';
      });
      byId('days').addEventListener('pointerleave', () => { byId('tooltip').hidden = true; });
      window.addEventListener('scroll', () => { byId('tooltip').hidden = true; });

      const ranges = ['Below ' + fmtPpm(HEAT[1]), ...HEAT.slice(1, -1).map((v, i) => `${fmtPpm(v)} to ${fmtPpm(HEAT[i + 2])}`), `${fmtPpm(POOR_CO2)} ppm or more`];
      byId('heatLegend').innerHTML = ranges.map((r, i) => `<span><i class="heat${i}"></i>${r}</span>`).join('') + '<span><i style="background:var(--empty)"></i>No data</span>';
    }

    // Receive the new readings from the ESP32 (Server-Sent Events)
    function startEvents() {
      const source = new EventSource('/events');
      let connectedBefore = false;

      source.addEventListener('open', () => {
        if (connectedBefore) loadCSVData();   // Get the readings missed while disconnected
        connectedBefore = true;
      });
      source.addEventListener('readings', e => {
        live = JSON.parse(e.data);
        live.updated = fmtClock(Date.now());
        lastSeen = Date.now();
        updateNow();
        updateStatus();
      });
      source.addEventListener('log', e => {
        const reading = parseLine(e.data);
        if (!reading) return;
        arrived = reading;
        addReading(reading);
        updatePage();
      });
      source.addEventListener('reload', loadCSVData);
      setInterval(updateStatus, 2000);
    }

    function updateStatus() {
      const isLive = Date.now() - lastSeen < 20000;
      byId('status').classList.toggle('online', isLive);
      const text = isLive ? 'Live' : lastSeen ? 'No new readings' : 'Connecting';
      if (byId('status').textContent !== text) setText('status', text);
    }

    window.onload = () => {
      createGauge();
      createCharts();
      setupControls();
      setUnit(unit);
      loadCSVData();
      startEvents();
    };
  </script>
</body>
</html>
)HTMLPAGE";

// Get the time and date in the .csv file format: HH:MM:SS,YYYY-MM-DD
String getTimestamp() {
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo, 1000)) return "";
  char buf[20];
  strftime(buf, sizeof(buf), "%H:%M:%S,%Y-%m-%d", &timeinfo);
  return String(buf);
}

// Create a new .csv file that only has the header
void createLogFile() {
  File file = LittleFS.open(dataFile, FILE_WRITE);
  if (!file) {
    Serial.println("Failed to create the .csv file");
    return;
  }
  file.printf("%s\n", csvHeader);
  file.close();
}

// Initialize LittleFS and create the .csv file if it doesn't exist
void initLittleFS() {
  if (!LittleFS.begin(true)) {
    Serial.println("LittleFS mount failed even after format attempt.");
    return;
  }
  if (!LittleFS.exists(dataFile)) createLogFile();
}

// Initialize the SCD41 sensor and start taking measurements
void initSCD41() {
  Wire.begin(SDA_PIN, SCL_PIN);
  scd41.begin(Wire, SCD41_I2C_ADDR_62);
  delay(30);

  // The sensor might still be running from before the ESP32 reset, so we need to stop it first
  scd41.wakeUp();
  scd41.stopPeriodicMeasurement();
  scd41.reinit();

  if (scd41.startPeriodicMeasurement() != 0) {
    Serial.println("SCD41 not found! Check your wiring.");
    while (1) delay(1000);
  }
}

// Get new readings from the SCD41. Returns false if there isn't a new measurement yet
bool readSCD41() {
  bool dataReady = false;
  if (scd41.getDataReadyStatus(dataReady) != 0 || !dataReady) return false;

  uint16_t newCo2;
  float newTemperature, newHumidity;
  if (scd41.readMeasurement(newCo2, newTemperature, newHumidity) != 0 || newCo2 == 0) {
    Serial.println("Failed to read from the SCD41 sensor");
    return false;
  }

  co2 = newCo2;
  temperature = newTemperature;
  humidity = newHumidity;
  newReading = true;
  return true;
}

// Send the latest readings to the web page
void sendReadings() {
  char json[64];
  snprintf(json, sizeof(json), "{\"co2\":%u,\"temp\":%.2f,\"hum\":%.2f}", co2, temperature, humidity);
  events.send(json, "readings", millis());
}

// When the .csv file gets too big, keep only the most recent readings
void trimLogFile() {
  File oldFile = LittleFS.open(dataFile, FILE_READ);
  if (!oldFile) return;
  if (oldFile.size() < MAX_LOG_SIZE) {
    oldFile.close();
    return;
  }

  File newFile = LittleFS.open(tempFile, FILE_WRITE);
  if (!newFile) {
    oldFile.close();
    return;
  }
  newFile.printf("%s\n", csvHeader);
  oldFile.seek(oldFile.size() - KEEP_LOG_SIZE);
  oldFile.readStringUntil('\n');  // Skip the first line because it might be incomplete

  bool ok = true;
  uint8_t buffer[512];
  while (ok && oldFile.available()) {
    size_t len = oldFile.read(buffer, sizeof(buffer));
    ok = len > 0 && newFile.write(buffer, len) == len;
  }
  oldFile.close();
  newFile.close();

  if (ok) LittleFS.rename(tempFile, dataFile);
  else LittleFS.remove(tempFile);
}

// Log the SCD41 data on the .csv file
bool logData() {
  if (!newReading) return false;
  newReading = false;
  String timestamp = getTimestamp();
  if (timestamp == "") {
    Serial.println("Failed to obtain time, trying again with the next reading");
    return false;
  }

  char line[80];
  float tempF = temperature * 9.0 / 5.0 + 32.0;
  snprintf(line, sizeof(line), "%u,%.2f,%.2f,%.2f,%s", co2, temperature, tempF, humidity, timestamp.c_str());

  File file = LittleFS.open(dataFile, FILE_APPEND);
  if (!file) {
    Serial.println("Failed to open the .csv file");
    return false;
  }
  file.printf("%s\n", line);
  file.close();

  events.send(line, "log", millis());
  trimLogFile();
  return true;
}

// Sets up all the web server routes
void setupWebServerRoutes() {
  // Serve the web page
  server.on("/", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send(200, "text/html", (const uint8_t*)INDEX_HTML, strlen(INDEX_HTML));
  });

  // Send the content of the .csv file to build the charts
  server.on("/data", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send(LittleFS, dataFile, "text/csv");
  });

  // Download the .csv file
  server.on("/download", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send(LittleFS, dataFile, "text/csv", true);
  });

  // Delete all the data (the file is cleared in the loop)
  server.on("/delete", HTTP_POST, [](AsyncWebServerRequest *request) {
    deleteRequested = true;
    request->send(200);
  });

  server.onNotFound([](AsyncWebServerRequest *request) {
    request->send(404, "text/plain", "Not found");
  });

  // Handle the events sent to the web page
  server.addHandler(&events);
}

void setup() {
  Serial.begin(115200);

  // Initialize the SCD41 sensor
  initSCD41();

  // Initialize LittleFS
  initLittleFS();

  // Start the Wi-Fi connection
  WiFi.begin(ssid, password);
  Serial.print("Connecting to Wi-Fi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWi-Fi Connected!");
  // Print the ESP32 IP Address
  Serial.print("Access ESP32 IP Address: http://");
  Serial.println(WiFi.localIP());

  // Configure NTP time
  configTime(gmtOffset_sec, daylightOffset_sec, ntpServer);

  // Set up routes requests and start the web server
  setupWebServerRoutes();
  server.begin();
  Serial.println("ESP32 SCD41 Web Server started!");
}

void loop() {
  // Check if the SCD41 has new readings and send them to the web page
  if (millis() - previousCheck >= checkInterval) {
    previousCheck = millis();
    if (readSCD41()) sendReadings();
  }

  // Log the first reading when the board starts, and then log a new reading every 5 minutes
  if (firstLog || millis() - previousLog >= logInterval) {
    if (logData()) {
      firstLog = false;
      previousLog = millis();
    }
  }

  // Delete all the data when requested on the web page
  if (deleteRequested) {
    deleteRequested = false;
    createLogFile();
    events.send("deleted", "reload", millis());
  }
  delay(10);
}

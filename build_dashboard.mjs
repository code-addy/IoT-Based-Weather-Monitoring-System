// ====================================================================
// build_dashboard.mjs - Generate arduino_weather_station/dashboard.h
//
// The dashboard has ONE source: web_preview/index.html + style.css + app.js.
// This script inlines the CSS and JS into the HTML and writes it as a
// raw string literal that the firmware serves from flash.
//
//   node tools/build_dashboard.mjs          # regenerate dashboard.h
//   node tools/build_dashboard.mjs --check  # exit 1 if dashboard.h is out of date
// ====================================================================
import { readFileSync, writeFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');
const src = (f) => readFileSync(join(root, 'web_preview', f), 'utf8').replace(/\r\n/g, '\n');
const outPath = join(root, 'arduino_weather_station', 'dashboard.h');

const CSS_TAG = '<link rel="stylesheet" href="style.css">';
const JS_TAG = '<script src="app.js"></script>';
const DELIM = 'rawliteral';

let html = src('index.html');
for (const tag of [CSS_TAG, JS_TAG]) {
  if (!html.includes(tag)) throw new Error(`index.html must contain exactly: ${tag}`);
}
html = html
  .replace(CSS_TAG, () => `<style>\n${src('style.css')}\n</style>`)
  .replace(JS_TAG, () => `<script>\n${src('app.js')}\n</script>`);

if (html.includes(`)${DELIM}"`)) throw new Error(`Source contains the raw-string terminator )${DELIM}"`);

const header = `// ====================================================================
// dashboard.h - GENERATED FILE, DO NOT EDIT BY HAND
//
// Source: web_preview/index.html, web_preview/style.css, web_preview/app.js
// Regenerate with:  node tools/build_dashboard.mjs
// Stored in flash (const) and streamed by serveDashboard().
// Size: ${Buffer.byteLength(html, 'utf8')} bytes
// ====================================================================
#ifndef DASHBOARD_H
#define DASHBOARD_H

#include <Arduino.h>

const char INDEX_HTML[] PROGMEM = R"${DELIM}(${html})${DELIM}";

#endif // DASHBOARD_H
`;

if (process.argv.includes('--check')) {
  let current = '';
  try { current = readFileSync(outPath, 'utf8').replace(/\r\n/g, '\n'); } catch {}
  if (current !== header) {
    console.error('dashboard.h is OUT OF DATE. Run: node tools/build_dashboard.mjs');
    process.exit(1);
  }
  console.log('dashboard.h is in sync with web_preview/.');
} else {
  writeFileSync(outPath, header);
  console.log(`Wrote ${outPath} (${Buffer.byteLength(html, 'utf8')} bytes of HTML).`);
}

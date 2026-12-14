/* Weather + rest-of-day forecast + phone QR city picker for Home+.
 * Uses Open-Meteo forecast & geocoding APIs (no API key needed) and caches location in config.json. */
'use strict';

const https = require('https');
const http = require('http');
const crypto = require('crypto');
const { requestOptions, lanAddress } = require('./net');
const qr = require('./qr');
const { tr, tn, tag } = require('./lang');

const DEFAULT_LOC = { city: 'Kyiv', lat: 50.4501, lon: 30.5234 };
const TTL_MS = 30 * 60 * 1000;
const LIFETIME_MS = 15 * 60 * 1000;

function fetchJson(url) {
  return new Promise((resolve) => {
    const mod = url.startsWith('https:') ? https : http;
    let done = false;
    const finish = (v) => { if (!done) { done = true; resolve(v); } };
    const req = mod.request(requestOptions(url, { method: 'GET', timeout: 6000 }), (res) => {
      if (res.statusCode !== 200) { res.resume(); return finish(null); }
      let buf = '';
      res.setEncoding('utf8');
      res.on('data', (c) => { if (buf.length < 131072) buf += c; });
      res.on('end', () => {
        try { finish(JSON.parse(buf)); } catch (e) { finish(null); }
      });
    });
    req.on('timeout', () => { req.destroy(); finish(null); });
    req.on('error', () => finish(null));
    req.end();
  });
}

function wmoKind(code, isDay) {
  if (code === 0 || code === 1) return isDay ? 'sun' : 'moon';
  if (code === 2 || code === 3 || code === 45 || code === 48) return 'cloud';
  if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82)) return 'rain';
  if ((code >= 71 && code <= 77) || code === 85 || code === 86) return 'snow';
  if (code >= 95) return 'storm';
  return 'cloud';
}

function wmoText(code) {
  if (code === 0) return tn('Clear');
  if (code === 1) return tn('Mainly clear');
  if (code === 2) return tn('Partly cloudy');
  if (code === 3) return tn('Overcast');
  if (code === 45 || code === 48) return tn('Fog');
  if (code >= 51 && code <= 57) return tn('Drizzle');
  if ((code >= 61 && code <= 67) || (code >= 80 && code <= 82)) return tn('Rain');
  if ((code >= 71 && code <= 77) || code === 85 || code === 86) return tn('Snow');
  if (code >= 95) return tn('Thunderstorm');
  return tn('Cloudy');
}

const esc = (s) => String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');

function locationPageHtml({ title, subtitle, currentCity, placeholder, searchLabel, emptyLabel, savedLabel }) {
  return `<!doctype html><html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">` +
    `<title>${esc(title)}</title><style>` +
    `body{margin:0;padding:24px 18px 48px;background:#111318;color:#f5f5f7;font:16px/1.45 -apple-system,BlinkMacSystemFont,sans-serif;max-width:520px;margin:0 auto}` +
    `h1{font-size:24px;margin:0 0 6px}p{color:#9ca3af;margin:0 0 16px;font-size:14px}` +
    `.row{display:flex;gap:8px;margin-bottom:14px}` +
    `input{flex:1;padding:13px 14px;border-radius:12px;border:1px solid #2b303c;background:#1c1f27;color:#fff;font-size:16px;outline:none}` +
    `.btn{padding:13px 18px;border:0;border-radius:12px;background:#0a84ff;color:#fff;font-size:15px;font-weight:600;cursor:pointer}` +
    `#status{margin:10px 0;font-size:14px;color:#34d399;min-height:20px}` +
    `.item{display:block;width:100%;text-align:left;padding:14px;margin-bottom:8px;border-radius:12px;border:1px solid #2b303c;background:#1c1f27;color:#f5f5f7;font-size:15px;cursor:pointer}` +
    `.item small{display:block;color:#9ca3af;font-size:13px;margin-top:2px}` +
    `</style></head><body>` +
    `<h1>${esc(title)}</h1><p>${esc(subtitle)}${currentCity ? ` (<strong>${esc(currentCity)}</strong>)` : ''}</p>` +
    `<form class="row" id="f"><input id="q" type="text" placeholder="${esc(placeholder)}" autocomplete="off"><button class="btn" type="submit">${esc(searchLabel)}</button></form>` +
    `<div id="status"></div><div id="res"></div>` +
    `<script>
const BASE = location.pathname.replace(/\\/$/, '');
const resEl = document.getElementById('res');
const statusEl = document.getElementById('status');
const qEl = document.getElementById('q');
async function runSearch() {
  const q = qEl.value.trim();
  if (!q) return;
  statusEl.textContent = '';
  const r = await fetch(BASE + '/search?q=' + encodeURIComponent(q));
  const d = await r.json();
  const list = d.results || [];
  if (!list.length) { resEl.innerHTML = '<p>' + ${JSON.stringify(emptyLabel)} + '</p>'; return; }
  resEl.innerHTML = '';
  list.forEach((it) => {
    const b = document.createElement('button');
    b.className = 'item';
    const meta = [it.admin1, it.country].filter(Boolean).join(', ');
    b.innerHTML = '<strong>' + it.name.replace(/</g, '&lt;') + '</strong>' + (meta ? '<small>' + meta.replace(/</g, '&lt;') + '</small>' : '');
    b.onclick = async () => {
      const sr = await fetch(BASE + '/select', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ city: it.name, lat: it.lat, lon: it.lon })
      });
      if (sr.ok) {
        statusEl.textContent = ${JSON.stringify(savedLabel)} + ' ' + it.name;
      }
    };
    resEl.appendChild(b);
  });
}
document.getElementById('f').onsubmit = (e) => { e.preventDefault(); runSearch(); };
qEl.focus();
</script></body></html>`;
}

module.exports = function createWeather({ log, readConfig, writeConfig, getJson = fetchJson, emit = () => {} } = {}) {
  let cached = null;
  let fetchedAt = 0;
  let timer = null;
  const sockets = new Set();
  let server = null;
  let secret = '';
  let url = '';
  let closeTimer = null;

  async function location() {
    const cfg = readConfig();
    if (cfg.weatherLoc && typeof cfg.weatherLoc.lat === 'number' && typeof cfg.weatherLoc.lon === 'number') {
      return cfg.weatherLoc;
    }
    const geo = await getJson('http://ip-api.com/json/?fields=status,city,lat,lon').catch(() => null);
    if (geo && geo.status === 'success' && typeof geo.lat === 'number' && typeof geo.lon === 'number') {
      const loc = { city: String(geo.city || '').slice(0, 48) || DEFAULT_LOC.city, lat: geo.lat, lon: geo.lon };
      cfg.weatherLoc = loc;
      writeConfig(cfg);
      return loc;
    }
    return DEFAULT_LOC;
  }

  async function refresh() {
    try {
      const loc = await location();
      const api = `https://api.open-meteo.com/v1/forecast?latitude=${encodeURIComponent(loc.lat)}&longitude=${encodeURIComponent(loc.lon)}&current=temperature_2m,apparent_temperature,relative_humidity_2m,wind_speed_10m,weather_code,is_day&hourly=temperature_2m,weather_code,is_day&daily=temperature_2m_max,temperature_2m_min,weather_code&forecast_days=2&timezone=auto`;
      const r = await getJson(api);
      if (r && r.current && typeof r.current.temperature_2m === 'number') {
        const curCode = Number(r.current.weather_code) || 0;
        const isDay = r.current.is_day !== 0;
        const curTime = String(r.current.time || '');
        const curDate = curTime.slice(0, 10);
        const curHour = Number(curTime.slice(11, 13)) || 0;
        const hCodes = r.hourly && Array.isArray(r.hourly.weather_code) ? r.hourly.weather_code : [];
        const hDay = r.hourly && Array.isArray(r.hourly.is_day) ? r.hourly.is_day : [];
        const slots = [];
        if (r.hourly && Array.isArray(r.hourly.time) && Array.isArray(r.hourly.temperature_2m)) {
          for (let i = 0; i < r.hourly.time.length && slots.length < 4; i++) {
            const t = String(r.hourly.time[i] || '');
            if (!t.startsWith(curDate)) continue;
            const hr = Number(t.slice(11, 13));
            if (hr > curHour && (hr - curHour) % 3 === 0) {
              const hc = i < hCodes.length ? Number(hCodes[i]) || 0 : curCode;
              const hd = i < hDay.length ? hDay[i] !== 0 : (hr >= 6 && hr < 20);
              slots.push({ time: t.slice(11, 16), tempC: Math.round(r.hourly.temperature_2m[i]), kind: wmoKind(hc, hd) });
            }
          }
          if (!slots.length) {
            for (let i = 0; i < r.hourly.time.length && slots.length < 3; i++) {
              const t = String(r.hourly.time[i] || '');
              const hr = Number(t.slice(11, 13));
              if (t > curTime && hr % 6 === 0) {
                const hc = i < hCodes.length ? Number(hCodes[i]) || 0 : curCode;
                const hd = i < hDay.length ? hDay[i] !== 0 : (hr >= 6 && hr < 20);
                slots.push({ time: t.slice(11, 16), tempC: Math.round(r.hourly.temperature_2m[i]), kind: wmoKind(hc, hd) });
              }
            }
          }
        }
        const daily = r.daily || {};
        const dMax = Array.isArray(daily.temperature_2m_max) ? daily.temperature_2m_max : [];
        const dMin = Array.isArray(daily.temperature_2m_min) ? daily.temperature_2m_min : [];
        const dCode = Array.isArray(daily.weather_code) ? daily.weather_code : [];
        cached = {
          available: true,
          tempC: Math.round(r.current.temperature_2m),
          feelsLikeC: Math.round(typeof r.current.apparent_temperature === 'number' ? r.current.apparent_temperature : r.current.temperature_2m),
          humidity: Math.round(Number(r.current.relative_humidity_2m) || 0),
          windKmh: Math.round(Number(r.current.wind_speed_10m) || 0),
          code: curCode,
          isDay,
          kind: wmoKind(curCode, isDay),
          conditionKey: wmoText(curCode),
          city: loc.city,
          slots,
          todayMin: dMin.length > 0 ? Math.round(dMin[0]) : null,
          todayMax: dMax.length > 0 ? Math.round(dMax[0]) : null,
          tomorrowMin: dMin.length > 1 ? Math.round(dMin[1]) : null,
          tomorrowMax: dMax.length > 1 ? Math.round(dMax[1]) : null,
          tomorrowCondKey: dCode.length > 1 ? wmoText(Number(dCode[1]) || 0) : '',
          tomorrowKind: dCode.length > 1 ? wmoKind(Number(dCode[1]) || 0, true) : 'cloud'
        };
        fetchedAt = Date.now();
        return withTr(cached);
      }
    } catch (e) {
      log('weather:', e.message);
    }
    return cached ? withTr(cached) : { available: false };
  }

  function withTr(st) {
    if (!st || !st.available) return { available: false };
    return Object.assign({}, st, {
      condition: tr(st.conditionKey || 'Cloudy'),
      tomorrowCond: st.tomorrowCondKey ? tr(st.tomorrowCondKey) : ''
    });
  }

  async function state() {
    if (!cached || Date.now() - fetchedAt > TTL_MS) {
      if (!process.env.HOMEPLUS_NO_NET) await refresh();
    }
    return withTr(cached);
  }

  async function searchCity(query) {
    const q = String(query || '').trim();
    if (!q) return [];
    const l = encodeURIComponent(tag() || 'en');
    const r = await getJson(`https://geocoding-api.open-meteo.com/v1/search?name=${encodeURIComponent(q)}&count=8&language=${l}&format=json`);
    return ((r && r.results) || []).map((x) => ({
      name: String(x.name || '').slice(0, 48),
      admin1: String(x.admin1 || '').slice(0, 48),
      country: String(x.country || '').slice(0, 48),
      lat: Number(x.latitude),
      lon: Number(x.longitude)
    })).filter((x) => x.name && isFinite(x.lat) && isFinite(x.lon));
  }

  async function setLocation({ city, lat, lon }) {
    const cleanCity = String(city || '').trim().slice(0, 48);
    const nLat = Number(lat), nLon = Number(lon);
    if (!cleanCity || !isFinite(nLat) || !isFinite(nLon)) throw new Error('Invalid location');
    const cfg = readConfig();
    cfg.weatherLoc = { city: cleanCity, lat: nLat, lon: nLon };
    writeConfig(cfg);
    fetchedAt = 0;
    const next = await refresh();
    emit('weather');
    return next;
  }

  function closeLocation() {
    clearTimeout(closeTimer);
    if (server) {
      server.close();
      for (const s of sockets) s.destroy();
      sockets.clear();
      log('weather location page closed');
    }
    server = null;
    secret = url = '';
  }

  function readBody(req) {
    return new Promise((resolve, reject) => {
      let buf = '';
      req.setEncoding('utf8');
      req.on('data', (c) => { if (buf.length < 16384) buf += c; });
      req.on('end', () => { try { resolve(JSON.parse(buf || '{}')); } catch (e) { reject(e); } });
      req.on('error', reject);
    });
  }

  async function handle(req, res) {
    const rawUrl = String(req.url || '');
    const qIdx = rawUrl.indexOf('?');
    const pathname = qIdx < 0 ? rawUrl : rawUrl.slice(0, qIdx);
    const parts = pathname.split('/').filter(Boolean);
    const got = Buffer.from(parts[0] || ''), want = Buffer.from(secret);
    if (!secret || got.length !== want.length || !crypto.timingSafeEqual(got, want)) {
      res.writeHead(404);
      return res.end('Not found');
    }
    const sub = '/' + parts.slice(1).join('/');
    if (sub === '/' && req.method === 'GET') {
      const loc = await location();
      res.writeHead(200, { 'Content-Type': 'text/html; charset=utf-8', 'Cache-Control': 'no-store' });
      return res.end(locationPageHtml({
        title: tr('Weather Location'),
        subtitle: tr('Search and pick your city or town.'),
        currentCity: loc.city,
        placeholder: tr('Enter city name…'),
        searchLabel: tr('Search'),
        emptyLabel: tr('No matching cities found.'),
        savedLabel: tr('Updated to:')
      }));
    }
    if (sub === '/search' && req.method === 'GET') {
      const m = /[?&]q=([^&]+)/.exec(rawUrl);
      const q = m ? decodeURIComponent(m[1].replace(/\+/g, ' ')) : '';
      const results = await searchCity(q);
      res.writeHead(200, { 'Content-Type': 'application/json', 'Cache-Control': 'no-store' });
      return res.end(JSON.stringify({ results }));
    }
    if (sub === '/select' && req.method === 'POST') {
      const b = await readBody(req);
      const st = await setLocation(b);
      res.writeHead(200, { 'Content-Type': 'application/json', 'Cache-Control': 'no-store' });
      return res.end(JSON.stringify(st));
    }
    res.writeHead(404);
    res.end('Not found');
  }

  async function openLocation() {
    closeLocation();
    const host = lanAddress();
    if (!host) throw new Error(tr('Connect the TV to your Wi-Fi or Ethernet first'));
    secret = crypto.randomBytes(12).toString('hex');
    server = http.createServer((req, res) => {
      handle(req, res).catch((e) => {
        log('weather server error:', e.message);
        if (!res.headersSent) { res.writeHead(500); res.end('Error'); }
      });
    });
    server.on('connection', (s) => { sockets.add(s); s.on('close', () => sockets.delete(s)); });
    await new Promise((resolve, reject) => {
      server.once('error', reject);
      server.listen(0, host, resolve);
    });
    url = `http://${host}:${server.address().port}/${secret}`;
    clearTimeout(closeTimer);
    closeTimer = setTimeout(closeLocation, LIFETIME_MS);
    if (closeTimer.unref) closeTimer.unref();
    const loc = await location();
    log('weather location page opened at', url);
    return { open: true, url, city: loc.city };
  }

  function qrPng() {
    if (!url) return null;
    return qr.png(url);
  }

  function start() {
    if (process.env.HOMEPLUS_NO_NET) return;
    const t0 = setTimeout(() => { refresh().catch(() => {}); }, 4000);
    if (t0.unref) t0.unref();
    timer = setInterval(() => { refresh().catch(() => {}); }, TTL_MS);
    if (timer.unref) timer.unref();
  }

  function stop() {
    if (timer) clearInterval(timer);
    timer = null;
    closeLocation();
  }

  return {
    start, stop, refresh, state, searchCity, setLocation,
    openLocation, closeLocation, qrPng,
    locationStatus: () => ({ open: !!server, url })
  };
};

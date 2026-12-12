/* Lightweight weather fetcher for the Home+ top bar widget.
 * Uses Open-Meteo (no API key required) + GeoIP location cached in config.json. */
'use strict';

const https = require('https');
const http = require('http');
const { requestOptions } = require('./net');

const DEFAULT_LOC = { city: 'Kyiv', lat: 50.4501, lon: 30.5234 };
const TTL_MS = 30 * 60 * 1000;

function fetchJson(url) {
  return new Promise((resolve) => {
    const mod = url.startsWith('https:') ? https : http;
    let done = false;
    const finish = (v) => { if (!done) { done = true; resolve(v); } };
    const req = mod.request(requestOptions(url, { method: 'GET', timeout: 5000 }), (res) => {
      if (res.statusCode !== 200) { res.resume(); return finish(null); }
      let buf = '';
      res.setEncoding('utf8');
      res.on('data', (c) => { if (buf.length < 32768) buf += c; });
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

module.exports = function createWeather({ log, readConfig, writeConfig, getJson = fetchJson } = {}) {
  let cached = null;
  let fetchedAt = 0;
  let timer = null;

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
      const url = `https://api.open-meteo.com/v1/forecast?latitude=${encodeURIComponent(loc.lat)}&longitude=${encodeURIComponent(loc.lon)}&current=temperature_2m,weather_code,is_day&timezone=auto`;
      const r = await getJson(url);
      if (r && r.current && typeof r.current.temperature_2m === 'number') {
        cached = {
          available: true,
          tempC: Math.round(r.current.temperature_2m),
          code: Number(r.current.weather_code) || 0,
          isDay: r.current.is_day !== 0,
          kind: wmoKind(Number(r.current.weather_code) || 0, r.current.is_day !== 0),
          city: loc.city
        };
        fetchedAt = Date.now();
        return cached;
      }
    } catch (e) {
      log('weather:', e.message);
    }
    return cached || { available: false };
  }

  async function state() {
    if (!cached || Date.now() - fetchedAt > TTL_MS) {
      if (!process.env.HOMEPLUS_NO_NET) await refresh();
    }
    return cached || { available: false };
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
  }

  return { start, stop, refresh, state };
};

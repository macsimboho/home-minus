/* Keeps the TV clock accurate after power outages when webOS NTP/auto-time cannot run.
 * Reads the HTTP Date header from a lightweight connectivity endpoint and calls
 * luna://com.palm.systemservice/time/setSystemTime when drift exceeds 15 seconds. */
'use strict';

const https = require('https');
const http = require('http');
const { requestOptions } = require('./net');

const PROBES = [
  'https://clients3.google.com/generate_204',
  'http://connectivitycheck.gstatic.com/generate_204',
  'https://www.cloudflare.com/cdn-cgi/trace'
];

function fetchDateEpoch(url) {
  return new Promise((resolve) => {
    const mod = url.startsWith('https:') ? https : http;
    let done = false;
    const finish = (v) => { if (!done) { done = true; resolve(v); } };
    const req = mod.request(requestOptions(url, { method: 'HEAD', timeout: 4000 }), (res) => {
      res.resume();
      const raw = res.headers && res.headers.date;
      const ms = raw ? Date.parse(raw) : NaN;
      if (isFinite(ms) && ms > 1700000000000) return finish(Math.floor(ms / 1000));
      finish(0);
    });
    req.on('timeout', () => { req.destroy(); finish(0); });
    req.on('error', () => finish(0));
    req.end();
  });
}

module.exports = function createTimeSync({ luna, log, getEpoch = fetchDateEpoch } = {}) {
  let lastSyncAt = 0;
  let lastResult = { ok: false, drift: 0, synced: false };
  const timers = [];

  async function syncNow(force) {
    let netSec = 0;
    for (let i = 0; i < PROBES.length && !netSec; i++) {
      netSec = await getEpoch(PROBES[i]).catch(() => 0);
    }
    if (!netSec) {
      lastResult = { ok: false, drift: 0, synced: false };
      return lastResult;
    }
    const localSec = Math.floor(Date.now() / 1000);
    const drift = netSec - localSec;
    if (!force && Math.abs(drift) <= 15) {
      lastSyncAt = Date.now();
      lastResult = { ok: true, drift, synced: false };
      return lastResult;
    }
    const r = await luna('luna://com.palm.systemservice/time/setSystemTime', { utc: netSec }).catch((e) => ({ returnValue: false, errorText: e.message }));
    const synced = !!(r && r.returnValue !== false);
    if (synced) {
      lastSyncAt = Date.now();
      log('time: synced from network, drift was', drift, 'sec');
    } else {
      log('time: setSystemTime failed:', r && r.errorText ? r.errorText : JSON.stringify(r));
    }
    lastResult = { ok: synced, drift, synced };
    return lastResult;
  }

  function start() {
    if (process.env.HOMEPLUS_NO_NET) return;
    // Try shortly after boot, then a couple retries while Wi-Fi associates, then every 6 hours.
    [3000, 15000, 45000].forEach((ms) => {
      const t = setTimeout(() => {
        if (!lastSyncAt) syncNow(false).catch(() => {});
      }, ms);
      if (t.unref) t.unref();
      timers.push(t);
    });
    const iv = setInterval(() => { syncNow(false).catch(() => {}); }, 6 * 60 * 60 * 1000);
    if (iv.unref) iv.unref();
    timers.push(iv);
  }

  function stop() {
    while (timers.length) clearTimeout(timers.pop());
  }

  return { start, stop, syncNow, state: () => Object.assign({ lastSyncAt }, lastResult) };
};

/* Keeps the TV clock accurate after power outages when webOS NTP/auto-time cannot run.
 * Probes raw internet connectivity (8.8.8.8 TCP, no DNS/TLS needed), reads the HTTP Date
 * header (HTTP first so stale clocks do not fail TLS cert validation), calls
 * luna://com.palm.systemservice/time/setSystemTime when drift exceeds 15s, and verifies
 * that the local clock actually updated; keeps retrying if offline or drift persists. */
'use strict';

const net = require('net');
const http = require('http');
const https = require('https');
const { requestOptions } = require('./net');

const PROBES = [
  'http://1.1.1.1/cdn-cgi/trace',
  'http://connectivitycheck.gstatic.com/generate_204',
  'http://clients3.google.com/generate_204',
  'https://clients3.google.com/generate_204',
  'https://www.cloudflare.com/cdn-cgi/trace'
];

function tcpReachable(host, port, timeoutMs = 2500) {
  return new Promise((resolve) => {
    let done = false;
    const finish = (v) => { if (!done) { done = true; resolve(v); } };
    let sock;
    try {
      sock = net.createConnection({ host, port });
    } catch (e) {
      return finish(false);
    }
    sock.setTimeout(timeoutMs);
    sock.on('connect', () => { sock.destroy(); finish(true); });
    sock.on('timeout', () => { sock.destroy(); finish(false); });
    sock.on('error', () => { try { sock.destroy(); } catch (e) {} finish(false); });
  });
}

async function probeInternet() {
  if (await tcpReachable('8.8.8.8', 443, 2500)) return true;
  if (await tcpReachable('8.8.8.8', 53, 2500)) return true;
  if (await tcpReachable('1.1.1.1', 80, 2500)) return true;
  return false;
}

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

module.exports = function createTimeSync({
  luna, log,
  getEpoch,
  checkNet,
  now = () => Date.now(),
  settleMs = 400
} = {}) {
  const fetchEpoch = getEpoch || fetchDateEpoch;
  const hasNet = checkNet || (getEpoch ? async () => true : probeInternet);
  let lastSyncAt = 0;
  let lastCheckAt = 0;
  let verified = false;
  let running = false;
  let retryTimer = null;
  let periodicTimer = null;
  let stopped = false;
  let attempts = 0;
  let lastResult = { ok: false, drift: 0, synced: false, verified: false, online: false };

  async function syncNow(force) {
    if (running) return lastResult;
    running = true;
    try {
      lastCheckAt = now();
      const online = await hasNet().catch(() => false);
      if (!online) {
        verified = false;
        lastResult = { ok: false, drift: 0, synced: false, verified: false, online: false };
        return lastResult;
      }
      let netSec = 0;
      for (let i = 0; i < PROBES.length && !netSec; i++) {
        netSec = await fetchEpoch(PROBES[i]).catch(() => 0);
      }
      if (!netSec) {
        verified = false;
        lastResult = { ok: false, drift: 0, synced: false, verified: false, online: true };
        return lastResult;
      }
      const localSec = Math.floor(now() / 1000);
      const drift = netSec - localSec;
      if (!force && Math.abs(drift) <= 15) {
        verified = true;
        lastSyncAt = now();
        lastResult = { ok: true, drift, synced: false, verified: true, online: true };
        return lastResult;
      }
      const r = await luna('luna://com.palm.systemservice/time/setSystemTime', { utc: netSec })
        .catch((e) => ({ returnValue: false, errorText: e.message }));
      const synced = !!(r && r.returnValue !== false);
      if (!synced) {
        verified = false;
        log('time: setSystemTime failed:', r && r.errorText ? r.errorText : JSON.stringify(r));
        lastResult = { ok: false, drift, synced: false, verified: false, online: true };
        return lastResult;
      }
      if (settleMs > 0) await new Promise((res) => setTimeout(res, settleMs));
      const afterDrift = Math.abs(netSec - Math.floor(now() / 1000));
      verified = afterDrift <= 15;
      if (verified) {
        lastSyncAt = now();
        log('time: synced and verified from network, drift was', drift, 'sec');
      } else {
        log('time: clock still off after setSystemTime (drift', afterDrift, 'sec), will retry');
      }
      lastResult = { ok: true, drift, synced: true, verified, online: true };
      return lastResult;
    } finally {
      running = false;
    }
  }

  function scheduleNext() {
    if (stopped) return;
    if (retryTimer) { clearTimeout(retryTimer); retryTimer = null; }
    if (verified) return;
    const delay = attempts < 16 ? 15000 : 120000;
    retryTimer = setTimeout(async () => {
      retryTimer = null;
      if (stopped || verified) return;
      attempts++;
      await syncNow(false).catch(() => {});
      scheduleNext();
    }, delay);
    if (retryTimer.unref) retryTimer.unref();
  }

  function nudge() {
    if (stopped || process.env.HOMEPLUS_NO_NET) return;
    if (verified && now() - lastCheckAt < 60000) return;
    syncNow(false).then((r) => {
      if (!r || !r.verified) scheduleNext();
    }).catch(() => scheduleNext());
  }

  function start() {
    if (process.env.HOMEPLUS_NO_NET) return;
    stopped = false;
    attempts = 0;
    retryTimer = setTimeout(async () => {
      retryTimer = null;
      if (stopped) return;
      attempts++;
      await syncNow(false).catch(() => {});
      scheduleNext();
    }, 3000);
    if (retryTimer.unref) retryTimer.unref();

    // Periodic check every 15 minutes: confirms 8.8.8.8 reachability & catches clock drift/resets.
    periodicTimer = setInterval(async () => {
      if (stopped) return;
      const r = await syncNow(false).catch(() => null);
      if (!r || !r.verified) scheduleNext();
    }, 15 * 60 * 1000);
    if (periodicTimer.unref) periodicTimer.unref();
  }

  function stop() {
    stopped = true;
    if (retryTimer) { clearTimeout(retryTimer); retryTimer = null; }
    if (periodicTimer) { clearInterval(periodicTimer); periodicTimer = null; }
  }

  return {
    start, stop, syncNow, nudge,
    state: () => Object.assign({ lastSyncAt, verified }, lastResult)
  };
};

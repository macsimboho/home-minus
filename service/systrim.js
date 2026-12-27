/* Root-only safe system debloat, background AirPlay/EPG/IoT control, and dm_eswap VM tuning for Home+. */
'use strict';

const { execFile } = require('child_process');
const fs = require('fs');

const HEAVY_WEB_APPS = [
  'youtube.leanback.v4',
  'org.jellyfin.webos',
  'com.webos.app.browser',
  'com.webos.app.chromium'
];
const LOW_RAM_KB = 160 * 1024; /* 160 MB */
const LOW_RAM_INTERVAL_MS = 45000;
const LOW_RAM_COOLDOWN_MS = 90000;

function readMemAvailableKb() {
  try {
    const raw = fs.readFileSync('/proc/meminfo', 'utf8');
    const m = /^MemAvailable:\s+(\d+)/m.exec(raw);
    return m ? Number(m[1]) : -1;
  } catch (e) {
    return -1;
  }
}

// Non-essential LG daemons safe to stop on rooted webOS without altering read-only rootfs.
// Note: remotediag/uploadd/rdxd/crashreportd are already exited after boot on webOS 6, and zram0
// is intentionally NOT enabled because LG's dm_eswap (zacc) + memchute (352 MB CMA) manage swap.
const SAFE_TRIM_UNITS = [
  'preload-manager.service',
  'nudge.service',
  'user-context-manager.service',
  'rec-listmgr.service',
  'rec-info-adapter.service',
  'remotelogger.service',
  'crashd.service',
  'contentminer.service'
];

const EPG_UNITS = ['lgchannelurl.service', 'iepg.service'];
const AIRPLAY_UNITS = ['airplay-adaptor.service'];
const IOT_UNITS = ['iot-client.service'];

function runBin(bin, args, timeoutMs) {
  return new Promise((resolve) => {
    execFile(bin, args, { timeout: timeoutMs || 5000 }, (err, stdout, stderr) => {
      resolve({ ok: !err, code: err ? err.code : 0, stdout: String(stdout || ''), stderr: String(stderr || '') });
    });
  });
}

module.exports = function createSysTrim({
  luna,
  log,
  readConfig,
  isRoot = () => typeof process.getuid === 'function' && process.getuid() === 0,
  foreground = () => '',
  exec = runBin,
  memAvailableKb = readMemAvailableKb,
  now = Date.now
} = {}) {
  let busy = false;
  let lastLowRamAt = 0;

  async function stopUnits(units) {
    if (!units.length) return;
    await exec('systemctl', ['stop'].concat(units), 8000);
  }

  async function startUnits(units) {
    if (!units.length) return;
    await exec('systemctl', ['start'].concat(units), 8000);
  }

  async function applyVmTuning(enable) {
    const args = enable
      ? ['-w', 'vm.swappiness=35', 'vm.vfs_cache_pressure=150', 'vm.page-cluster=0']
      : ['-w', 'vm.swappiness=100', 'vm.vfs_cache_pressure=100', 'vm.page-cluster=3'];
    await exec('sysctl', args, 3000);
  }

  async function checkLowRam() {
    if (!isRoot() || !luna) return { checked: false, closed: [] };
    const p = (readConfig && readConfig().prefs) || {};
    if (p.trimSystem === false) return { checked: false, closed: [] };
    const avail = memAvailableKb();
    if (!(avail > 0) || avail >= LOW_RAM_KB) return { checked: true, availKb: avail, closed: [] };
    const ts = now();
    if (lastLowRamAt && ts - lastLowRamAt < LOW_RAM_COOLDOWN_MS) return { checked: true, availKb: avail, closed: [] };
    lastLowRamAt = ts;
    const fg = foreground();
    const closed = [];
    const r = await luna('luna://com.webos.applicationManager/running', {}).catch(() => null);
    const running = r && Array.isArray(r.running) ? r.running : [];
    for (let i = 0; i < running.length; i++) {
      const id = running[i] && running[i].id;
      if (!id || id === fg || HEAVY_WEB_APPS.indexOf(id) < 0) continue;
      await luna('luna://com.webos.applicationManager/closeByAppId', { id }).catch(() => null);
      closed.push(id);
      log('systrim: low RAM (' + Math.round(avail / 1024) + ' MB) -> closed background ' + id);
    }
    return { checked: true, availKb: avail, closed };
  }

  async function disableAirplay() {
    if (foreground() === 'airplay') return;
    await stopUnits(AIRPLAY_UNITS);
    if (luna) await luna('luna://airplay.service/exit', {}).catch(() => null);
    await exec('killall', ['-KILL', 'airplay', 'homekit'], 3000);
    if (luna) {
      await luna('luna://com.webos.applicationManager/closeByAppId', { id: 'airplay' }).catch(() => null);
      const r = await luna('luna://com.webos.applicationManager/running', {}).catch(() => null);
      const ap = (r && Array.isArray(r.running) ? r.running : []).find((a) => a && a.id === 'airplay');
      const pid = ap && Number(ap.webprocessid || ap.processid);
      if (pid > 1) await exec('kill', ['-KILL', String(pid)], 3000);
    }
  }

  async function disableIot() {
    await stopUnits(IOT_UNITS);
    await exec('pkill', ['-TERM', '-f', 'com.webos.service.homeconnect'], 3000);
  }

  async function applyAll(changed) {
    if (!isRoot()) return { applied: false, reason: 'not-root' };
    if (busy && !changed) return { applied: false, reason: 'busy' };
    busy = true;
    try {
      const p = (readConfig && readConfig().prefs) || {};
      const trimSystem = p.trimSystem !== false; // Option 1 ON by default
      const bgAirplay = !!p.bgAirplay;         // Option 3 AirPlay OFF by default
      const bgEpg = p.bgEpg !== false;           // Option 3 EPG ON by default
      const bgIot = p.bgIot !== false;           // Option 3 ThinQ IoT ON by default

      if (changed) {
        if (typeof changed.trimSystem === 'boolean') {
          if (changed.trimSystem) {
            await stopUnits(SAFE_TRIM_UNITS);
            await applyVmTuning(true);
            log('systrim: enabled system trim + VM tuning');
          } else {
            await applyVmTuning(false);
            await startUnits(SAFE_TRIM_UNITS.slice().reverse());
            log('systrim: restored stock services + default VM tuning');
          }
        }
        if (typeof changed.bgAirplay === 'boolean') {
          if (changed.bgAirplay) {
            await startUnits(AIRPLAY_UNITS);
            log('systrim: started background AirPlay');
          } else {
            await disableAirplay();
            log('systrim: stopped background AirPlay');
          }
        }
        if (typeof changed.bgEpg === 'boolean') {
          if (changed.bgEpg) {
            await startUnits(EPG_UNITS.slice().reverse());
            log('systrim: started Live TV EPG');
          } else {
            await stopUnits(EPG_UNITS);
            log('systrim: stopped Live TV EPG');
          }
        }
        if (typeof changed.bgIot === 'boolean') {
          if (changed.bgIot) {
            await startUnits(IOT_UNITS);
            log('systrim: started ThinQ IoT');
          } else {
            await disableIot();
            log('systrim: stopped ThinQ IoT');
          }
        }
      } else {
        if (trimSystem) {
          await stopUnits(SAFE_TRIM_UNITS);
          await applyVmTuning(true);
        }
        if (!bgAirplay) await disableAirplay();
        if (!bgEpg) await stopUnits(EPG_UNITS);
        if (!bgIot) await disableIot();
        log('systrim: boot check', JSON.stringify({ trimSystem, bgAirplay, bgEpg, bgIot }));
      }
      return { applied: true, trimSystem, bgAirplay, bgEpg, bgIot };
    } catch (e) {
      log('systrim error:', e.message);
      return { applied: false, reason: 'error' };
    } finally {
      busy = false;
    }
  }

  let timer = null;
  let ramTimer = null;
  function start() {
    if (timer || !isRoot()) return;
    timer = setTimeout(() => { applyAll(null).catch(() => {}); }, 3500);
    if (timer.unref) timer.unref();
    ramTimer = setInterval(() => { checkLowRam().catch(() => {}); }, LOW_RAM_INTERVAL_MS);
    if (ramTimer.unref) ramTimer.unref();
  }

  function onPrefChange(b) {
    return applyAll(b);
  }

  return { start, applyAll, onPrefChange, checkLowRam, SAFE_TRIM_UNITS, EPG_UNITS, AIRPLAY_UNITS, IOT_UNITS, HEAVY_WEB_APPS };
};

/* Keeps LG Input Hook injected into /usr/sbin/lginput2 after a crash or respawn.
 * org.webosbrew.inputhook.service only injects once at module load (guarded by /tmp/inputhook)
 * and its /start method is a no-op. If lginput2 restarts later with a new PID, Settings/Input
 * keys bypass keybinds.json and open LG's native menus instead. This lightweight watchdog checks
 * /proc/<pid>/maps and surgically re-injects ONLY into an unhooked lginput2 process.
 */
'use strict';

const fs = require('fs');
const path = require('path');
const { execFile } = require('child_process');

const DEFAULT_HOOK_DIR = '/media/developer/apps/usr/palm/services/org.webosbrew.inputhook.service/inputhook';
const DEFAULT_LOG_FILE = '/tmp/ezinject-lginput2.log';
const INITIAL_DELAY_MS = 10000;
const INTERVAL_MS = 30000;
const COOLDOWN_MS = 60000;
const HOOK_PATTERN = /libphp\.so|lginput-hook|inputhook/i;

function findLgInputPids(procDir) {
  let entries;
  try {
    entries = fs.readdirSync(procDir);
  } catch (e) {
    return [];
  }
  const pids = [];
  for (let i = 0; i < entries.length; i++) {
    const name = entries[i];
    if (!/^\d+$/.test(name)) continue;
    try {
      const comm = fs.readFileSync(path.join(procDir, name, 'comm'), 'utf8').trim();
      if (comm === 'lginput2') pids.push(name);
    } catch (e) {
      /* process exited or unreadable */
    }
  }
  return pids;
}

function isHooked(procDir, pid) {
  try {
    const maps = fs.readFileSync(path.join(procDir, String(pid), 'maps'), 'utf8');
    return HOOK_PATTERN.test(maps);
  } catch (e) {
    return null; /* unreadable or exited */
  }
}

module.exports = function createInputHookGuard(opts) {
  const options = opts || {};
  const log = options.log || (() => {});
  const isRoot = options.isRoot || (() => false);
  const hookDir = options.hookDir || DEFAULT_HOOK_DIR;
  const procDir = options.procDir || '/proc';
  const logFile = options.logFile || DEFAULT_LOG_FILE;
  const now = options.now || Date.now;
  const initialDelayMs = typeof options.initialDelayMs === 'number' ? options.initialDelayMs : INITIAL_DELAY_MS;
  const intervalMs = typeof options.intervalMs === 'number' ? options.intervalMs : INTERVAL_MS;
  const cooldownMs = typeof options.cooldownMs === 'number' ? options.cooldownMs : COOLDOWN_MS;
  const injectFn = options.inject || defaultInject;

  let timer = null;
  let soonTimer = null;
  let stopped = false;
  let busy = false;
  const lastAttemptByPid = {};

  function hookFilesPresent() {
    const ezinject = path.join(hookDir, 'ezinject');
    const libphp = path.join(hookDir, 'libphp.so');
    const script = path.join(hookDir, 'lginput-hook.php');
    try {
      return fs.existsSync(ezinject) && fs.existsSync(libphp) && fs.existsSync(script);
    } catch (e) {
      return false;
    }
  }

  function defaultInject(pid, done) {
    const ezinject = path.join(hookDir, 'ezinject');
    const libphp = path.join(hookDir, 'libphp.so');
    const script = path.join(hookDir, 'lginput-hook.php');
    let outFd = null;
    try {
      outFd = fs.openSync(logFile, 'w');
    } catch (e) {
      /* continue without log file */
    }
    const childOpts = { timeout: 15000 };
    if (outFd !== null) childOpts.stdio = ['ignore', outFd, outFd];
    let finished = false;
    const finish = (err) => {
      if (finished) return;
      finished = true;
      if (outFd !== null) {
        try { fs.closeSync(outFd); } catch (e) { /* already closed */ }
      }
      done(err);
    };
    try {
      const child = execFile(ezinject, [String(pid), libphp, script, 'lginput2'], childOpts, (err) => {
        finish(err || null);
      });
      if (child && child.on) child.on('error', finish);
    } catch (e) {
      finish(e);
    }
  }

  function checkOnce(done) {
    const finish = typeof done === 'function' ? done : () => {};
    if (stopped || busy || !isRoot() || !hookFilesPresent()) return finish(false);
    const pids = findLgInputPids(procDir);
    if (!pids.length) return finish(false);
    const ts = now();
    let targetPid = null;
    for (let i = 0; i < pids.length; i++) {
      const pid = pids[i];
      const hooked = isHooked(procDir, pid);
      if (hooked === false) {
        const last = lastAttemptByPid[pid] || 0;
        if (last && ts - last < cooldownMs) continue;
        targetPid = pid;
        break;
      }
    }
    if (!targetPid) return finish(false);

    busy = true;
    lastAttemptByPid[targetPid] = ts;
    log('inputhook-guard: lginput2 (pid ' + targetPid + ') missing hook; re-injecting');
    injectFn(targetPid, (err) => {
      busy = false;
      if (err) {
        log('inputhook-guard: re-inject failed for pid ' + targetPid + ':', err.message || String(err));
        return finish(false);
      }
      const verified = isHooked(procDir, targetPid);
      log('inputhook-guard: lginput2 (pid ' + targetPid + ') re-injected (hooked=' + verified + ')');
      finish(verified === true);
    });
  }

  function scheduleSoon(ms) {
    if (stopped || !isRoot()) return;
    if (soonTimer) clearTimeout(soonTimer);
    soonTimer = setTimeout(() => {
      soonTimer = null;
      checkOnce();
    }, typeof ms === 'number' ? ms : 500);
    if (soonTimer.unref) soonTimer.unref();
  }

  function start() {
    if (stopped || timer || !isRoot()) return;
    scheduleSoon(initialDelayMs);
    timer = setInterval(() => {
      checkOnce();
    }, intervalMs);
    if (timer.unref) timer.unref();
  }

  function stop() {
    stopped = true;
    if (timer) { clearInterval(timer); timer = null; }
    if (soonTimer) { clearTimeout(soonTimer); soonTimer = null; }
  }

  return {
    start,
    stop,
    checkOnce,
    scheduleSoon
  };
};

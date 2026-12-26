/* Controls the optional persistent diagnostic daemon (/media/developer/diag/diag_daemon.sh).
 * Off by default to avoid continuous eMMC writes; toggled from Settings -> System & Memory.
 */
'use strict';

const fs = require('fs');
const { spawn } = require('child_process');

const DEFAULT_SCRIPT = '/media/developer/diag/diag_daemon.sh';
const DEFAULT_INITD = '/var/lib/webosbrew/init.d/90-diag-daemon';
const DEFAULT_PIDFILE = '/media/developer/diag/logs/daemon.pid';
const INITD_CONTENT = '#!/bin/sh\n# Autostart script for the lightweight persistent diagnostic daemon.\nif [ -x ' + DEFAULT_SCRIPT + ' ]; then\n  ' + DEFAULT_SCRIPT + ' >/dev/null 2>&1 &\nfi\n';

module.exports = function createDiagControl(opts) {
  const options = opts || {};
  const log = options.log || (() => {});
  const readConfig = options.readConfig || (() => ({}));
  const isRoot = options.isRoot || (() => typeof process.getuid === 'function' && process.getuid() === 0);
  const scriptPath = options.scriptPath || DEFAULT_SCRIPT;
  const initdPath = options.initdPath || DEFAULT_INITD;
  const pidFile = options.pidFile || DEFAULT_PIDFILE;
  const killFn = options.kill || ((pid, sig) => process.kill(pid, sig));
  const spawnFn = options.spawn || ((cmd, args) => {
    const child = spawn(cmd, args, { detached: true, stdio: 'ignore' });
    if (child && child.unref) child.unref();
    return child;
  });

  function isEnabled() {
    const p = (readConfig() && readConfig().prefs) || {};
    return p.diagLogging === true;
  }

  function stopDaemon() {
    try {
      if (fs.existsSync(initdPath)) fs.unlinkSync(initdPath);
    } catch (e) { /* already removed */ }
    let stoppedPid = 0;
    try {
      const raw = fs.readFileSync(pidFile, 'utf8').trim();
      const pid = Number(raw);
      if (pid > 1) {
        try {
          killFn(pid, 'SIGTERM');
          stoppedPid = pid;
        } catch (e) { /* already exited */ }
      }
      fs.unlinkSync(pidFile);
    } catch (e) { /* no pid file */ }
    return stoppedPid;
  }

  function startDaemon() {
    if (!fs.existsSync(scriptPath)) {
      return { applied: false, reason: 'missing-script' };
    }
    try {
      fs.writeFileSync(initdPath, INITD_CONTENT);
      fs.chmodSync(initdPath, 0o755);
    } catch (e) {
      log('diag: failed to write init.d script:', e.message || String(e));
    }
    try {
      spawnFn('/bin/sh', [scriptPath]);
    } catch (e) {
      log('diag: failed to start daemon:', e.message || String(e));
      return { applied: false, reason: 'spawn-failed' };
    }
    return { applied: true, enabled: true };
  }

  function apply(enabled) {
    if (!isRoot()) return { applied: false, reason: 'not-root' };
    if (enabled) {
      const r = startDaemon();
      if (r.applied) log('diag: enabled diagnostic logging daemon');
      return r;
    }
    const pid = stopDaemon();
    if (pid) log('diag: stopped diagnostic logging daemon (pid ' + pid + ')');
    return { applied: true, enabled: false, stoppedPid: pid };
  }

  function start() {
    if (!isRoot()) return;
    if (isEnabled()) startDaemon();
    else stopDaemon();
  }

  return {
    start,
    apply,
    isEnabled
  };
};

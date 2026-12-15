/* Safely closes the hidden stock LG Home process (`com.webos.app.home`) to reclaim ~90-130 MB of RAM+Swap
 * ONLY when Home+ is confirmed active as the chosen Home app, currently healthy and running,
 * and stock Home is not in the foreground. Never modifies or removes stock files on disk so
 * Home Chooser and webOS fallback remain 100% intact. */
'use strict';

const fs = require('fs');

const HOMEPLUS_ID = 'com.github.macsimboho.homemax';
const STOCK_HOME_ID = 'com.webos.app.home';
const HOMECHOOSER_CHOICE = process.env.HOMEPLUS_HOMECHOOSER_CHOICE || '/var/lib/webosbrew/homechooser/home';
const DEFAULT_MOUNTINFO = process.env.HOMEPLUS_MOUNTINFO || '/proc/self/mountinfo';

function defaultCmdline(pid) {
  try {
    return fs.readFileSync(`/proc/${pid}/cmdline`, 'utf8').replace(/\0/g, ' ').trim();
  } catch (e) {
    return '';
  }
}

function defaultHomeGateMounted(mountInfoFile = DEFAULT_MOUNTINFO) {
  try {
    const lines = fs.readFileSync(mountInfoFile, 'utf8').split('\n');
    return lines.some((l) => l.includes('/usr/bin/com.webos.app.home') &&
      (l.includes('homechooser') || l.includes('home-gate')));
  } catch (e) {
    return false;
  }
}

module.exports = function createHomeSuppress({
  luna,
  log,
  readConfig,
  isRoot,
  homeChooser,
  foreground = () => '',
  killPid = (pid, sig) => process.kill(pid, sig),
  readChoice = () => { try { return fs.readFileSync(HOMECHOOSER_CHOICE, 'utf8').trim(); } catch (e) { return ''; } },
  readCmdline = defaultCmdline,
  homeGateMounted = defaultHomeGateMounted,
  checkMs = 60000
} = {}) {
  let timer = null;
  let lastKillAt = 0;
  let lastKilledPid = 0;
  let respawnCount = 0;
  let samLocked = false;

  function enabled() {
    const p = (readConfig().prefs) || {};
    return p.suppressStockHome !== false;
  }

  function homeOwned() {
    if (!isRoot()) return false;
    if (homeChooser && (homeChooser.active ? homeChooser.active() : homeChooser.installed())) {
      return readChoice() === HOMEPLUS_ID;
    }
    const cfg = readConfig();
    return cfg.defaultHomeEnabled === true || cfg.homeMode === 'redirect';
  }

  async function checkOnce(force) {
    if (process.env.HOMEPLUS_NO_NET && !force) return { closed: false, reason: 'disabled-in-env' };
    if (!enabled()) return { closed: false, reason: 'pref-off' };
    if (homeGateMounted()) return { closed: false, reason: 'home-gate-active' };
    if (samLocked) return { closed: false, reason: 'sam-relaunching' };
    if (!homeOwned()) return { closed: false, reason: 'not-owner' };
    const fg = foreground();
    if (fg === STOCK_HOME_ID) return { closed: false, reason: 'stock-foreground' };
    if (!force && Date.now() - lastKillAt < 15000) return { closed: false, reason: 'cooldown' };

    const r = await luna('luna://com.webos.applicationManager/running', {}).catch(() => null);
    const list = (r && Array.isArray(r.running)) ? r.running : [];
    const hp = list.find((a) => a && a.id === HOMEPLUS_ID);
    const stock = list.find((a) => a && a.id === STOCK_HOME_ID);
    if (!hp) return { closed: false, reason: 'homeplus-not-running' };
    if (!stock) return { closed: false, reason: 'stock-not-running' };

    const pid = Number(stock.processid || stock.pid);
    if (!pid || pid <= 1) return { closed: false, reason: 'no-pid' };
    const cmd = readCmdline(pid);
    if (!cmd.includes(STOCK_HOME_ID)) return { closed: false, reason: 'pid-mismatch' };

    // On webOS 6-9, sam may immediately relaunch preloaded native com.webos.app.home after SIGTERM.
    // If it respawns twice shortly after being closed, stop fighting sam for this boot.
    if (lastKilledPid && pid !== lastKilledPid && (Date.now() - lastKillAt) < 120000) {
      respawnCount += 1;
      if (respawnCount >= 2) {
        samLocked = true;
        log('memory: sam keeps relaunching stock Home; leaving it alone this boot');
        return { closed: false, reason: 'sam-relaunching' };
      }
    }

    try {
      killPid(pid, 'SIGTERM');
      lastKillAt = Date.now();
      lastKilledPid = pid;
      log('memory: closed background stock Home pid', pid);
      return { closed: true, pid };
    } catch (e) {
      log('memory: close stock Home failed:', e.message);
      return { closed: false, reason: e.message };
    }
  }

  function scheduleSoon(ms = 2500) {
    if (process.env.HOMEPLUS_NO_NET) return;
    const t = setTimeout(() => { checkOnce(false).catch(() => {}); }, ms);
    if (t.unref) t.unref();
  }

  function start() {
    if (process.env.HOMEPLUS_NO_NET) return;
    scheduleSoon(8000);
    timer = setInterval(() => { checkOnce(false).catch(() => {}); }, checkMs);
    if (timer.unref) timer.unref();
  }

  function stop() {
    if (timer) clearInterval(timer);
    timer = null;
  }

  return { start, stop, checkOnce, scheduleSoon };
};

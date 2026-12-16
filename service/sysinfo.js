/* System RAM, storage, uptime and safe background app cleaner for Home+. */
'use strict';

const fs = require('fs');
const os = require('os');
const { execFile } = require('child_process');
const { lanAddress } = require('./net');
const { tr, tn } = require('./lang');

const KEEP_IDS = new Set([
  'com.github.macsimboho.homemax',
  'com.webos.app.home',
  'com.webos.app.livetv',
  'com.webos.app.quicksettings',
  'com.webos.app.notificationcenter'
]);

function memStats() {
  try {
    const raw = fs.readFileSync('/proc/meminfo', 'utf8');
    const get = (k) => {
      const m = new RegExp(`^${k}:\\s+(\\d+)`, 'm').exec(raw);
      return m ? Math.round(Number(m[1]) / 1024) : 0;
    };
    const totalMb = get('MemTotal');
    const availMb = get('MemAvailable') || (get('MemFree') + get('Buffers') + get('Cached'));
    const swapTotalMb = get('SwapTotal');
    const swapFreeMb = get('SwapFree');
    return { totalMb, availMb, swapTotalMb, swapUsedMb: Math.max(0, swapTotalMb - swapFreeMb) };
  } catch (e) {
    const totalMb = Math.round(os.totalmem() / 1048576);
    const availMb = Math.round(os.freemem() / 1048576);
    return { totalMb, availMb, swapTotalMb: 0, swapUsedMb: 0 };
  }
}

function diskFree(target = '/media/developer') {
  return new Promise((resolve) => {
    if (process.platform !== 'linux') return resolve(null);
    execFile('df', ['-Pm', target], { timeout: 2000 }, (err, stdout) => {
      if (err || !stdout) return resolve(null);
      const lines = stdout.trim().split('\n');
      const cols = (lines[1] || '').trim().split(/\s+/);
      if (cols.length >= 4 && /^\d+$/.test(cols[1]) && /^\d+$/.test(cols[3])) {
        return resolve({ totalMb: Number(cols[1]), freeMb: Number(cols[3]) });
      }
      resolve(null);
    });
  });
}

function formatUptime(sec) {
  const mTotal = Math.floor((Number(sec) || 0) / 60);
  const h = Math.floor(mTotal / 60);
  const m = mTotal % 60;
  return h > 0 ? tr('%d h %d min', h, m) : tr('%d min', m);
}

module.exports = function createSysInfo({
  luna,
  log,
  device = () => ({ modelName: '' }),
  foreground = () => '',
  homeSuppress = null,
  readMem = memStats,
  readDisk = diskFree
} = {}) {
  async function summary() {
    const mem = readMem();
    const disk = await readDisk();
    const dev = device() || {};
    return {
      model: dev.modelName || '',
      ip: lanAddress() || '',
      uptime: formatUptime(os.uptime()),
      availMb: mem.availMb,
      totalMb: mem.totalMb,
      swapUsedMb: mem.swapUsedMb,
      swapTotalMb: mem.swapTotalMb,
      diskFreeMb: disk ? disk.freeMb : null,
      diskTotalMb: disk ? disk.totalMb : null
    };
  }

  async function clearMemory() {
    const before = readMem().availMb;
    const fg = foreground();
    const r = await luna('luna://com.webos.applicationManager/running', {}).catch(() => null);
    const running = (r && Array.isArray(r.running)) ? r.running : [];
    const targets = running.filter((a) => {
      const id = a && a.id;
      if (!id || KEEP_IDS.has(id) || id === fg) return false;
      if (id.startsWith('com.webos.app.hdmi')) return false;
      return true;
    });
    let closed = 0;
    for (const a of targets) {
      const res = await luna('luna://com.webos.applicationManager/closeByAppId', { id: a.id }).catch(() => null);
      if (res && res.returnValue !== false) closed++;
    }
    if (homeSuppress) {
      const hs = await homeSuppress.checkOnce(true).catch(() => null);
      if (hs && hs.closed) closed++;
    }
    await new Promise((res) => setTimeout(res, 350));
    const after = readMem().availMb;
    const freedMb = Math.max(0, after - before);
    log('memory: cleared', closed, 'apps, avail', before, '->', after, 'MB');
    return { returnValue: true, closed, availMb: after, freedMb };
  }

  const control = {
    id: 'clearRam',
    title: tn('Free Memory'),
    short: tn('RAM'),
    kind: 'stepper',
    icon: 'ram',
    group: tn('TV'),
    sizes: ['wide', 'tall', 'large', 'small'],
    available: async () => true,
    read: async () => ({ value: tr('%d MB free', readMem().availMb), on: null }),
    run: () => clearMemory()
  };

  return { summary, clearMemory, control };
};

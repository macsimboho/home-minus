/* Homebrew Channel companion add-ons: Home Chooser and LG Input Hook.
 * Checks whether org.webosbrew.homechooser and org.webosbrew.inputhook are installed and
 * downloads/installs missing ones from the webosbrew repository via Homebrew Channel.
 */
'use strict';
const fs = require('fs');
const path = require('path');
const http = require('http');
const https = require('https');
const crypto = require('crypto');
const { URL } = require('url');
const { requestJSON, requestOptions } = require('./net');

const REPO_URL = process.env.HOMEPLUS_REPO_URL || 'https://repo.webosbrew.org/api/apps.json';
const PACKAGES = [
  { id: 'org.webosbrew.homechooser', key: 'homeChooser', title: 'Home Chooser' },
  { id: 'org.webosbrew.inputhook', key: 'inputHook', title: 'LG Input Hook' }
];

function sleep(ms) {
  return new Promise((r) => setTimeout(r, ms));
}

function downloadFile(urlStr, destPath, sha256Expected, hops = 0) {
  if (hops > 5) return Promise.reject(new Error('Too many redirects'));
  return new Promise((resolve, reject) => {
    const u = new URL(urlStr);
    const mod = u.protocol === 'http:' ? http : https;
    const opts = u.protocol === 'http:' ? { timeout: 30000 } : requestOptions(urlStr, { timeout: 30000 });
    const req = mod.get(u.protocol === 'http:' ? urlStr : opts, (res) => {
      if ([301, 302, 303, 307, 308].includes(res.statusCode) && res.headers.location) {
        res.resume();
        const nextUrl = new URL(res.headers.location, urlStr).toString();
        return downloadFile(nextUrl, destPath, sha256Expected, hops + 1).then(resolve, reject);
      }
      if (res.statusCode !== 200) {
        res.resume();
        return reject(new Error(`HTTP ${res.statusCode} downloading add-on`));
      }
      const hash = crypto.createHash('sha256');
      const out = fs.createWriteStream(destPath);
      res.on('data', (chunk) => hash.update(chunk));
      res.on('error', (e) => { out.destroy(); reject(e); });
      out.on('error', reject);
      out.on('finish', () => {
        const digest = hash.digest('hex');
        if (sha256Expected && digest.toLowerCase() !== String(sha256Expected).toLowerCase()) {
          try { fs.unlinkSync(destPath); } catch (e) {}
          return reject(new Error('Checksum mismatch for downloaded package'));
        }
        resolve(destPath);
      });
      res.pipe(out);
    });
    req.on('timeout', () => req.destroy(new Error('Download timed out')));
    req.on('error', reject);
  });
}

module.exports = function createDeps({ luna, log, appsDir, onInstalled } = {}) {
  let installing = false;
  let current = '';
  let lastError = '';

  const isInstalled = (id) => {
    try { return !!(appsDir && fs.existsSync(path.join(appsDir, id, 'appinfo.json'))); } catch (e) { return false; }
  };

  function status() {
    const inputHook = isInstalled('org.webosbrew.inputhook');
    const homeChooser = isInstalled('org.webosbrew.homechooser');
    return {
      inputHook,
      homeChooser,
      missing: !inputHook || !homeChooser,
      installing,
      current,
      error: lastError
    };
  }

  async function installOne(pkg, entry) {
    const m = entry && entry.manifest;
    if (!m || !m.ipkUrl) throw new Error(`Missing manifest for ${pkg.id}`);
    const ipkHash = (m.ipkHash && m.ipkHash.sha256) || '';
    current = pkg.title;
    log('deps: installing', pkg.id, m.version || '');

    let hbcOk = false;
    try {
      const r = await luna('luna://org.webosbrew.hbchannel.service/install', {
        ipkUrl: m.ipkUrl,
        ipkHash,
        subscribe: false
      });
      if (r && r.returnValue !== false) hbcOk = true;
    } catch (e) {
      log('deps: hbchannel install error:', e.message);
    }

    if (hbcOk) {
      for (let i = 0; i < 45; i++) {
        await sleep(1000);
        if (isInstalled(pkg.id)) return true;
      }
    }

    // Fallback: download verified .ipk to /tmp and invoke dev/install
    const tmpFile = path.join(process.env.TMPDIR || '/tmp', `homemax-dep-${pkg.key}.ipk`);
    try {
      await downloadFile(m.ipkUrl, tmpFile, ipkHash);
      const r2 = await luna('luna://com.webos.appInstallService/dev/install', {
        id: pkg.id,
        ipkUrl: tmpFile,
        subscribe: false
      });
      if (!r2 || r2.returnValue === false) {
        throw new Error((r2 && r2.errorText) || `Failed to install ${pkg.title}`);
      }
      for (let i = 0; i < 30; i++) {
        await sleep(1000);
        if (isInstalled(pkg.id)) return true;
      }
    } finally {
      try { fs.unlinkSync(tmpFile); } catch (e) {}
    }
    throw new Error(`Timed out waiting for ${pkg.title}`);
  }

  async function runInstall(onlyId) {
    const todo = PACKAGES.filter((p) => (!onlyId || p.id === onlyId) && !isInstalled(p.id));
    if (!todo.length) {
      lastError = '';
      current = '';
      installing = false;
      return;
    }
    try {
      const r = await requestJSON('GET', REPO_URL, { timeout: 20000 });
      if (r.status !== 200 || !r.json) throw new Error(`HTTP ${r.status} reading add-ons repo`);
      const feed = r.json;
      const list = Array.isArray(feed) ? feed : (feed && Array.isArray(feed.packages) ? feed.packages : []);
      for (const pkg of todo) {
        const entry = list.find((x) => x && x.id === pkg.id);
        await installOne(pkg, entry);
      }
      lastError = '';
      if (onInstalled) await Promise.resolve().then(() => onInstalled()).catch(() => {});
    } catch (e) {
      lastError = e.message || String(e);
      log('deps: install failed:', lastError);
    } finally {
      current = '';
      installing = false;
    }
  }

  function startInstall(onlyId) {
    if (installing) return status();
    installing = true;
    lastError = '';
    current = PACKAGES[0].title;
    runInstall(onlyId).catch(() => {});
    return status();
  }

  return { status, startInstall };
};

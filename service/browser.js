/* WebOS Browser (com.webos.app.browser) & Chromium port (io.github.sarahahzub.chromium) Top Shelf
 * integration: recent/last visited sites and bookmarks, launched directly via {"target": url}, with
 * lightweight site favicons (from Chromium's local Favicons SQLite cache or PNG favicon service) that
 * the launcher turns into blurred ambient covers + crisp icon badges without loading full web pages. */
'use strict';

const fs = require('fs');
const os = require('os');
const path = require('path');
const crypto = require('crypto');
const { URL } = require('url');
const { execFile } = require('child_process');
const { tr, tn } = require('./lang');
const { rmSync } = require('./remove');

const APPMGR = 'luna://com.webos.service.applicationmanager';
const WEBOS_BROWSER = 'com.webos.app.browser';
const CHROMIUM_APP = 'io.github.sarahahzub.chromium';
const CHROMIUM_PROFILE = '/media/developer/apps/usr/palm/applications/io.github.sarahahzub.chromium/data/profile/Default';
const SQLITE_BIN = '/usr/bin/sqlite3';
const MAX_ITEMS = 16;
const CACHE_MS = 60 * 1000;
const METHOD_WAIT_MS = 2500;
const SQLITE_TIMEOUT_MS = 3000;

const PNG_MAGIC = Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]);
const BOOKMARK_CATS = /bookmark|заклад|favorit|обране/i;

function isHttpUrl(raw) {
  if (typeof raw !== 'string' || !/^https?:\/\//i.test(raw.trim())) return false;
  try {
    const u = new URL(raw.trim());
    return (u.protocol === 'http:' || u.protocol === 'https:') && !!u.hostname;
  } catch (e) {
    return false;
  }
}

function hostOf(raw) {
  try {
    return new URL(raw).hostname.replace(/^www\./i, '');
  } catch (e) {
    return '';
  }
}

function originOf(raw) {
  try {
    const u = new URL(raw);
    return `${u.protocol}//${u.host}`;
  } catch (e) {
    return '';
  }
}

function displayUrl(raw) {
  try {
    const u = new URL(raw);
    const tail = (u.pathname && u.pathname !== '/' ? u.pathname : '') + (u.search || '');
    const s = u.hostname.replace(/^www\./i, '') + tail;
    return s.length > 140 ? s.slice(0, 139) + '…' : s;
  } catch (e) {
    return String(raw || '').slice(0, 140);
  }
}

function decodeTitle(s) {
  return String(s || '')
    .replace(/&quot;/g, '"')
    .replace(/&#39;|&apos;/g, '\'')
    .replace(/&amp;/g, '&')
    .replace(/&lt;/g, '<')
    .replace(/&gt;/g, '>')
    .replace(/\s+/g, ' ')
    .trim();
}

function fit(s, maxBytes) {
  const str = String(s || '');
  if (Buffer.byteLength(str) <= maxBytes) return str;
  let end = str.length;
  while (end > 0 && Buffer.byteLength(str.slice(0, end) + '…') > maxBytes) end--;
  return end > 0 ? str.slice(0, end) + '…' : '';
}

function walkBookmarks(node, out) {
  if (!node || typeof node !== 'object') return;
  if (node.type === 'url' && isHttpUrl(node.url)) {
    out.push({ url: node.url.trim(), title: decodeTitle(node.name), kind: 'bookmark' });
    return;
  }
  if (Array.isArray(node.children)) {
    for (const c of node.children) walkBookmarks(c, out);
  }
}

const within = (p, ms, fallback) => Promise.race([p, new Promise((done) => setTimeout(done, ms, fallback))]);

module.exports = function createBrowser({
  luna,
  log = () => {},
  chromiumProfile = CHROMIUM_PROFILE,
  sqliteBin = SQLITE_BIN,
  exec = execFile
} = {}) {
  const targets = new Map(); // id -> { appId, url }
  const localIcons = new Map(); // key -> Buffer (PNG)
  let iconByOrigin = new Map(); // origin/pageUrl -> key
  let faviconsAt = 0;
  let cache = new Map(); // appId -> { at, items }

  const itemId = (appId, url) => `web:${crypto.createHash('sha1').update(`${appId}\n${url}`).digest('hex')}`;

  function runSqlite(dbPath, sql) {
    return new Promise((resolve) => {
      if (!fs.existsSync(dbPath)) return resolve('');
      let tmp = '';
      try {
        tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'hp-db-'));
        const dst = path.join(tmp, 'db');
        fs.copyFileSync(dbPath, dst);
        for (const ext of ['-wal', '-shm', '-journal']) {
          if (fs.existsSync(dbPath + ext)) fs.copyFileSync(dbPath + ext, dst + ext);
        }
        exec(sqliteBin, ['-readonly', dst, sql], { timeout: SQLITE_TIMEOUT_MS, maxBuffer: 2 * 1024 * 1024 }, (err, stdout) => {
          rmSync(tmp, { recursive: true, force: true });
          resolve(err ? '' : String(stdout || ''));
        });
      } catch (e) {
        if (tmp) rmSync(tmp, { recursive: true, force: true });
        resolve('');
      }
    });
  }

  async function refreshFavicons() {
    if (Date.now() - faviconsAt < CACHE_MS) return;
    faviconsAt = Date.now();
    const db = path.join(chromiumProfile, 'Favicons');
    const out = await runSqlite(
      db,
      'SELECT hex(im.page_url), hex(fb.image_data) FROM icon_mapping im JOIN favicon_bitmaps fb ON fb.icon_id = im.icon_id ORDER BY fb.width DESC LIMIT 64;'
    );
    if (!out) return;
    const next = new Map();
    for (const line of out.split(/\r?\n/)) {
      const sep = line.indexOf('|');
      if (sep <= 0) continue;
      try {
        const pageUrl = Buffer.from(line.slice(0, sep).trim(), 'hex').toString('utf8');
        const img = Buffer.from(line.slice(sep + 1).trim(), 'hex');
        if (img.length < 16 || !img.slice(0, 8).equals(PNG_MAGIC)) continue;
        const key = crypto.createHash('sha1').update(img).digest('hex').slice(0, 16);
        localIcons.set(key, img);
        const orig = originOf(pageUrl);
        if (pageUrl && !next.has(pageUrl)) next.set(pageUrl, key);
        if (orig && !next.has(orig)) next.set(orig, key);
      } catch (e) { /* ignore malformed row */ }
    }
    if (next.size) iconByOrigin = next;
  }

  function siteArtwork(url) {
    const k = iconByOrigin.get(url) || iconByOrigin.get(originOf(url));
    if (k && localIcons.has(k)) return `/web-icon/${k}`;
    const orig = originOf(url);
    return orig ? `https://www.google.com/s2/favicons?domain_url=${encodeURIComponent(orig)}&sz=128` : '';
  }

  async function readChromium() {
    const recent = [];
    const bookmarks = [];
    await refreshFavicons();

    const histOut = await runSqlite(
      path.join(chromiumProfile, 'History'),
      "SELECT hex(url), hex(title) FROM urls WHERE url LIKE 'http%' ORDER BY last_visit_time DESC LIMIT 24;"
    );
    for (const line of histOut.split(/\r?\n/)) {
      const sep = line.indexOf('|');
      if (sep <= 0) continue;
      try {
        const url = Buffer.from(line.slice(0, sep).trim(), 'hex').toString('utf8').trim();
        const title = decodeTitle(Buffer.from(line.slice(sep + 1).trim(), 'hex').toString('utf8'));
        if (isHttpUrl(url)) recent.push({ url, title, kind: 'recent' });
      } catch (e) { /* skip invalid UTF-8 */ }
    }

    try {
      const bFile = path.join(chromiumProfile, 'Bookmarks');
      if (fs.existsSync(bFile)) {
        const data = JSON.parse(fs.readFileSync(bFile, 'utf8'));
        const roots = (data && data.roots) || {};
        for (const k of Object.keys(roots)) walkBookmarks(roots[k], bookmarks);
      }
    } catch (e) {
      log('browser: chromium bookmarks:', e.message);
    }

    return { recent, bookmarks };
  }

  async function readWebosBrowser() {
    if (!luna) return { recent: [], bookmarks: [] };
    await refreshFavicons();
    const r = await within(luna(`${APPMGR}/getAllContents`, {}), METHOD_WAIT_MS, null);
    const all = (r && r.returnValue !== false && Array.isArray(r.allContents)) ? r.allContents : [];
    const row = all.find((x) => x && x.launchPointId === `${WEBOS_BROWSER}_default`);
    if (!row || !Array.isArray(row.contents)) return { recent: [], bookmarks: [] };

    const recent = [];
    const bookmarks = [];
    for (const c of row.contents) {
      const oc = c && c.onClick;
      const target = oc && oc.launchParam && oc.launchParam.target;
      if (!oc || oc.targetAppId !== WEBOS_BROWSER || !isHttpUrl(target)) continue;
      const entry = { url: target.trim(), title: decodeTitle(c.titleText), kind: BOOKMARK_CATS.test(c.category || '') ? 'bookmark' : 'recent' };
      if (entry.kind === 'bookmark') bookmarks.push(entry);
      else recent.push(entry);
    }
    return { recent, bookmarks };
  }

  async function featured(appId) {
    if (appId !== WEBOS_BROWSER && appId !== CHROMIUM_APP) return null;
    const hit = cache.get(appId);
    if (hit && Date.now() - hit.at < CACHE_MS) return hit.shelf;

    const raw = appId === CHROMIUM_APP ? await readChromium() : await readWebosBrowser();
    const seen = new Set();
    const ordered = [];
    let firstRecent = true;
    for (const list of [raw.recent, raw.bookmarks]) {
      for (const it of list) {
        if (seen.has(it.url)) continue;
        seen.add(it.url);
        ordered.push({
          url: it.url,
          title: it.title || hostOf(it.url),
          role: it.kind === 'recent' ? (firstRecent ? (firstRecent = false, tn('Last Site')) : tn('Recent Site')) : tn('Bookmark')
        });
        if (ordered.length >= MAX_ITEMS) break;
      }
      if (ordered.length >= MAX_ITEMS) break;
    }
    if (!ordered.length) return null;

    const items = ordered.map((it) => {
      const id = itemId(appId, it.url);
      targets.set(id, { appId, url: it.url });
      const host = hostOf(it.url);
      return {
        id,
        name: fit(it.title, 180),
        type: 'web',
        genre: tr(it.role),
        year: 0,
        rating: 0,
        overview: displayUrl(it.url),
        note: fit(host, 60),
        background: siteArtwork(it.url),
        cover: true,
        logo: ''
      };
    });
    const shelf = { kind: 'web', provider: '', items };
    cache.set(appId, { at: Date.now(), shelf });
    return shelf;
  }

  function has(appId, id) {
    const t = typeof id === 'string' ? targets.get(id) : null;
    return !!(t && t.appId === appId);
  }

  async function launch(appId, id) {
    const t = typeof id === 'string' ? targets.get(id) : null;
    if (!t || t.appId !== appId || !luna) return null;
    const r = await luna(`${APPMGR}/launch`, { id: appId, params: { target: t.url } });
    if (r && r.returnValue !== false) return r;
    return luna('luna://com.webos.applicationManager/launch', { id: appId, params: { target: t.url } });
  }

  function icon(key) {
    return localIcons.get(key) || null;
  }

  return { featured, has, launch, icon, WEBOS_BROWSER, CHROMIUM_APP };
};

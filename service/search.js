/* Fast local app + TMDB search and LAN phone keyboard server for Home+. */
'use strict';

const http = require('http');
const crypto = require('crypto');
const { URL } = require('url');
const { lanAddress } = require('./net');
const qr = require('./qr');
const { tr } = require('./lang');

const LIFETIME_MS = 10 * 60 * 1000;
const esc = (s) => String(s || '').replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');

function searchPageHtml({ title, subtitle, placeholder, sendLabel, clearLabel, appsHeading, titlesHeading, emptyLabel }) {
  return `<!doctype html><html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">` +
    `<title>${esc(title)}</title><style>` +
    `body{margin:0 auto;padding:24px 18px 48px;background:#111318;color:#f5f5f7;font:16px/1.45 -apple-system,BlinkMacSystemFont,sans-serif;max-width:520px}` +
    `h1{font-size:24px;margin:0 0 6px}p{color:#9ca3af;margin:0 0 16px;font-size:14px}` +
    `.row{display:flex;gap:8px;margin-bottom:14px}` +
    `input{flex:1;padding:13px 14px;border-radius:12px;border:1px solid #2b303c;background:#1c1f27;color:#fff;font-size:16px;outline:none}` +
    `input:focus{border-color:#0a84ff}` +
    `.btn{padding:13px 16px;border:0;border-radius:12px;background:#0a84ff;color:#fff;font-size:15px;font-weight:600;cursor:pointer}` +
    `.btn.sec{background:#262a35}` +
    `h2{font-size:13px;text-transform:uppercase;letter-spacing:.06em;color:#8e8e93;margin:18px 0 8px}` +
    `.item{display:flex;align-items:center;justify-content:space-between;padding:12px 14px;background:#1c1f27;border-radius:12px;margin-bottom:8px;cursor:pointer;border:1px solid #2b303c}` +
    `.item strong{font-size:15px}.item span{font-size:12px;color:#9ca3af}` +
    `</style></head><body>` +
    `<h1>${esc(title)}</h1><p>${esc(subtitle)}</p>` +
    `<div class="row"><input id="q" type="search" autofocus placeholder="${esc(placeholder)}"><button class="btn" id="go">${esc(sendLabel)}</button><button class="btn sec" id="clr">${esc(clearLabel)}</button></div>` +
    `<div id="out"></div>` +
    `<script>
const BASE = location.pathname.replace(/\\/$/, '');
const qEl = document.getElementById('q');
const outEl = document.getElementById('out');
let tm = null;
function escH(s){return String(s||'').replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;');}
async function runSearch(push) {
  const q = qEl.value.trim();
  const r = await fetch(BASE + '/q?q=' + encodeURIComponent(q) + (push ? '&push=1' : ''));
  const d = await r.json();
  let html = '';
  if (d.apps && d.apps.length) {
    html += '<h2>' + ${JSON.stringify(appsHeading)} + '</h2>';
    for (const a of d.apps) {
      html += '<div class="item" data-app="' + escH(a.id) + '"><strong>' + escH(a.title) + '</strong><span>' + escH(a.id) + '</span></div>';
    }
  }
  if (d.titles && d.titles.length) {
    html += '<h2>' + ${JSON.stringify(titlesHeading)} + '</h2>';
    for (const t of d.titles) {
      html += '<div class="item" data-yt="' + escH(t.title) + '"><strong>' + escH(t.title) + '</strong><span>' + escH(t.meta || t.kind || '') + '</span></div>';
    }
  }
  if (!html && q) html = '<p>' + ${JSON.stringify(emptyLabel)} + '</p>';
  outEl.innerHTML = html;
  outEl.querySelectorAll('[data-app]').forEach(el => el.onclick = () => fetch(BASE + '/launch', { method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify({ id: el.dataset.app }) }));
  outEl.querySelectorAll('[data-yt]').forEach(el => el.onclick = () => fetch(BASE + '/youtube', { method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify({ q: el.dataset.yt }) }));
}
qEl.oninput = () => { clearTimeout(tm); tm = setTimeout(() => runSearch(true), 220); };
document.getElementById('go').onclick = () => runSearch(true);
document.getElementById('clr').onclick = () => { qEl.value = ''; runSearch(true); qEl.focus(); };
</script></body></html>`;
}

module.exports = function createSearch({ apps, tmdb, settingsPages, log, lan = lanAddress, emit = () => {}, openApp } = {}) {
  const sockets = new Set();
  let server = null;
  let secret = '';
  let url = '';
  let timer = null;
  let lastQuery = '';

  async function runQuery(raw) {
    const q = String(raw || '').trim().slice(0, 80);
    lastQuery = q;
    if (!q) return { returnValue: true, query: '', apps: [], settings: [], titles: [] };
    const needle = q.toLowerCase();
    const all = (await (apps ? apps() : Promise.resolve([]))) || [];
    const matchedApps = all.map((a) => {
      const title = String(a.title || a.id || '');
      const tl = title.toLowerCase(), il = String(a.id || '').toLowerCase();
      let score = -1;
      if (tl.indexOf(needle) === 0) score = 3;
      else if (tl.indexOf(' ' + needle) >= 0) score = 2;
      else if (tl.indexOf(needle) >= 0) score = 1;
      else if (il.indexOf(needle) >= 0) score = 0;
      return score >= 0 ? { id: a.id, title, score } : null;
    }).filter(Boolean).sort((a, b) => b.score - a.score || a.title.localeCompare(b.title)).slice(0, 10)
      .map(({ id, title }) => ({ id, title }));

    let matchedSettings = [];
    if (typeof settingsPages === 'function') {
      try {
        const pages = (await settingsPages()) || [];
        const cand = [];
        for (const p of pages) {
          const pname = String(p.name || p.id || '');
          const rows = Array.isArray(p.rows) ? p.rows : [];
          rows.forEach((r, rowIndex) => {
            const lbl = String(r.label || '');
            const desc = String(r.desc || '');
            const ll = lbl.toLowerCase(), pl = pname.toLowerCase(), dl = desc.toLowerCase();
            let score = -1;
            if (ll.indexOf(needle) === 0) score = 4;
            else if (ll.indexOf(' ' + needle) >= 0) score = 3;
            else if (ll.indexOf(needle) >= 0) score = 2;
            else if (pl.indexOf(needle) >= 0) score = 1;
            else if (dl.indexOf(needle) >= 0) score = 0;
            if (score >= 0) cand.push({ pageId: p.id, rowId: r.id, rowIndex, title: lbl, subtitle: pname, score });
          });
        }
        cand.sort((a, b) => b.score - a.score || a.title.localeCompare(b.title));
        matchedSettings = cand.slice(0, 6).map(({ pageId, rowId, rowIndex, title, subtitle }) => ({
          pageId, rowId, rowIndex, title, subtitle
        }));
      } catch (e) { /* settings search optional */ }
    }

    let titles = [];
    if (tmdb && typeof tmdb.search === 'function' && q.length >= 2) {
      titles = await tmdb.search(q).catch(() => []);
    }
    return { returnValue: true, query: q, apps: matchedApps, settings: matchedSettings, titles };
  }

  function close() {
    clearTimeout(timer);
    timer = null;
    if (server) {
      for (const s of sockets) try { s.destroy(); } catch (e) {}
      try { server.close(); } catch (e) {}
      server = null;
      url = '';
    }
  }

  function keepAlive() {
    clearTimeout(timer);
    timer = setTimeout(close, LIFETIME_MS);
    if (timer.unref) timer.unref();
  }

  function startServer() {
    if (server) return Promise.resolve(status());
    const ip = lan();
    if (!ip) throw new Error(tr('Connect the TV to your Wi-Fi or Ethernet first'));
    secret = crypto.randomBytes(8).toString('hex');
    const prefix = `/${secret}`;
    const srv = http.createServer(async (req, res) => {
      const reqUrl = String(req.url || '');
      if (!reqUrl.startsWith(prefix)) { res.writeHead(404); return res.end(); }
      const sub = reqUrl.slice(prefix.length) || '/';
      keepAlive();
      if (req.method === 'GET' && sub === '/') {
        const html = searchPageHtml({
          title: tr('Search'),
          subtitle: tr('Type on your phone to search TV apps and titles.'),
          placeholder: tr('Search apps, movies, shows…'),
          sendLabel: tr('Search'),
          clearLabel: tr('Clear Search'),
          appsHeading: tr('Apps'),
          titlesHeading: tr('Movies & Shows'),
          emptyLabel: tr('Nothing found.')
        });
        res.writeHead(200, { 'Content-Type': 'text/html; charset=utf-8', 'Cache-Control': 'no-store' });
        return res.end(html);
      }
      if (req.method === 'GET' && sub.indexOf('/q') === 0) {
        const u = new URL(reqUrl, 'http://127.0.0.1');
        const q = u.searchParams.get('q') || '';
        const push = u.searchParams.get('push') === '1';
        const out = await runQuery(q);
        if (push) emit('search', { q: out.query });
        res.writeHead(200, { 'Content-Type': 'application/json', 'Cache-Control': 'no-store' });
        return res.end(JSON.stringify(out));
      }
      if (req.method === 'POST' && (sub === '/launch' || sub === '/youtube')) {
        let buf = '';
        req.on('data', (c) => { if (buf.length < 4096) buf += c; });
        req.on('end', async () => {
          try {
            const b = JSON.parse(buf || '{}');
            if (sub === '/launch' && b.id && openApp) await openApp(String(b.id));
            else if (sub === '/youtube' && b.q && openApp) await openApp('youtube.leanback.v4', { target: { intent: 'SearchContent', intentParam: String(b.q) } });
            res.writeHead(200, { 'Content-Type': 'application/json' });
            res.end(JSON.stringify({ ok: true }));
          } catch (e) {
            res.writeHead(400); res.end();
          }
        });
        return;
      }
      res.writeHead(404);
      res.end();
    });
    srv.on('connection', (s) => { sockets.add(s); s.on('close', () => sockets.delete(s)); });
    return new Promise((resolve, reject) => {
      srv.on('error', reject);
      srv.listen(0, '0.0.0.0', () => {
        server = srv;
        url = `http://${ip}:${srv.address().port}${prefix}/`;
        keepAlive();
        log('search QR server on', url);
        resolve(status());
      });
    });
  }

  function status() {
    return { open: !!server, url, query: lastQuery };
  }

  function qrPng() {
    return url ? qr.png(url, 8, 2) : null;
  }

  return { runQuery, open: startServer, close, status, qrPng, lastQuery: () => lastQuery };
};

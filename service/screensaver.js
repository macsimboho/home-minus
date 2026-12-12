/* Custom screensaver image manager + phone QR upload web server.
 * Photos uploaded from a phone are resized to 1080p JPEG in the browser before upload
 * and stored under <configDir>/screensavers/ for zero-dependency playback by the launcher. */
'use strict';

const fs = require('fs');
const http = require('http');
const path = require('path');
const crypto = require('crypto');
const { lanAddress } = require('./net');
const qr = require('./qr');
const { tr } = require('./lang');

const MAX_FILES = 24;
const MAX_UPLOAD_BYTES = 6 * 1024 * 1024;
const LIFETIME_MS = 15 * 60 * 1000;
const ALLOWED_EXT = /\.(jpe?g|png)$/i;

const esc = (s) => String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');

function pageHtml({ title, subtitle, uploadLabel, dropLabel, emptyLabel, deleteLabel, doneLabel }) {
  return `<!doctype html><html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">` +
    `<title>${esc(title)}</title><style>` +
    `body{margin:0;padding:24px 18px 48px;background:#111318;color:#f5f5f7;font:16px/1.45 -apple-system,BlinkMacSystemFont,sans-serif;max-width:520px;margin:0 auto}` +
    `h1{font-size:24px;margin:0 0 6px}p{color:#9ca3af;margin:0 0 18px;font-size:14px}` +
    `.btn{display:block;width:100%;padding:15px 18px;border:0;border-radius:14px;background:#0a84ff;color:#fff;font-size:16px;font-weight:600;text-align:center;cursor:pointer;box-sizing:border-box}` +
    `.btn:disabled{opacity:.5}` +
    `input[type=file]{display:none}` +
    `#status{margin:14px 0;font-size:14px;min-height:20px;color:#34d399}` +
    `.grid{display:grid;grid-template-columns:1fr 1fr;gap:12px;margin-top:16px}` +
    `.card{background:#1c1f27;border-radius:12px;overflow:hidden;border:1px solid #2b303c}` +
    `.card img{display:block;width:100%;aspect-ratio:16/9;object-fit:cover;background:#000}` +
    `.card button{width:100%;padding:9px;background:none;border:0;border-top:1px solid #2b303c;color:#ff5a50;font-size:14px;font-weight:600;cursor:pointer}` +
    `</style></head><body>` +
    `<h1>${esc(title)}</h1><p>${esc(subtitle)}</p>` +
    `<label class="btn" id="pickBtn">${esc(uploadLabel)}<input id="fileIn" type="file" accept="image/*" multiple></label>` +
    `<p style="text-align:center;margin-top:8px">${esc(dropLabel)}</p>` +
    `<div id="status"></div><div id="list" class="grid"></div>` +
    `<script>
const BASE = location.pathname.replace(/\\/$/, '');
const listEl = document.getElementById('list');
const statusEl = document.getElementById('status');
const fileIn = document.getElementById('fileIn');
async function load() {
  const r = await fetch(BASE + '/list');
  const d = await r.json();
  if (!d.files || !d.files.length) { listEl.innerHTML = '<p style="grid-column:1/-1">' + ${JSON.stringify(emptyLabel)} + '</p>'; return; }
  listEl.innerHTML = d.files.map(f => '<div class="card"><img src="' + BASE + '/file/' + encodeURIComponent(f) + '"><button data-f="' + f + '">' + ${JSON.stringify(deleteLabel)} + '</button></div>').join('');
  listEl.querySelectorAll('button').forEach(b => b.onclick = async () => {
    await fetch(BASE + '/delete/' + encodeURIComponent(b.dataset.f), { method: 'POST' });
    load();
  });
}
function resizeJpeg(file) {
  return new Promise((resolve, reject) => {
    const img = new Image(), url = URL.createObjectURL(file);
    img.onload = () => {
      URL.revokeObjectURL(url);
      let w = img.width, h = img.height;
      const s = Math.min(1920 / w, 1080 / h, 1);
      w = Math.max(1, Math.round(w * s)); h = Math.max(1, Math.round(h * s));
      const c = document.createElement('canvas'); c.width = w; c.height = h;
      c.getContext('2d').drawImage(img, 0, 0, w, h);
      c.toBlob(b => b ? resolve(b) : reject(new Error('encode failed')), 'image/jpeg', 0.88);
    };
    img.onerror = () => { URL.revokeObjectURL(url); reject(new Error('bad image')); };
    img.src = url;
  });
}
fileIn.onchange = async () => {
  const files = Array.from(fileIn.files || []);
  if (!files.length) return;
  for (let i = 0; i < files.length; i++) {
    statusEl.textContent = (i + 1) + ' / ' + files.length + '…';
    try {
      const blob = await resizeJpeg(files[i]);
      const r = await fetch(BASE + '/upload', { method: 'POST', headers: { 'Content-Type': 'image/jpeg', 'X-Filename': encodeURIComponent(files[i].name) }, body: blob });
      if (!r.ok) throw new Error('HTTP ' + r.status);
    } catch (e) { statusEl.style.color = '#ff5a50'; statusEl.textContent = e.message; return; }
  }
  statusEl.style.color = '#34d399';
  statusEl.textContent = ${JSON.stringify(doneLabel)};
  fileIn.value = '';
  load();
};
load();
</script></body></html>`;
}

module.exports = function createScreensaver({ dir, log, emit = () => {} } = {}) {
  const sockets = new Set();
  let server = null;
  let secret = '';
  let url = '';
  let timer = null;

  function folder() {
    const d = path.join(dir(), 'screensavers');
    if (!fs.existsSync(d)) fs.mkdirSync(d, { recursive: true });
    return d;
  }

  function list() {
    try {
      const d = folder();
      return fs.readdirSync(d).filter((f) => ALLOWED_EXT.test(f) && !f.startsWith('.')).sort();
    } catch (e) {
      return [];
    }
  }

  function filePath(name) {
    const clean = path.basename(String(name || ''));
    if (!clean || !ALLOWED_EXT.test(clean)) return null;
    const p = path.join(folder(), clean);
    return fs.existsSync(p) ? p : null;
  }

  function removeFile(name) {
    const p = filePath(name);
    if (!p) return false;
    fs.unlinkSync(p);
    emit('screensaver');
    return true;
  }

  function close() {
    clearTimeout(timer);
    if (server) {
      server.close();
      for (const s of sockets) s.destroy();
      sockets.clear();
      log('screensaver upload page closed');
    }
    server = null;
    secret = url = '';
  }

  function readRaw(req) {
    return new Promise((resolve, reject) => {
      const chunks = [];
      let total = 0;
      req.on('data', (c) => {
        total += c.length;
        if (total > MAX_UPLOAD_BYTES) { reject(new Error('Image is too large')); req.destroy(); return; }
        chunks.push(c);
      });
      req.on('end', () => resolve(Buffer.concat(chunks)));
      req.on('error', reject);
    });
  }

  async function handle(req, res) {
    const pathname = String(req.url || '').split('?')[0];
    const parts = pathname.split('/').filter(Boolean);
    const got = Buffer.from(parts[0] || ''), want = Buffer.from(secret);
    if (!secret || got.length !== want.length || !crypto.timingSafeEqual(got, want)) {
      res.writeHead(404, { 'Content-Type': 'text/plain' });
      return res.end('Not found');
    }
    const sub = '/' + parts.slice(1).join('/');
    if (sub === '/' && req.method === 'GET') {
      res.writeHead(200, { 'Content-Type': 'text/html; charset=utf-8', 'Cache-Control': 'no-store' });
      return res.end(pageHtml({
        title: tr('Screensaver Photos'),
        subtitle: tr('Upload photos from your phone to show on the TV.'),
        uploadLabel: tr('Choose Photos'),
        dropLabel: tr('Photos are resized to 1080p automatically.'),
        emptyLabel: tr('No photos uploaded yet.'),
        deleteLabel: tr('Delete'),
        doneLabel: tr('Uploaded to TV.')
      }));
    }
    if (sub === '/list' && req.method === 'GET') {
      res.writeHead(200, { 'Content-Type': 'application/json', 'Cache-Control': 'no-store' });
      return res.end(JSON.stringify({ files: list() }));
    }
    if (sub.startsWith('/file/') && req.method === 'GET') {
      const name = decodeURIComponent(sub.slice('/file/'.length));
      const p = filePath(name);
      if (!p) { res.writeHead(404); return res.end(); }
      res.writeHead(200, { 'Content-Type': /\.png$/i.test(p) ? 'image/png' : 'image/jpeg', 'Cache-Control': 'no-store' });
      return fs.createReadStream(p).pipe(res);
    }
    if (sub.startsWith('/delete/') && req.method === 'POST') {
      const name = decodeURIComponent(sub.slice('/delete/'.length));
      const ok = removeFile(name);
      res.writeHead(ok ? 200 : 404, { 'Content-Type': 'application/json' });
      return res.end(JSON.stringify({ returnValue: ok }));
    }
    if (sub === '/upload' && req.method === 'POST') {
      try {
        const buf = await readRaw(req);
        if (buf.length < 32) { res.writeHead(400); return res.end('Empty'); }
        const cur = list();
        if (cur.length >= MAX_FILES) {
          // keep bounded storage
          removeFile(cur[0]);
        }
        const rawName = decodeURIComponent(String(req.headers['x-filename'] || 'photo.jpg')).replace(/[^a-zA-Z0-9._-]/g, '_');
        const ext = /\.png$/i.test(rawName) ? '.png' : '.jpg';
        const stamp = Date.now().toString(36) + '-' + crypto.randomBytes(2).toString('hex');
        const out = `img-${stamp}${ext}`;
        fs.writeFileSync(path.join(folder(), out), buf);
        emit('screensaver');
        res.writeHead(200, { 'Content-Type': 'application/json' });
        return res.end(JSON.stringify({ returnValue: true, file: out }));
      } catch (e) {
        res.writeHead(400, { 'Content-Type': 'text/plain' });
        return res.end(e.message);
      }
    }
    res.writeHead(404);
    res.end('Not found');
  }

  async function open() {
    close();
    const host = lanAddress();
    if (!host) throw new Error(tr('Connect the TV to your Wi-Fi or Ethernet first'));
    secret = crypto.randomBytes(12).toString('hex');
    server = http.createServer((req, res) => {
      handle(req, res).catch((e) => {
        log('screensaver server error:', e.message);
        if (!res.headersSent) { res.writeHead(500); res.end('Error'); }
      });
    });
    server.on('connection', (s) => { sockets.add(s); s.on('close', () => sockets.delete(s)); });
    await new Promise((resolve, reject) => {
      server.once('error', reject);
      server.listen(0, host, resolve);
    });
    url = `http://${host}:${server.address().port}/${secret}`;
    clearTimeout(timer);
    timer = setTimeout(close, LIFETIME_MS);
    if (timer.unref) timer.unref();
    log('screensaver upload page opened at', url);
    return { open: true, url, count: list().length };
  }

  function qrPng() {
    if (!url) return null;
    return qr.png(url);
  }

  return {
    list,
    filePath,
    removeFile,
    open,
    close,
    qrPng,
    status: () => ({ open: !!server, url, files: list() })
  };
};

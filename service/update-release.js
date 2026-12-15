/* The latest Home Max release from macsimboho/home-minus (gh-pages manifest).
 * Never queries upstream Home+ on repo.webosbrew.org, and never downloads an .ipk. */
'use strict';
const https = require('https');
const { URL } = require('url');
const { tn, problem } = require('./lang');
const { requestOptions } = require('./net');

const APP = 'com.github.macsimboho.homemax';
const LATEST = 'https://raw.githubusercontent.com/macsimboho/home-minus/gh-pages/' + APP + '.manifest.json';

function version(value) {
  if (typeof value !== 'string' || !/^(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)$/.test(value) ||
      value.split('.').some(n => Number(n) > 999999)) throw new Error(tn('Invalid stable version'));
  return value.split('.').map(Number);
}

function compareVersions(a, b) {
  const x = version(a), y = version(b);
  for (let i = 0; i < 3; i++) if (x[i] !== y[i]) return x[i] < y[i] ? -1 : 1;
  return 0;
}

function plain(value, limit) {
  return String(value || '').replace(/[\x00-\x08\x0b-\x1f\x7f]/g, '').slice(0, limit || 4000);
}

function fetchRelease(targetUrl = LATEST, redirects = 0) {
  return new Promise((resolve, reject) => {
    const url = new URL(targetUrl);
    let done = false;
    const finish = (err, val) => {
      if (done) return;
      done = true;
      if (err) reject(err);
      else resolve(val);
    };
    const req = https.request(requestOptions(url, { method: 'GET', headers: {
      Accept: 'application/json', 'User-Agent': 'HomeMax-Updater'
    } }), res => {
      if (res.statusCode >= 300 && res.statusCode < 400 && res.headers.location && redirects < 3) {
        res.resume();
        const next = new URL(res.headers.location, url).toString();
        return fetchRelease(next, redirects + 1).then(v => finish(null, v), e => finish(e));
      }
      if (res.statusCode !== 200) {
        res.resume();
        finish(problem('Release check returned HTTP %d', res.statusCode));
        return;
      }
      const chunks = [];
      let bytes = 0;
      res.on('data', chunk => {
        bytes += chunk.length;
        if (bytes > 1024 * 1024) req.destroy(new Error(tn('Release response exceeds size limit')));
        else chunks.push(chunk);
      });
      res.on('end', () => {
        if (res.complete === false) return finish(new Error(tn('Incomplete release response')));
        try {
          // Accepts both a direct manifest ({ id, version, ... }) and an HBC entry ({ id, manifest: { id, version, ... } }).
          const entry = JSON.parse(Buffer.concat(chunks).toString('utf8'));
          const manifest = entry && entry.manifest ? entry.manifest : entry;
          if (!entry || entry.id !== APP || !manifest || manifest.id !== APP) throw new Error(tn('No Home Max release found'));
          version(manifest.version);
          finish(null, { id: APP, version: manifest.version });
        } catch (e) { finish(e); }
      });
      res.on('error', e => finish(e));
      res.on('close', () => { if (res.complete === false) finish(new Error(tn('Incomplete release response'))); });
    });
    const timer = setTimeout(() => req.destroy(new Error(tn('Update request timed out'))), 30000);
    req.on('error', e => { clearTimeout(timer); finish(e); });
    req.on('close', () => clearTimeout(timer));
    req.end();
  });
}

module.exports = { APP, version, compareVersions, plain, fetchRelease };

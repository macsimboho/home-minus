'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const https = require('https');
const http = require('http');
const { URL } = require('url');
const release = require('../service/update-release');
const { mockServer } = require('./helpers');

const APP = 'com.github.macsimboho.homemax';
const LATEST = '/macsimboho/home-minus/gh-pages/' + APP + '.manifest.json';
// Direct manifest served from our repo's gh-pages (tools/build.mjs), and HBC listing format
const entry = (id, version) => ({
  id, title: 'Home Max', type: 'native', version,
  ipkUrl: 'https://github.com/macsimboho/home-minus/releases/download/v' + version + '/' + id + '_' + version + '_all.ipk',
  ipkHash: { sha256: 'b137d20dd542ca9f8694483fb12c7ca9dda84d2afa71009cf2b92234135667bf' }
});

test('release check asks the Home Max repo manifest once and never requests repo.webosbrew.org', async () => {
  let mode = 'ready';
  const server = await mockServer((req, url) => {
    if (mode === 'http') return { status: 403, json: {} };
    if (url.pathname !== LATEST) return undefined;
    if (mode === 'other') return { json: entry('org.example.other', '1.2.3') };
    return { json: entry(APP, mode === 'invalid' ? '1.2.3-beta' : '1.2.3') };
  });
  const original = https.request, base = new URL(server.base), hosts = [];
  https.request = (options, callback) => {
    hosts.push(options.hostname);
    return http.request(Object.assign({}, options, { protocol: 'http:', hostname: '127.0.0.1', port: base.port }), callback);
  };
  try {
    assert.deepStrictEqual(await release.fetchRelease(), { id: APP, version: '1.2.3' });
    assert.deepStrictEqual(hosts, ['raw.githubusercontent.com']);
    assert.strictEqual(server.hits.length, 1);
    assert.strictEqual(server.hits[0].path, LATEST);
    mode = 'invalid'; await assert.rejects(release.fetchRelease(), /version/);
    mode = 'other'; await assert.rejects(release.fetchRelease(), /No Home Max release/);
    mode = 'http'; await assert.rejects(release.fetchRelease(), /HTTP 403/);
    assert(!server.hits.some(hit => hit.path !== LATEST));
    assert(!hosts.some(host => host !== 'raw.githubusercontent.com'));
  } finally { https.request = original; await server.close(); }
});

test('versions are strict numeric stable releases', () => {
  assert(release.compareVersions('0.9.0', '0.10.0') < 0);
  for (const value of ['1.0', '1.0.0-beta', '01.0.0', '1.0.1000000']) assert.throws(() => release.version(value));
});

/* Companion add-ons (Home Chooser and LG Input Hook): status & repo install. */
'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('fs');
const http = require('http');
const os = require('os');
const path = require('path');

const createDeps = require('../service/deps');

test('deps: reports missing vs installed packages from appsDir', () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'homemax-deps-'));
  try {
    const deps = createDeps({ luna: async () => ({}), log: () => {}, appsDir: dir });
    let st = deps.status();
    assert.deepEqual({ inputHook: st.inputHook, homeChooser: st.homeChooser, missing: st.missing },
      { inputHook: false, homeChooser: false, missing: true });

    fs.mkdirSync(path.join(dir, 'org.webosbrew.homechooser'), { recursive: true });
    fs.writeFileSync(path.join(dir, 'org.webosbrew.homechooser', 'appinfo.json'), '{}');
    st = deps.status();
    assert.deepEqual({ inputHook: st.inputHook, homeChooser: st.homeChooser, missing: st.missing },
      { inputHook: false, homeChooser: true, missing: true });

    fs.mkdirSync(path.join(dir, 'org.webosbrew.inputhook'), { recursive: true });
    fs.writeFileSync(path.join(dir, 'org.webosbrew.inputhook', 'appinfo.json'), '{}');
    st = deps.status();
    assert.deepEqual({ inputHook: st.inputHook, homeChooser: st.homeChooser, missing: st.missing },
      { inputHook: true, homeChooser: true, missing: false });
  } finally {
    fs.rmSync(dir, { recursive: true, force: true, maxRetries: 5 });
  }
});

test('deps: installs missing add-ons from Homebrew Channel repository feed', async () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'homemax-deps-inst-'));
  const calls = [];
  let notified = false;
  const feed = [
    { id: 'org.webosbrew.homechooser', manifest: { version: '0.3.0', ipkUrl: 'http://127.0.0.1/hc.ipk', ipkHash: { sha256: 'abc' } } },
    { id: 'org.webosbrew.inputhook', manifest: { version: '1.5.1', ipkUrl: 'http://127.0.0.1/ih.ipk', ipkHash: { sha256: 'def' } } }
  ];
  const srv = http.createServer((req, res) => {
    res.writeHead(200, { 'Content-Type': 'application/json' });
    res.end(JSON.stringify(feed));
  });
  await new Promise((r) => srv.listen(0, '127.0.0.1', r));
  const prevRepo = process.env.HOMEPLUS_REPO_URL;
  process.env.HOMEPLUS_REPO_URL = `http://127.0.0.1:${srv.address().port}/apps.json`;
  delete require.cache[require.resolve('../service/deps')];
  const createDepsFresh = require('../service/deps');
  try {
    const deps = createDepsFresh({
      appsDir: dir,
      log: () => {},
      onInstalled: () => { notified = true; },
      luna: async (uri, params) => {
        calls.push({ uri, params });
        const id = params.ipkUrl.includes('hc.ipk') ? 'org.webosbrew.homechooser' : 'org.webosbrew.inputhook';
        fs.mkdirSync(path.join(dir, id), { recursive: true });
        fs.writeFileSync(path.join(dir, id, 'appinfo.json'), '{}');
        return { returnValue: true };
      }
    });
    const st = deps.startInstall();
    assert.equal(st.installing, true);
    for (let i = 0; i < 40 && deps.status().installing; i++) {
      await new Promise((r) => setTimeout(r, 100));
    }
    const done = deps.status();
    assert.equal(done.installing, false);
    assert.equal(done.error, '');
    assert.equal(done.homeChooser, true);
    assert.equal(done.inputHook, true);
    assert.equal(done.missing, false);
    assert.equal(notified, true);
    assert.equal(calls.length, 2);
  } finally {
    srv.close();
    if (prevRepo === undefined) delete process.env.HOMEPLUS_REPO_URL;
    else process.env.HOMEPLUS_REPO_URL = prevRepo;
    fs.rmSync(dir, { recursive: true, force: true, maxRetries: 5 });
  }
});

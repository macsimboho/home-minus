'use strict';
const { test } = require('node:test');
const assert = require('node:assert/strict');
const fs = require('fs');
const os = require('os');
const path = require('path');
const { startService, until } = require('./helpers');
const { mkdirSync } = require('../service/mkdir');
const { rmSync } = require('../service/remove');

test('migration: copies legacy /var/lib/homeplus config and media into new config dir once, skipping runtime artifacts', async () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'homemax-migrate-'));
  const legacy = path.join(dir, 'legacy');
  const target = path.join(dir, 'config');
  mkdirSync(path.join(legacy, 'screensavers'));
  fs.writeFileSync(path.join(dir, 'apps.txt'), 'netflix|Netflix');
  fs.writeFileSync(path.join(legacy, 'config.json'), JSON.stringify({
    homeAsked: true,
    homeMode: 'watch',
    prefs: { weatherCity: 'Lviv', clock24: true, ytHdThumb: true },
    stremioAuthKey: 'secret-key'
  }), { mode: 0o600 });
  fs.writeFileSync(path.join(legacy, 'screensavers', 'bg.jpg'), 'jpeg-bytes');
  fs.writeFileSync(path.join(legacy, 'keyfilter-deadbeef.js'), '// stale keyfilter');
  fs.writeFileSync(path.join(legacy, 'home-redirect.html'), '<html/>');
  fs.writeFileSync(path.join(legacy, 'api-token'), 'old-token');

  let svc;
  try {
    svc = await startService(dir, { HOMEPLUS_LEGACY_CONFIG_DIR: legacy, HOMEPLUS_PREVIEW_KEEP_CONFIG: 'skip' });
    const prefs = (await svc.call('GET', '/api/prefs')).json;
    assert.equal(prefs.weatherCity, 'Lviv');
    assert.equal(prefs.clock24, true);
    const copied = JSON.parse(fs.readFileSync(path.join(target, 'config.json'), 'utf8'));
    assert.equal(copied.stremioAuthKey, 'secret-key');
    assert.equal(fs.readFileSync(path.join(target, 'screensavers', 'bg.jpg'), 'utf8'), 'jpeg-bytes');
    assert.equal(fs.existsSync(path.join(target, 'keyfilter-deadbeef.js')), false, 'stale keyfilter skipped');
    assert.equal(fs.existsSync(path.join(target, 'home-redirect.html')), false, 'stale redirect skipped');
    assert.equal(fs.existsSync(path.join(target, 'api-token')), false, 'stale api-token skipped');
    await svc.stop();
    svc = null;

    // A second startup never overwrites the migrated config even if the legacy dir still exists.
    copied.prefs.weatherCity = 'Kyiv';
    fs.writeFileSync(path.join(target, 'config.json'), JSON.stringify(copied), { mode: 0o600 });
    svc = await startService(dir, { HOMEPLUS_LEGACY_CONFIG_DIR: legacy, HOMEPLUS_PREVIEW_KEEP_CONFIG: 'skip' });
    assert.equal((await svc.call('GET', '/api/prefs')).json.weatherCity, 'Kyiv');
  } finally {
    if (svc) await svc.stop();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('migration: upgrades prior homeplus-*.sh lginputhook binds to homemax-*.sh', async () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'homemax-hooks-'));
  fs.writeFileSync(path.join(dir, 'apps.txt'), 'netflix|Netflix');
  const bindsFile = path.join(dir, 'lginputhook', 'keybinds.json');
  const hookDir = path.dirname(bindsFile);
  mkdirSync(hookDir);
  fs.writeFileSync(bindsFile, JSON.stringify({
    773: { action: 'exec', command: `sh ${path.join(hookDir, 'homeplus-home.sh')}` },
    139: { action: 'exec', command: `sh ${path.join(hookDir, 'homeplus-settings.sh')}` },
    241: { action: 'exec', command: `sh ${path.join(hookDir, 'homeplus-input.sh')}` },
    1: { action: 'launch', id: 'netflix' }
  }));

  let svc;
  try {
    svc = await startService(dir, { HOMEPLUS_INPUTHOOK_BINDS: bindsFile });
    const read = () => JSON.parse(fs.readFileSync(bindsFile, 'utf8'));
    await until(() => read()[139].command.includes('homemax-settings.sh'), 5000, 'binds upgraded to homemax-*.sh');
    const b = read();
    assert.equal(b[773].command, `sh ${path.join(hookDir, 'homemax-home.sh')}`);
    assert.equal(b[139].command, `sh ${path.join(hookDir, 'homemax-settings.sh')}`);
    assert.equal(b[241].command, `sh ${path.join(hookDir, 'homemax-input.sh')}`);
    assert.deepEqual(b[1], { action: 'launch', id: 'netflix' });
  } finally {
    if (svc) await svc.stop();
    rmSync(dir, { recursive: true, force: true });
  }
});

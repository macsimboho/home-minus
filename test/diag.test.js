'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('fs');
const os = require('os');
const path = require('path');
const createDiagControl = require('../service/diag');

function rmrf(p) {
  if (!fs.existsSync(p)) return;
  const st = fs.lstatSync(p);
  if (st.isDirectory()) {
    const items = fs.readdirSync(p);
    for (let i = 0; i < items.length; i++) rmrf(path.join(p, items[i]));
    fs.rmdirSync(p);
  } else {
    fs.unlinkSync(p);
  }
}

test('diag: skips when not root', () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'homemax-diag-'));
  try {
    let spawned = 0;
    const dc = createDiagControl({
      isRoot: () => false,
      scriptPath: path.join(dir, 'diag_daemon.sh'),
      initdPath: path.join(dir, '90-diag-daemon'),
      pidFile: path.join(dir, 'daemon.pid'),
      spawn: () => { spawned++; }
    });
    assert.deepEqual(dc.apply(true), { applied: false, reason: 'not-root' });
    assert.equal(spawned, 0);
  } finally {
    rmrf(dir);
  }
});

test('diag: enables init.d + spawns daemon, then disables init.d + stops pid', () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'homemax-diag-'));
  try {
    const scriptPath = path.join(dir, 'diag_daemon.sh');
    const initdPath = path.join(dir, '90-diag-daemon');
    const pidFile = path.join(dir, 'daemon.pid');
    fs.writeFileSync(scriptPath, '#!/bin/sh\n');
    const calls = [];
    const killed = [];
    const dc = createDiagControl({
      isRoot: () => true,
      scriptPath,
      initdPath,
      pidFile,
      spawn: (cmd, args) => { calls.push([cmd, args]); },
      kill: (pid, sig) => { killed.push([pid, sig]); }
    });

    const onRes = dc.apply(true);
    assert.equal(onRes.applied, true);
    assert.equal(onRes.enabled, true);
    assert.equal(fs.existsSync(initdPath), true);
    assert.deepEqual(calls, [['/bin/sh', [scriptPath]]]);

    fs.writeFileSync(pidFile, '12345\n');
    const offRes = dc.apply(false);
    assert.equal(offRes.applied, true);
    assert.equal(offRes.enabled, false);
    assert.equal(offRes.stoppedPid, 12345);
    assert.equal(fs.existsSync(initdPath), false);
    assert.equal(fs.existsSync(pidFile), false);
    assert.deepEqual(killed, [[12345, 'SIGTERM']]);
  } finally {
    rmrf(dir);
  }
});

'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('fs');
const os = require('os');
const path = require('path');
const createInputHookGuard = require('../service/inputhook-guard');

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

function makeSandbox() {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'homemax-ihg-'));
  const procDir = path.join(dir, 'proc');
  const hookDir = path.join(dir, 'hook');
  fs.mkdirSync(procDir, { recursive: true });
  fs.mkdirSync(hookDir, { recursive: true });
  for (const f of ['ezinject', 'libphp.so', 'lginput-hook.php']) {
    fs.writeFileSync(path.join(hookDir, f), 'stub');
  }
  const addProc = (pid, comm, maps) => {
    const p = path.join(procDir, String(pid));
    fs.mkdirSync(p, { recursive: true });
    fs.writeFileSync(path.join(p, 'comm'), comm + '\n');
    fs.writeFileSync(path.join(p, 'maps'), maps || '00400000-00410000 r-xp 00000000 /usr/sbin/' + comm + '\n');
  };
  const cleanup = () => rmrf(dir);
  return { dir, procDir, hookDir, addProc, cleanup };
}

function check(guard) {
  return new Promise((resolve) => guard.checkOnce(resolve));
}

test('inputhook-guard: skips when not root or hook files missing', async () => {
  const sb = makeSandbox();
  try {
    sb.addProc(7081, 'lginput2', '00400000-00410000 r-xp /usr/sbin/lginput2\n');
    let calls = 0;
    const notRoot = createInputHookGuard({
      isRoot: () => false,
      procDir: sb.procDir,
      hookDir: sb.hookDir,
      inject: (pid, cb) => { calls++; cb(null); }
    });
    assert.equal(await check(notRoot), false);
    assert.equal(calls, 0);

    fs.unlinkSync(path.join(sb.hookDir, 'libphp.so'));
    const noFiles = createInputHookGuard({
      isRoot: () => true,
      procDir: sb.procDir,
      hookDir: sb.hookDir,
      inject: (pid, cb) => { calls++; cb(null); }
    });
    assert.equal(await check(noFiles), false);
    assert.equal(calls, 0);
  } finally {
    sb.cleanup();
  }
});

test('inputhook-guard: skips when lginput2 already has libphp.so mapped', async () => {
  const sb = makeSandbox();
  try {
    sb.addProc(1234, 'lginput2', '8d8c4000-8de76000 r-xp /media/developer/apps/inputhook/libphp.so\n');
    let calls = 0;
    const guard = createInputHookGuard({
      isRoot: () => true,
      procDir: sb.procDir,
      hookDir: sb.hookDir,
      inject: (pid, cb) => { calls++; cb(null); }
    });
    assert.equal(await check(guard), false);
    assert.equal(calls, 0);
  } finally {
    sb.cleanup();
  }
});

test('inputhook-guard: re-injects unhooked lginput2, verifies maps, and respects cooldown per PID', async () => {
  const sb = makeSandbox();
  try {
    sb.addProc(7081, 'lginput2', '00400000-00410000 r-xp /usr/sbin/lginput2\n');
    sb.addProc(555, 'micomservice', '00400000-00410000 r-xp /usr/sbin/micomservice\n');
    let t = 10000;
    const injected = [];
    const logs = [];
    const guard = createInputHookGuard({
      isRoot: () => true,
      procDir: sb.procDir,
      hookDir: sb.hookDir,
      now: () => t,
      cooldownMs: 60000,
      log: (...args) => logs.push(args.join(' ')),
      inject: (pid, cb) => {
        injected.push(pid);
        if (pid === '7081') {
          /* simulate hook not sticking on first try to test cooldown */
          return cb(null);
        }
        fs.writeFileSync(path.join(sb.procDir, String(pid), 'maps'), '8d8c4000-8de76000 r-xp /hook/libphp.so\n');
        cb(null);
      }
    });

    assert.equal(await check(guard), false);
    assert.deepEqual(injected, ['7081']);

    /* inside cooldown for 7081: skipped */
    t += 5000;
    assert.equal(await check(guard), false);
    assert.deepEqual(injected, ['7081']);

    /* new lginput2 PID 8099 respawns inside 7081's cooldown: injected immediately */
    rmrf(path.join(sb.procDir, '7081'));
    sb.addProc(8099, 'lginput2', '00400000-00410000 r-xp /usr/sbin/lginput2\n');
    assert.equal(await check(guard), true);
    assert.deepEqual(injected, ['7081', '8099']);
    assert.ok(logs.some((l) => l.includes('8099') && l.includes('hooked=true')));
  } finally {
    sb.cleanup();
  }
});

'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('fs');
const os = require('os');
const path = require('path');
const http = require('http');

const createTimeSync = require('../service/timesync');
const createWeather = require('../service/weather');
const createHomeSuppress = require('../service/homesuppress');
const createScreensaver = require('../service/screensaver');
const createSettings = require('../service/settings');
const createSysInfo = require('../service/sysinfo');
const createSysTrim = require('../service/systrim');
const createTvStatus = require('../service/tvstatus');
const createSearch = require('../service/search');
const { requestOptions } = require('../service/net');
const remove = require('../service/remove');
const { configStore } = require('./helpers');

test('timesync: calls setSystemTime when TV clock drift exceeds 15s and marks verified when local clock matches', async () => {
  const calls = [];
  let fakeNowMs = 1000000000 * 1000;
  const target = 1765000000;
  const luna = async (uri, params) => {
    calls.push({ uri, params });
    if (uri.endsWith('/setSystemTime')) fakeNowMs = params.utc * 1000;
    return { returnValue: true };
  };
  const ts = createTimeSync({
    luna, log: () => {}, now: () => fakeNowMs, settleMs: 0,
    checkNet: async () => true, getEpoch: async () => target
  });
  const r = await ts.syncNow(false);
  assert.equal(r.ok, true);
  assert.equal(r.synced, true);
  assert.equal(r.verified, true);
  assert.deepEqual(calls[0], { uri: 'luna://com.palm.systemservice/time/setSystemTime', params: { utc: target } });
});

test('timesync: marks unverified when offline (8.8.8.8 unreachable) or clock fails to apply', async () => {
  let online = false;
  let apply = false;
  const target = Math.floor(Date.now() / 1000) + 7200;
  const luna = async () => ({ returnValue: true });
  const ts = createTimeSync({
    luna, log: () => {}, settleMs: 0,
    checkNet: async () => online,
    getEpoch: async () => target
  });
  const r1 = await ts.syncNow(false);
  assert.equal(r1.ok, false);
  assert.equal(r1.online, false);
  assert.equal(r1.verified, false);
  online = true;
  const r2 = await ts.syncNow(false);
  assert.equal(r2.ok, true);
  assert.equal(r2.synced, true);
  assert.equal(r2.verified, false);
  assert.equal(ts.state().verified, false);
  assert.equal(apply, false);
});

test('timesync: skips setSystemTime when clock is within 15s unless forced', async () => {
  const calls = [];
  const luna = async (uri, params) => { calls.push({ uri, params }); return { returnValue: true }; };
  const nowSec = Math.floor(Date.now() / 1000);
  const ts = createTimeSync({ luna, log: () => {}, settleMs: 0, getEpoch: async () => nowSec + 2 });
  const r1 = await ts.syncNow(false);
  assert.equal(r1.synced, false);
  assert.equal(r1.verified, true);
  assert.equal(calls.length, 0);
  const r2 = await ts.syncNow(true);
  assert.equal(r2.synced, true);
  assert.equal(calls.length, 1);
});

test('weather: resolves city + forecast via Open-Meteo and caches location', async () => {
  const store = configStore({});
  const fetched = [];
  const w = createWeather({
    log: () => {},
    readConfig: store.readConfig,
    writeConfig: store.writeConfig,
    getJson: async (url) => {
      fetched.push(url);
      if (url.includes('ip-api.com')) return { status: 'success', city: 'Kyiv', lat: 50.45, lon: 30.52 };
      return { current: { temperature_2m: 4.6, weather_code: 2, is_day: 1 } };
    }
  });
  const st = await w.refresh();
  assert.equal(st.available, true);
  assert.equal(st.tempC, 5);
  assert.equal(st.kind, 'cloud');
  assert.equal(st.city, 'Kyiv');
  assert.equal(store.get().weatherLoc.city, 'Kyiv');
  assert.ok(fetched.some((u) => u.includes('open-meteo.com')));
});

test('weather: searchCity + setLocation updates city, forecast and triggers QR server', async (t) => {
  const store = configStore({});
  let emitted = 0;
  const w = createWeather({
    log: () => {},
    readConfig: store.readConfig,
    writeConfig: store.writeConfig,
    emit: (ev) => { if (ev === 'weather') emitted++; },
    getJson: async (url) => {
      if (url.includes('geocoding-api.open-meteo.com')) {
        return { results: [{ name: 'Lviv', admin1: 'Lviv Oblast', country: 'Ukraine', latitude: 49.84, longitude: 24.03 }] };
      }
      return {
        current: { time: '2026-12-12T10:00', temperature_2m: 2.1, apparent_temperature: -1.4, relative_humidity_2m: 80, wind_speed_10m: 14, weather_code: 3, is_day: 1 },
        hourly: { time: ['2026-12-12T13:00', '2026-12-12T16:00'], temperature_2m: [3.2, 1.8] },
        daily: { temperature_2m_min: [-1, 0], temperature_2m_max: [4, 5], weather_code: [3, 61] }
      };
    }
  });
  const list = await w.searchCity('Lviv');
  assert.equal(list[0].name, 'Lviv');
  const updated = await w.setLocation({ city: list[0].name, lat: list[0].lat, lon: list[0].lon });
  assert.equal(updated.city, 'Lviv');
  assert.equal(updated.slots.length, 2);
  assert.equal(updated.tomorrowMax, 5);
  assert.equal(emitted, 1);
  const qrInfo = await w.openLocation();
  t.after(() => w.closeLocation());
  assert.equal(qrInfo.open, true);
  assert.ok(w.qrPng().length > 100);
});

test('screensaver: QR upload endpoint stores and deletes photos', async (t) => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'homeplus-saver-'));
  t.after(() => remove.rmSync(dir, { recursive: true, force: true }));
  let emitted = 0;
  const sv = createScreensaver({ dir: () => dir, log: () => {}, emit: () => { emitted++; } });
  const info = await sv.open();
  t.after(() => sv.close());
  assert.equal(info.open, true);
  assert.ok(sv.qrPng().length > 100);

  const sample = Buffer.from([0xff, 0xd8, 0xff, 0xe0, ...Array(64).fill(0x41)]);
  await new Promise((resolve, reject) => {
    const req = http.request(requestOptions(`${info.url}/upload`, { method: 'POST', headers: { 'X-Filename': 'test-photo.jpg', 'Content-Length': sample.length } }), (res) => {
      assert.equal(res.statusCode, 200);
      res.resume();
      res.on('end', resolve);
    });
    req.on('error', reject);
    req.end(sample);
  });
  assert.equal(sv.list().length, 1);
  assert.equal(emitted, 1);
  assert.equal(sv.removeFile(sv.list()[0]), true);
  assert.equal(sv.list().length, 0);
});

test('settings: hides OLED options on non-OLED TVs', async () => {
  const store = configStore({});
  const settings = createSettings({
    log: () => {},
    readConfig: store.readConfig,
    setPrefs: (b) => { const c = store.readConfig(); c.prefs = Object.assign({}, c.prefs, b); store.writeConfig(c); return c.prefs; },
    home: async () => ({ mode: 'watch', noFlashActive: false, noFlashAvailable: true, settingsKey: { available: false, on: false }, inputKey: { available: false, on: false }, piccap: false }),
    setHome: async () => {},
    apps: async () => [],
    tvApps: async () => [],
    accounts: () => ({ stremio: {}, trakt: {}, jellyfin: {}, plex: {}, emby: {}, tmdb: {}, youtube: {}, stremioOrigin: {} }),
    version: '1.0.0',
    elevated: () => true,
    isOled: () => false
  });
  const pages = (await settings.state()).pages;
  const display = pages.find((p) => p.id === 'display');
  assert.equal(display.name, 'Display');
  assert.equal(display.rows.some((r) => r.id === 'pixelShift'), false);
  assert.equal(display.rows.some((r) => r.id === 'screensaver'), true);
});

test('homesuppress: closes stock Home safely only when all guards hold', async () => {
  const killed = [];
  const baseDeps = {
    luna: async () => ({
      running: [
        { id: 'com.github.macsimboho.homemax', processid: '15247' },
        { id: 'com.webos.app.home', processid: '9775' }
      ]
    }),
    log: () => {},
    readConfig: () => ({ prefs: {} }),
    isRoot: () => true,
    homeChooser: { installed: () => true },
    foreground: () => 'com.github.macsimboho.homemax',
    killPid: (pid, sig) => killed.push({ pid, sig }),
    readChoice: () => 'com.github.macsimboho.homemax',
    readCmdline: (pid) => (pid === 9775 ? '/usr/bin/com.webos.app.home' : '')
  };

  // Refuses if Home Chooser choice isn't Home+
  let hs = createHomeSuppress(Object.assign({}, baseDeps, { readChoice: () => 'com.webos.app.home' }));
  assert.equal((await hs.checkOnce(true)).reason, 'not-owner');
  assert.equal(killed.length, 0);

  // Refuses if stock Home is foregrounded
  hs = createHomeSuppress(Object.assign({}, baseDeps, { foreground: () => 'com.webos.app.home' }));
  assert.equal((await hs.checkOnce(true)).reason, 'stock-foreground');
  assert.equal(killed.length, 0);

  // Refuses if Home+ isn't running
  hs = createHomeSuppress(Object.assign({}, baseDeps, { luna: async () => ({ running: [{ id: 'com.webos.app.home', processid: '9775' }] }) }));
  assert.equal((await hs.checkOnce(true)).reason, 'homeplus-not-running');
  assert.equal(killed.length, 0);

  // Refuses if PID cmdline doesn't match
  hs = createHomeSuppress(Object.assign({}, baseDeps, { readCmdline: () => '/usr/bin/other' }));
  assert.equal((await hs.checkOnce(true)).reason, 'pid-mismatch');
  assert.equal(killed.length, 0);

  // Sends SIGTERM when all safety guards pass
  hs = createHomeSuppress(baseDeps);
  const res = await hs.checkOnce(true);
  assert.equal(res.closed, true);
  assert.deepEqual(killed, [{ pid: 9775, sig: 'SIGTERM' }]);

  // Refuses when Home Chooser home-gate is bind-mounted over stock Home
  hs = createHomeSuppress(Object.assign({}, baseDeps, { homeGateMounted: () => true }));
  assert.equal((await hs.checkOnce(true)).reason, 'home-gate-active');

  // Stops killing if sam immediately respawns stock Home repeatedly
  let pidSeq = 1001;
  const loopKills = [];
  hs = createHomeSuppress(Object.assign({}, baseDeps, {
    luna: async () => ({
      running: [
        { id: 'com.github.macsimboho.homemax', processid: '15247' },
        { id: 'com.webos.app.home', processid: String(pidSeq) }
      ]
    }),
    readCmdline: () => '/usr/bin/com.webos.app.home',
    killPid: (pid, sig) => loopKills.push({ pid, sig })
  }));
  assert.equal((await hs.checkOnce(true)).closed, true);
  pidSeq = 1002;
  assert.equal((await hs.checkOnce(true)).closed, true);
  pidSeq = 1003;
  assert.equal((await hs.checkOnce(true)).reason, 'sam-relaunching');
  assert.equal(loopKills.length, 2);
});

test('sysinfo: reports summary and closes safe background apps via clearMemory', async () => {
  const closedIds = [];
  let hsCalls = 0;
  let avail = 310;
  const sys = createSysInfo({
    luna: async (uri, params) => {
      if (uri.endsWith('/running')) {
        return {
          running: [
            { id: 'com.github.macsimboho.homemax' },
            { id: 'com.webos.app.home' },
            { id: 'com.webos.app.hdmi1' },
            { id: 'youtube.leanback.v4' },
            { id: 'netflix' }
          ]
        };
      }
      if (uri.endsWith('/closeByAppId')) {
        closedIds.push(params.id);
        avail += 45;
        return { returnValue: true };
      }
      return { returnValue: true };
    },
    log: () => {},
    device: () => ({ modelName: '43UP77006LB' }),
    foreground: () => 'youtube.leanback.v4',
    homeSuppress: { checkOnce: async () => { hsCalls++; return { closed: true }; } },
    readMem: () => ({ availMb: avail, totalMb: 1071, swapUsedMb: 120, swapTotalMb: 512 }),
    readDisk: async () => ({ freeMb: 850, totalMb: 1200 })
  });

  const s = await sys.summary();
  assert.equal(s.model, '43UP77006LB');
  assert.equal(s.availMb, 310);
  assert.equal(s.diskFreeMb, 850);

  const cleared = await sys.clearMemory();
  assert.equal(cleared.returnValue, true);
  assert.deepEqual(closedIds, ['netflix']);
  assert.equal(hsCalls, 1);
  assert.equal(cleared.closed, 2);
  assert.equal(cleared.freedMb, 45);

  const tile = await sys.control.read();
  assert.equal(tile.value, '355 MB free');
});

test('systrim: trims safe services + airplay by default only on root, and toggles cleanly', async () => {
  const cmds = [];
  const closed = [];
  const baseDeps = {
    luna: async (uri, params) => {
      if (uri.endsWith('/running')) return { running: [{ id: 'airplay', webprocessid: '9833' }] };
      closed.push({ uri, params });
      return { returnValue: true };
    },
    log: () => {},
    readConfig: () => ({ prefs: {} }),
    foreground: () => 'com.github.macsimboho.homemax',
    exec: async (bin, args) => { cmds.push([bin].concat(args)); return { ok: true, code: 0 }; }
  };

  const nonRoot = createSysTrim(Object.assign({}, baseDeps, { isRoot: () => false }));
  assert.equal((await nonRoot.applyAll()).reason, 'not-root');
  assert.equal(cmds.length, 0);

  const root = createSysTrim(Object.assign({}, baseDeps, { isRoot: () => true }));
  const res = await root.applyAll(null);
  assert.equal(res.applied, true);
  assert.equal(res.trimSystem, true);
  assert.equal(res.bgAirplay, false);
  assert.equal(res.bgEpg, true);
  assert.equal(res.bgIot, true);
  assert.ok(cmds.some((c) => c[0] === 'systemctl' && c[1] === 'stop' && c.includes('preload-manager.service')));
  assert.ok(cmds.some((c) => c[0] === 'sysctl' && c.includes('vm.swappiness=35') && c.includes('vm.page-cluster=0')));
  assert.ok(cmds.some((c) => c[0] === 'systemctl' && c[1] === 'stop' && c.includes('airplay-adaptor.service')));
  assert.ok(cmds.some((c) => c[0] === 'killall' && c[1] === '-KILL' && c.includes('homekit')));
  assert.ok(cmds.some((c) => c[0] === 'kill' && c[1] === '-KILL' && c[2] === '9833'));
  assert.ok(!cmds.some((c) => c.includes('iepg.service')), 'EPG stays on by default');
  assert.ok(!cmds.some((c) => c.includes('iot-client.service')), 'ThinQ IoT stays on by default');
  assert.ok(closed.some((x) => x.uri.endsWith('/closeByAppId') && x.params.id === 'airplay'));

  cmds.length = 0;
  await root.onPrefChange({ bgAirplay: true, bgEpg: false, bgIot: false, trimSystem: false });
  assert.ok(cmds.some((c) => c[0] === 'systemctl' && c[1] === 'start' && c.includes('airplay-adaptor.service')));
  assert.ok(cmds.some((c) => c[0] === 'systemctl' && c[1] === 'stop' && c.includes('iepg.service')));
  assert.ok(cmds.some((c) => c[0] === 'systemctl' && c[1] === 'stop' && c.includes('iot-client.service')));
  assert.ok(cmds.some((c) => c[0] === 'sysctl' && c.includes('vm.swappiness=100')));
});

test('systrim: checkLowRam closes background heavy web apps only when MemAvailable < 160 MB', async () => {
  const closed = [];
  let avail = 120 * 1024;
  let ts = 100000;
  const st = require('../service/systrim')({
    isRoot: () => true,
    readConfig: () => ({ prefs: { trimSystem: true } }),
    foreground: () => 'org.jellyfin.webos',
    memAvailableKb: () => avail,
    now: () => ts,
    log: () => {},
    luna: async (uri, params) => {
      if (uri.endsWith('/running')) return { running: [{ id: 'org.jellyfin.webos' }, { id: 'youtube.leanback.v4' }, { id: 'com.github.macsimboho.homemax' }] };
      if (uri.endsWith('/closeByAppId')) closed.push(params.id);
      return { returnValue: true };
    }
  });
  const res = await st.checkLowRam();
  assert.deepEqual(res.closed, ['youtube.leanback.v4'], 'never closes foreground app or Home Max');
  assert.deepEqual(closed, ['youtube.leanback.v4']);
  ts += 10000;
  assert.deepEqual((await st.checkLowRam()).closed, [], 'cooldown prevents repeat closing');
  ts += 100000;
  avail = 260 * 1024;
  assert.deepEqual((await st.checkLowRam()).closed, [], 'no-op when plenty of RAM');
});

test('tvstatus: filters USB drives, paired BT audio, and notifications + connectBt', async () => {
  const calls = [];
  const st = createTvStatus({
    log: () => {},
    luna: async (uri, params) => {
      calls.push({ uri, params });
      if (uri.endsWith('/listDevices')) {
        return {
          devices: [
            { deviceId: 'INTERNAL_STORAGE_CAMERA', deviceType: 'internal camera', deviceName: 'cam' },
            { deviceId: 'USB_1', deviceType: 'usb', deviceName: 'KINGSTON', deviceUri: '/tmp/usb/sda1' }
          ]
        };
      }
      if (uri.endsWith('/device/getStatus')) {
        return {
          devices: [
            { name: 'LGE MR21', address: 'b0:4b:bf:88:aa:ff', typeOfDevice: 'ble', paired: true, connectedProfiles: ['hid'] },
            { name: 'HD 350BT', address: '00:1b:66:f6:45:4f', typeOfDevice: 'bredr', paired: true, connectedProfiles: ['a2dp'] },
            { name: 'JBL JR POP', address: '28:37:13:09:65:9c', typeOfDevice: 'bredr', paired: true, connectedProfiles: [] }
          ]
        };
      }
      if (uri.endsWith('/getNotification')) return { notifications: [{ id: '1', title: 'USB Connected', message: 'Ready' }] };
      return { returnValue: true };
    }
  });
  const s = await st.summary();
  assert.equal(s.usb.length, 1);
  assert.equal(s.usb[0].name, 'KINGSTON');
  assert.equal(s.bt.length, 2, 'excludes LGE MR21 BLE remote');
  assert.equal(s.btConnected.length, 1);
  assert.equal(s.btConnected[0].name, 'HD 350BT');
  assert.equal(s.notifCount, 1);

  const c = await st.connectBt('28:37:13:09:65:9c', true);
  assert.equal(c.returnValue, true);
  assert.deepEqual(calls[calls.length - 1], { uri: 'luna://com.webos.service.bluetooth2/a2dp/connect', params: { address: '28:37:13:09:65:9c' } });
});

test('search: matches installed apps + tmdb titles and serves phone keyboard QR', async (t) => {
  const launched = [];
  const sr = createSearch({
    apps: async () => [
      { id: 'youtube.leanback.v4', title: 'YouTube AdFree' },
      { id: 'com.tbsniller.smarttwitchwebostv.hls', title: 'SmartTwitch' },
      { id: 'org.jellyfin.webos', title: 'Jellyfin' }
    ],
    tmdb: { search: async (q) => (q === 'you' ? [{ id: '42', title: 'You', kind: 'TV', meta: 'TV · 2018' }] : []) },
    settingsPages: async () => [{
      id: 'system', name: 'System & Memory', rows: [
        { id: 'bgAirplay', label: 'Disable AirPlay', desc: 'Stops background AirPlay' }
      ]
    }],
    openApp: async (id, params) => { launched.push({ id, params }); return { returnValue: true }; },
    log: () => {},
    lan: () => '127.0.0.1'
  });
  const res = await sr.runQuery('you');
  assert.equal(res.apps[0].id, 'youtube.leanback.v4');
  assert.equal(res.titles[0].title, 'You');
  const setRes = await sr.runQuery('airplay');
  assert.equal(setRes.settings[0].pageId, 'system');
  assert.equal(setRes.settings[0].rowIndex, 0);
  assert.equal(setRes.settings[0].title, 'Disable AirPlay');

  const qrInfo = await sr.open();
  t.after(() => sr.close());
  assert.equal(qrInfo.open, true);
  assert.ok(sr.qrPng().length > 100);
  const ytPost = await new Promise((resolve, reject) => {
    const req = require('http').request(require('../service/net').requestOptions(qrInfo.url + 'youtube', { method: 'POST', headers: { 'Content-Type': 'application/json' } }), (r) => {
      let b = ''; r.on('data', (d) => b += d); r.on('end', () => resolve({ status: r.statusCode, body: b }));
    });
    req.on('error', reject);
    req.end(JSON.stringify({ q: 'Inception' }));
  });
  assert.equal(ytPost.status, 200);
  assert.deepEqual(launched, [{ id: 'youtube.leanback.v4', params: { target: { intent: 'SearchContent', intentParam: 'Inception' } } }]);
});

/* Control Center: the TV's quick controls, like tvOS's: power, screen off, sound
 * output, sleep timer, picture and inputs, through webOS's own services (this service
 * runs as root). Which controls it shows, in what order and size, is yours to change
 * (like iOS 18's): the catalogue is below, and the list is `controlCenter` in
 * config.json. Every action is also the luna method `control`, so LG Input Hook can
 * put one on a remote button.
 */
'use strict';

const { tr, tn } = require('./lang');

const POWER = 'luna://com.webos.service.tvpower/power';
const SETTINGS = 'luna://com.webos.settingsservice';
// The sleep timer that turns the TV off (what LG's Quick Settings use; the time/sleepTimer
// setting doesn't start it), in LG's steps
const TIMER = 'luna://com.webos.service.tvReservationAgent/timer/sleep';
const SLEEP = ['off', '30', '60', '90', '120', '180', '240'];
const SLEEP_NAMES = { '60': tn('1 hr'), '90': tn('1.5 hr'), '120': tn('2 hr'), '180': tn('3 hr'), '240': tn('4 hr') };
// Sound switches between the TV's speakers and HDMI ARC (always: with the output on the speakers,
// webOS stops reporting an ARC device that's asleep, and switching to ARC wakes it over CEC)
const TOGGLE = ['tv_speaker', 'external_arc'];
const OUTPUT_NAMES = {
  tv_speaker: tn('TV Speakers'), tv_speakerbar: tn('TV Speakers'), external_arc: 'HDMI ARC', external_optical: tn('Optical'),
  bt_soundbar: 'Bluetooth', wisa_speaker: tn('WiSA Speakers'), mobile_phone: tn('Phone'), lineout: tn('Line Out'),
  builtin_soundbar: tn('Soundbar'), headphone: tn('Headphones')
};

// LG's names for its picture modes (its Quick Settings' strings); SDR, HDR and Dolby Vision
// content each have their own ids
const PICTURE_NAMES = {
  normal: tn('Standard'), hdrStandard: tn('Standard'), dolbyHdrStandard: tn('Standard'),
  vivid: tn('Vivid'), hdrVivid: tn('Vivid'), dolbyHdrVivid: tn('Vivid'),
  eco: tn('Eco'), hdrEco: tn('Eco'),
  cinema: tn('Cinema'), hdrCinema: tn('Cinema'), hdrCinemaBright: tn('Cinema Home'), dolbyHdrCinemaBright: tn('Cinema Home'),
  sports: tn('Sports'), photo: tn('Photo'),
  game: tn('Game Optimizer'), hdrGame: tn('Game Optimizer'), dolbyHdrGame: tn('Game Optimizer'),
  filmMaker: tn('Filmmaker Mode'), hdrFilmMaker: tn('Filmmaker Mode'), dolbyHdrCinema: tn('Filmmaker Mode'),
  expert1: tn('Expert (Bright)'), expert2: tn('Expert (Dark)'),
  personalized: tn('Personalized'), hdrPersonalized: tn('Personalized'), dolbyHdrPersonalized: tn('Personalized')
};

// the other TV settings a control can step through, by LG's names (its Quick Settings' strings)
const SOUND_MODES = { aiSoundPlus: tn('AI Sound Pro'), aiSound: tn('AI Sound'), standard: tn('Standard'), movie: tn('Cinema'), news: tn('Clear Voice'),
  sports: tn('Sports'), music: tn('Music'), game: tn('Game') };
const ENERGY = { auto: tn('Auto'), off: tn('Off'), min: tn('Minimum'), med: tn('Medium'), max: tn('Maximum') };
const ASPECT_RATIOS = {
  '16x9': '16:9', original: tn('Original'), full_wide: tn('Full Wide'), '4x3': '4:3', '14x9': '14:9',
  zoom: tn('Zoom'), zoom2: tn('Zoom 2'), cinema_zoom: tn('Cinema Zoom'), just_scan: tn('Just Scan'),
  vertical_zoom: tn('Vertical Zoom'), all_direction_zoom: tn('All-Direction Zoom')
};
const ON_OFF = { on: tn('On'), off: tn('Off') };
const BRIGHTNESS = [20, 40, 60, 80, 100]; /* OLED Pixel Brightness, 0-100: the levels it steps through */

// Sizes: Small is 1x1 round, Wide 2x1 horizontal, Tall 1x2 vertical, Large 2x2 square. The launcher places
// them in order on a grid four units wide; the service only caps the list.
const UNITS = { small: 1, wide: 2, tall: 2, large: 4 };
const MAX_UNITS = 28;
const DEFAULT_LAYOUT = [['power', 'large'], ['network', 'wide'], ['screenOff', 'wide'], ['sound', 'wide'], ['sleepTimer', 'wide'],
  ['pictureMode', 'wide'], ['eyeComfort', 'wide'], ['energySaving', 'wide'], ['aspectRatio', 'wide'], ['clearRam', 'wide'], ['lgQuickSettings', 'wide'],
  ['recents', 'small'], ['settings', 'small']].map(([id, size]) => ({ id, size }));

/* extra: more catalogue entries ({ id, title, short, kind, icon, group, sizes, available(), read(), run() }),
 * like ambient.js's. short: a name for the tile, when the whole one doesn't fit a Wide tile (the
 * gallery and a control's options use the whole one: its `name`) */
module.exports = function createControl({ luna, log, readConfig = () => ({}), writeConfig = () => {}, extra = [], openQuickSettings, isOled = () => false } = {}) {
  // the other outputs this TV has used (Optical, Bluetooth...), so Sound can switch back to them
  const used = new Set(readConfig().soundOutputs || []);
  let lastEyeComfort = ''; /* fallback when a TV writes eyeComfortMode but omits it on getSystemSettings */
  let eyeReadMode = ''; /* remembered read path: 'bundled' | 'solo' | 'dim' | 'writeOnly' */
  let liveTvAt = 0, liveTvPresent = false;
  const LIVETV_TTL_MS = 5 * 60 * 1000;
  function parseEyeComfort(v) {
    if (v === true || v === 1) return 'on';
    if (v === false || v === 0) return 'off';
    if (typeof v === 'string') {
      const s = v.trim().toLowerCase();
      if (s === 'on' || s === 'true' || s === '1') return 'on';
      if (s === 'off' || s === 'false' || s === '0') return 'off';
    }
    return '';
  }
  async function readEyeComfort(fromPic) {
    let parsed = parseEyeComfort(fromPic);
    if (parsed) { eyeReadMode = 'bundled'; lastEyeComfort = parsed; return parsed; }
    if (eyeReadMode === 'writeOnly') return lastEyeComfort;
    if (eyeReadMode !== 'dim') {
      // Query alone (some webOS 6 builds omit eyeComfortMode when bundled with pictureMode)
      const solo = await settings('picture', ['eyeComfortMode']);
      parsed = parseEyeComfort(solo.eyeComfortMode);
      if (parsed) { eyeReadMode = 'solo'; lastEyeComfort = parsed; return parsed; }
    }
    // Try with 2D dimension (some webOS 6 picture keys require dimension on read)
    const dim = await luna(`${SETTINGS}/getSystemSettings`, { category: 'picture', dimension: { _3dStatus: '2d' }, keys: ['eyeComfortMode'] });
    parsed = parseEyeComfort(dim && dim.settings && dim.settings.eyeComfortMode);
    if (parsed) { eyeReadMode = 'dim'; lastEyeComfort = parsed; return parsed; }
    eyeReadMode = 'writeOnly';
    return lastEyeComfort;
  }
  function remember(out) {
    if (!out || TOGGLE.includes(out) || !OUTPUT_NAMES[out] || used.has(out)) return;
    used.add(out);
    const cfg = readConfig();
    cfg.soundOutputs = [...used];
    writeConfig(cfg);
  }

  async function settings(category, keys) {
    const r = await luna(`${SETTINGS}/getSystemSettings`, { category, keys });
    if (!r || (r.returnValue === false && !r.settings)) log('control: getSystemSettings', category, keys.join(','), 'failed:', r && r.errorText ? r.errorText : JSON.stringify(r));
    return (r && r.settings) || {}; /* a key this TV doesn't have fails the call but not the others */
  }

  // how webOS describes a setting: the values it offers now (visible and active, as LG's Quick
  // Settings list them), or its range; whether it can be changed now (HDR settings can't while
  // SDR plays); null when this TV doesn't have it. descCache deduplicates calls within a single state() pass.
  async function describe(category, key, descCache) {
    const id = `${category}:${key}`;
    if (descCache && descCache.has(id)) return descCache.get(id);
    const p = luna(`${SETTINGS}/getSystemSettingDesc`, { category, keys: [key] }).then((r) => {
      const d = r && r.returnValue !== false && r.results && r.results[0];
      if (!d) return null;
      const v = d.values || {};
      return { values: (v.arrayExt || []).filter((m) => m.visible && m.active).map((m) => m.value), range: v.range || null,
        usable: !(d.ui && d.ui.active === false) };
    });
    if (descCache) descCache.set(id, p);
    return p;
  }

  // minutes until the sleep timer turns the TV off (0: it's off), and its step (LG shows the
  // step it's within: 47 minutes left is the 60-minute timer)
  async function sleepLeft() {
    const r = await luna(`${TIMER}/getRemainTime`, {});
    return r && r.returnValue !== false ? (Number(r.sleepTimeMinute) || 0) + (Number(r.sleepTimeSecond) || 0) / 60 : 0;
  }
  // the picture modes LG offers for what's on now (as its Quick Settings list them)
  async function pictureModes(descCache) {
    const d = await describe('picture', 'pictureMode', descCache);
    return ((d && d.values) || []).map((id) => ({ id, label: tr(PICTURE_NAMES[id] || id) }));
  }
  const sleepStep = (left) => (left > 0 ? SLEEP.find((m) => m !== 'off' && left <= Number(m)) || '240' : 'off');

  // the inputs: Live TV, then LG's names for the HDMI ports (a CEC device's, like
  // "HW-Q990F") and what's behind them ("PS5"). Live TV presence is cached to avoid
  // fetching the full app list on every Control Center open and tap.
  async function hasLiveTv() {
    const now = Date.now();
    if (liveTvAt && now - liveTvAt < LIVETV_TTL_MS) return liveTvPresent;
    const apps = await luna('luna://com.webos.applicationManager/listApps', {});
    liveTvPresent = ((apps && apps.apps) || []).some((a) => a.id === 'com.webos.app.livetv');
    if (apps && apps.returnValue !== false) liveTvAt = now;
    return liveTvPresent;
  }
  async function inputs() {
    const [r, live, fg] = await Promise.all([
      luna('luna://com.webos.service.eim/getAllInputStatus', {}),
      hasLiveTv(),
      luna('luna://com.webos.applicationManager/getForegroundAppInfo', {})
    ]);
    const frontApp = (fg && fg.appId) || '';
    const prefs = readConfig().prefs || {};
    const iconsMap = (prefs.inputIcons && typeof prefs.inputIcons === 'object') ? prefs.inputIcons : {};
    const labelsMap = (prefs.inputLabels && typeof prefs.inputLabels === 'object') ? prefs.inputLabels : {};
    const showDevice = prefs.inputDeviceInfo !== false;
    const list = ((r && r.devices) || []).filter((d) => d.appId).map((d) => {
      const rawLabel = d.label || d.id;
      const custom = typeof labelsMap[d.appId] === 'string' && labelsMap[d.appId].trim() ? labelsMap[d.appId].trim() : '';
      const label = custom || rawLabel;
      let device = '';
      if (showDevice) {
        const cand = d.spdProductDescription || (custom && rawLabel !== custom ? rawLabel : '');
        const cl = label.trim().toLowerCase();
        const cd = cand ? String(cand).trim().toLowerCase() : '';
        if (cd && cd !== cl && !(custom && (cd.indexOf(cl) === 0 || cl.indexOf(cd) === 0))) {
          device = String(cand).trim();
        }
      }
      return {
        appId: d.appId, label,
        device,
        plugged: !!d.hdmiPlugIn,
        active: d.appId === frontApp,
        icon: typeof iconsMap[d.appId] === 'string' && iconsMap[d.appId] ? iconsMap[d.appId] : 'default'
      };
    });
    if (live) {
      const liveRaw = tr('TV');
      const liveCustom = typeof labelsMap['com.webos.app.livetv'] === 'string' && labelsMap['com.webos.app.livetv'].trim()
        ? labelsMap['com.webos.app.livetv'].trim() : '';
      const liveLabel = liveCustom || liveRaw;
      list.push({
        appId: 'com.webos.app.livetv', label: liveLabel,
        device: (showDevice && liveCustom && liveCustom.toLowerCase() !== liveRaw.toLowerCase()) ? liveRaw : '',
        plugged: true,
        active: frontApp === 'com.webos.app.livetv',
        icon: typeof iconsMap['com.webos.app.livetv'] === 'string' && iconsMap['com.webos.app.livetv'] ? iconsMap['com.webos.app.livetv'] : 'default'
      });
    }
    return { list };
  }

  const next = (list, cur) => list[(list.indexOf(cur) + 1) % list.length];

  // webOS answers a refusal with returnValue false: that's an error, so the launcher says so
  function ok(r) {
    if (!r || r.returnValue === false) throw new Error((r && r.errorText) || "the TV didn't answer");
    return r;
  }

  // A control over one TV setting: OK steps through the values the TV offers (and wraps), or turns a
  // switch on and off. names: LG's names for the values; steps: for a range, the levels it steps
  // through; order: when given, keep and step only through those values in that order; off: the value
  // that means it's off, for one that's on or off (tvOS shows which).
  function setting(category, key, { names = {}, steps = null, kind = 'stepper', skip = [], order = null, off } = {}) {
    return {
      kind,
      available: async (descCache) => !!(await describe(category, key, descCache)),
      read: async (descCache, prefetched) => {
        const have = prefetched && prefetched[category] && prefetched[category][key] !== undefined;
        const [d, s] = await Promise.all([
          describe(category, key, descCache),
          have ? Promise.resolve(prefetched[category]) : settings(category, [key])
        ]);
        const v = s[key];
        if (!d || v === undefined) {
          if (key === 'energySaving') log('control: energySaving unavailable', !d ? 'no-desc' : 'no-value');
          return { available: false };
        }
        if (!d.usable && key === 'energySaving') log('control: energySaving locked by current mode');
        return { available: d.usable, value: tr(names[v] || String(v)), on: off === undefined ? null : v !== off };
      },
      run: async () => {
        const d = await describe(category, key);
        if (!d || !d.usable) throw new Error(`${key} can't be changed now`);
        const cur = (await settings(category, [key]))[key];
        let v;
        if (steps) v = steps.find((n) => n > Number(cur)) || steps[0]; /* a value in between goes up to the next level */
        else {
          const values = order ? order.filter((x) => d.values.includes(x)) : d.values.filter((x) => !skip.includes(x));
          if (!values.length) throw new Error(`the TV offers no ${key} now`);
          v = next(values, cur);
        }
        ok(await luna(`${SETTINGS}/setSystemSettings`, { category, settings: { [key]: v } }));
        if (category === 'picture' && key === 'energySaving' && !isOled() && v !== 'off') {
          /* Energy Saving caps brightness relative to backlight: restore backlight to 100 so auto/max visibly work */
          await luna(`${SETTINGS}/setSystemSettings`, { category: 'picture', settings: { backlight: 100 } }).catch(() => null);
        }
        log('control:', key, v);
      }
    };
  }

  // The catalogue: everything that can be placed. kind: action (does something), opens
  // (somewhere), list (a list to choose from), stepper (OK goes to the next value), switch.
  // The built-in ones are read with the panel's state; the rest read themselves.
  const always = async () => true;
  const CATALOG = [
    { id: 'power', title: tn('Power Off'), kind: 'action', icon: 'power', group: tn('TV'), sizes: ['large', 'wide', 'tall', 'small'], available: always },
    { id: 'screenOff', title: tn('Screen Off'), kind: 'action', icon: 'screenOff', group: tn('TV'), sizes: ['wide', 'tall', 'large', 'small'], available: always },
    { id: 'network', title: tn('Wi-Fi'), kind: 'opens', icon: 'wifi', group: tn('TV'), sizes: ['wide'], available: always },
    { id: 'sleepTimer', title: tn('Sleep Timer'), kind: 'stepper', icon: 'timer', group: tn('TV'), sizes: ['wide', 'tall', 'large', 'small'], available: always,
      run: () => act('sleepTimer', 'next') },
    { id: 'lgQuickSettings', title: tn('LG Quick Settings'), short: tn('Quick Settings'), kind: 'action', icon: 'controls', group: tn('TV'), sizes: ['wide', 'tall', 'large', 'small'], available: always },
    { id: 'lgSettings', title: tn('All Settings'), short: tn('All Settings'), kind: 'action', icon: 'tv', group: tn('TV'), sizes: ['wide', 'tall', 'large', 'small'], available: always },
    { id: 'inputs', title: tn('Inputs'), kind: 'list', icon: 'input', group: tn('TV'), sizes: ['small'], available: always },
    { id: 'pictureMode', title: tn('Picture'), kind: 'list', icon: 'picture', group: tn('Picture & Sound'), sizes: ['wide', 'tall', 'large', 'small'], available: always },
    { id: 'eyeComfort', title: tn('Eye Comfort'), kind: 'switch', icon: 'eye', group: tn('Picture & Sound'), sizes: ['wide', 'tall', 'large', 'small'], available: always,
      run: () => act('eyeComfort', 'next') },
    { id: 'sound', title: tn('Sound'), kind: 'stepper', icon: 'sound', group: tn('Picture & Sound'), sizes: ['wide', 'tall', 'small'], available: always,
      run: () => act('sound', 'next') },
    Object.assign({ id: 'soundMode', title: tn('Sound Mode'), icon: 'soundMode', group: tn('Picture & Sound'), sizes: ['wide', 'tall', 'large', 'small'] },
      setting('sound', 'soundMode', { names: SOUND_MODES })),
    { id: 'brightness',
      get title() { return isOled() ? tn('OLED Brightness') : tn('Backlight'); },
      short: tn('Brightness'), kind: 'slider', icon: 'brightness', group: tn('Picture & Sound'), sizes: ['wide', 'tall', 'large', 'small'],
      available: (d) => setting('picture', isOled() ? 'oledLight' : 'backlight', { steps: BRIGHTNESS }).available(d),
      read: async (d, p) => {
        const key = isOled() ? 'oledLight' : 'backlight';
        const s = await setting('picture', key, { steps: BRIGHTNESS }).read(d, p);
        const es = !isOled() && ((p && p.picture && p.picture.energySaving) || (await settings('picture', ['energySaving'])).energySaving);
        if (!isOled() && es && es !== 'off') {
          return Object.assign({}, s, { value: tr(ENERGY[es] || String(es)), percent: -1, min: 0, max: 100, step: 5, on: null, blockedBy: 'energySaving' });
        }
        const pct = Number.parseInt(String(s.value || '').replace('%', ''), 10);
        const clamped = Number.isFinite(pct) ? Math.max(0, Math.min(100, pct)) : -1;
        return Object.assign({}, s, { value: clamped >= 0 ? tr('%d%%', clamped) : s.value, percent: clamped, min: 0, max: 100, step: 5, on: null, blockedBy: '' });
      },
      run: () => setting('picture', isOled() ? 'oledLight' : 'backlight', { steps: BRIGHTNESS }).run() },
    Object.assign({ id: 'energySaving', title: tn('Energy Saving'), icon: 'energy', group: tn('Picture & Sound'), sizes: ['wide', 'tall', 'large', 'small'] },
      setting('picture', 'energySaving', { names: ENERGY, order: ['off', 'auto', 'max'], off: 'off' })), /* Off -> Auto -> Max */
    Object.assign({ id: 'aspectRatio', title: tn('Aspect Ratio'), icon: 'tv', group: tn('Picture & Sound'), sizes: ['wide', 'tall', 'large', 'small'] },
      setting('picture', 'aspectRatio', { names: ASPECT_RATIOS })),
    Object.assign({ id: 'gameOptimizer', title: tn('Game Optimizer'), icon: 'game', group: tn('Picture & Sound'), sizes: ['wide', 'tall', 'large', 'small'] },
      setting('other', 'gameOptimization', { names: ON_OFF, kind: 'switch', off: 'off' })),
    Object.assign({ id: 'toneMapping', title: tn('Dynamic Tone Mapping'), short: tn('Tone Map'), icon: 'hdr', group: tn('Picture & Sound'), sizes: ['wide', 'tall', 'large', 'small'] },
      setting('picture', 'hdrDynamicToneMapping', { names: { on: tn('On'), off: tn('Off'), HGIG: 'HGIG' }, off: 'off' })),
    ...extra,
    { id: 'recents', title: tn('Recents'), kind: 'opens', icon: 'recents', group: 'Home Max', sizes: ['small'], available: always },
    { id: 'accessibility', title: tn('Accessibility'), kind: 'opens', icon: 'access', group: 'Home Max', sizes: ['small'], available: always },
    { id: 'settings', title: tn('Settings'), kind: 'opens', icon: 'settings', group: 'Home Max', sizes: ['small'], available: always, pinned: true }
  ];
  const byId = new Map(CATALOG.map((e) => [e.id, e]));

  // A list as saved, made one the launcher can show: unknown and repeated controls dropped, a size
  // a control doesn't have made its first, Settings (the only way into Settings) put back, capped.
  function clean(list) {
    const seen = new Set(), out = [];
    let units = 0;
    for (const c of Array.isArray(list) ? list : []) {
      const e = c && byId.get(c.id);
      if (!e || seen.has(e.id)) continue;
      const size = e.sizes.includes(c.size) ? c.size : e.sizes[0];
      if (units + UNITS[size] + (e.id === 'settings' || seen.has('settings') ? 0 : 1) > MAX_UNITS) continue; /* room kept for Settings */
      seen.add(e.id);
      out.push({ id: e.id, size });
      units += UNITS[size];
    }
    if (!out.length) return DEFAULT_LAYOUT.map((c) => Object.assign({}, c));
    if (!seen.has('settings')) out.push({ id: 'settings', size: 'small' });
    return out;
  }
  const layout = () => clean(readConfig().controlCenter || DEFAULT_LAYOUT);

  async function state() {
    const placed = layout();
    const descCache = new Map();
    const [net, sound, left, inp, pic, modes, avail] = await Promise.all([
      luna('luna://com.webos.service.connectionmanager/getStatus', {}),
      settings('sound', ['soundOutput', 'eArcSupport']), sleepLeft(), inputs(),
      settings('picture', ['pictureMode', 'eyeComfortMode', 'energySaving', 'aspectRatio']), pictureModes(descCache),
      Promise.all(CATALOG.map((e) => e.available(descCache).catch(() => false)))
    ]);
    const output = sound.soundOutput;
    const wifi = net && net.wifi && net.wifi.state === 'connected' ? net.wifi.ssid || net.wifi.displayName || tr('Wi-Fi') : '';
    const wired = !!(net && net.wired && net.wired.state === 'connected');
    remember(output);
    const outputs = [...new Set([...TOGGLE, ...used])];
    const eyeComfort = await readEyeComfort(pic.eyeComfortMode);
    const st = {
      network: wifi ? { kind: 'wifi', name: wifi } : { kind: wired ? 'wired' : 'none', name: wired ? tr('Connected') : tr('Not Connected') },
      sound: { output: output || '', label: output === 'external_arc' && sound.eArcSupport === 'on' ? 'HDMI eARC' : output ? tr(OUTPUT_NAMES[output] || output) : '', outputs },
      sleepTimer: left > 0 ? String(Math.ceil(left)) : 'off', /* minutes left */
      picture: { mode: pic.pictureMode || '', label: pic.pictureMode ? tr(PICTURE_NAMES[pic.pictureMode] || pic.pictureMode) : '', modes },
      eyeComfort,
      inputs: inp.list
    };
    // the built-in controls' lines, from the state above. on: whether what it shows is on
    // (connected, a timer set, a sound system playing), for those that can be off
    const builtin = {
      network: { title: st.network.kind === 'wired' ? tr('Ethernet') : st.network.kind === 'wifi' ? tr('Wi-Fi') : tr('Network'),
        icon: st.network.kind === 'wired' ? 'ethernet' : 'wifi', value: st.network.name, on: st.network.kind !== 'none' },
      sleepTimer: { value: st.sleepTimer === 'off' ? tr('Off') : SLEEP_NAMES[st.sleepTimer] ? tr(SLEEP_NAMES[st.sleepTimer]) : tr('%d min', st.sleepTimer), on: st.sleepTimer !== 'off' },
      sound: { value: st.sound.label, on: !!output && !output.startsWith('tv_speaker') },
      pictureMode: { value: st.picture.label },
      eyeComfort: { value: st.eyeComfort === 'on' ? tr('On') : tr('Off'), on: st.eyeComfort === 'on' }
    };
    // what each placed control shows (only those are read: one call each, while the panel is open)
    const prefetched = { picture: pic, sound };
    st.controls = await Promise.all(placed.map(async (c) => {
      const e = byId.get(c.id);
      let s = builtin[c.id] || {};
      if (e.read) s = await e.read(descCache, prefetched).catch((err) => { log('control:', c.id, err.message); return { available: false }; });
      const available = avail[CATALOG.indexOf(e)] && s.available !== false;
      const name = s.title || tr(e.title); /* (a network's is what it is: Wi-Fi, Ethernet) */
      return Object.assign({ id: c.id, size: c.size, kind: e.kind, icon: e.icon, value: '', on: null }, s,
        { title: e.short ? tr(e.short) : name, name, available, value: available ? s.value || '' : tr('Not Available') });
    }));
    // the gallery: everything that works on this TV, and whether it's placed
    const savedSizes = (readConfig().controlSizes && typeof readConfig().controlSizes === 'object') ? readConfig().controlSizes : {};
    st.catalog = CATALOG.map((e, i) => {
      const placedItem = placed.find((c) => c.id === e.id);
      const saved = (placedItem && placedItem.size) || (savedSizes[e.id] && e.sizes.includes(savedSizes[e.id]) ? savedSizes[e.id] : '');
      return { id: e.id, title: tr(e.title), kind: e.kind, icon: e.icon, group: tr(e.group), sizes: e.sizes,
        available: !!avail[i], placed: !!placedItem, pinned: !!e.pinned, savedSize: saved || e.sizes[0] };
    });
    return st;
  }

  // action: powerOff, screenOff, sound (an output, or "next"), sleepTimer (minutes, "off" or
  // "next"), pictureMode (one of the modes on offer now), eyeComfort ("on", "off" or "next"),
  // input (an input's app id); for the panel's own list: run (a control's id: it steps or
  // switches), layout (body.controls: the list to save), reset (back to the default list)
  async function act(action, value, body = {}) {
    switch (action) {
      case 'powerOff':
        return ok(await luna(`${POWER}/powerOff`, { reason: 'remoteKey' }));
      case 'screenOff': /* "active": any key brings the picture back ("passive" can't) */
        return ok(await luna(`${POWER}/turnOffScreen`, { standbyMode: 'active' }));
      case 'lgQuickSettings': {
        const r = openQuickSettings
          ? await openQuickSettings()
          : await luna('luna://com.webos.service.systemUIManager/launch', { appId: 'com.webos.app.quicksettings' });
        if (r && r.returnValue !== false) return r;
        return ok(await luna('luna://com.webos.applicationManager/launch', { id: 'com.webos.app.quicksettings' }));
      }
      case 'lgSettings':
        return ok(await luna('luna://com.webos.applicationManager/launch', { id: 'com.palm.app.settings' }));
      case 'sound': {
        const cur = (await settings('sound', ['soundOutput'])).soundOutput;
        remember(cur);
        const out = value === 'next' ? next([...new Set([...TOGGLE, ...used])], cur) : String(value || '');
        if (!OUTPUT_NAMES[out]) throw new Error(`not a sound output: ${out}`);
        ok(await luna(`${SETTINGS}/setSystemSettings`, { category: 'sound', settings: { soundOutput: out } }));
        return { soundOutput: out };
      }
      case 'sleepTimer': {
        const v = value === 'next' ? next(SLEEP, sleepStep(await sleepLeft())) : String(value || '');
        if (!SLEEP.includes(v)) throw new Error(`the sleep timer is off or ${SLEEP.slice(1).join(', ')} minutes`);
        ok(await luna(`${TIMER}/add`, { sleepTimeMinute: v === 'off' ? 0 : Number(v) }));
        return { sleepTimer: v };
      }
      case 'pictureMode': { /* for what's on now: LG keeps one per input and SDR/HDR/Dolby Vision */
        if (!(await pictureModes()).some((m) => m.id === value)) throw new Error(`not a picture mode the TV offers now: ${value}`);
        ok(await luna(`${SETTINGS}/setSystemSettings`, { category: 'picture', settings: { pictureMode: value } }));
        return { pictureMode: value };
      }
      case 'eyeComfort': {
        const cur = await readEyeComfort();
        const v = value === 'next' ? (cur === 'on' ? 'off' : 'on') : String(value || '');
        if (v !== 'on' && v !== 'off') throw new Error('Eye Comfort is on or off');
        ok(await luna(`${SETTINGS}/setSystemSettings`, { category: 'picture', settings: { eyeComfortMode: v } }));
        lastEyeComfort = v;
        return { eyeComfort: v };
      }
      case 'brightness': {
        const key = isOled() ? 'oledLight' : 'backlight';
        const cur = await settings('picture', [key, 'energySaving']);
        const curVal = Number(cur[key]);
        let target;
        if (value === 'up') target = (Number.isFinite(curVal) ? curVal : 50) + 5;
        else if (value === 'down') target = (Number.isFinite(curVal) ? curVal : 50) - 5;
        else if (value === 'next') target = Number(next(BRIGHTNESS.map(String), BRIGHTNESS.find((n) => n >= curVal) ? String(BRIGHTNESS.find((n) => n >= curVal)) : '100'));
        else target = Number(value);
        if (!Number.isFinite(target)) throw new Error('Backlight is 0 to 100');
        target = Math.max(0, Math.min(100, Math.round(target)));
        const payload = { [key]: target };
        if (!isOled() && cur.energySaving && cur.energySaving !== 'off') payload.energySaving = 'off';
        ok(await luna(`${SETTINGS}/setSystemSettings`, { category: 'picture', settings: payload }));
        return { brightness: target, percent: target };
      }
      case 'input': {
        const inp = await inputs();
        if (!inp.list.some((d) => d.appId === value)) throw new Error(`not an input: ${value}`);
        return ok(await luna('luna://com.webos.applicationManager/launch', { id: value }));
      }
      case 'run': {
        const e = byId.get(String(value || ''));
        if (!e || !e.run) throw new Error(`not a control that steps or switches: ${value}`);
        if (!(await e.available().catch(() => false))) throw new Error(`${e.title} isn't available on this TV`);
        await e.run();
        return { run: e.id };
      }
      case 'layout': {
        const list = clean(body.controls);
        const cfg = readConfig();
        const saved = (cfg.controlSizes && typeof cfg.controlSizes === 'object') ? Object.assign({}, cfg.controlSizes) : {};
        for (const c of list) saved[c.id] = c.size;
        cfg.controlCenter = list;
        cfg.controlSizes = saved;
        writeConfig(cfg);
        return { controls: list };
      }
      case 'reset': {
        const cfg = readConfig();
        delete cfg.controlCenter;
        delete cfg.controlSizes;
        writeConfig(cfg);
        return { controls: layout() };
      }
      default:
        throw new Error(`unknown action: ${action}`);
    }
  }

  return { state, act, layout, clean };
};

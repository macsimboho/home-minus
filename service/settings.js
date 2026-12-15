/* Settings over other apps: the launcher's Settings pages (native/src/settings.c) as data, for the Control
 * Center that opens over what's playing (native/qml/SettingsPanel.qml only draws them). The pages, rows and
 * words are the launcher's: test/qml-sizes.test.js keeps them the same. A row's set() is left out of the
 * answer, so all the panel can do is ask for a row by its id. What can't be done over an app (a sign-in's
 * codes, Hidden Apps, About's QR codes and notices, Remove Home+) opens Home+ on its page.
 *
 * A row's kind: step (OK, Left and Right change it), check (a choice: OK picks it), tint (colours: Left and
 * Right pick one), home (OK opens Home+ on `page`), app (OK opens `app`). A row that `closes` closes the
 * panel once it's done: what it opens comes up under the panel (Home Chooser's question, for Home Button).
 */
'use strict';

const { tr, tn, tag } = require('./lang');

const DIM = [1, 2, 5, 10, -1], OFF = [5, 10, 20, 30, 60, -1]; /* minutes; -1: never */
const DIM_DEFAULT = 2, OFF_DEFAULT = 10; /* home.h: IDLE_DIM_MS, IDLE_OFF_MS */
const DETAILS = [['off', tn('Off')], ['compact', tn('Compact')], ['full', tn('Full')]];
const SCREENSAVERS = [['mystify', tn('Mystify')], ['aurora', tn('Aurora')], ['geometry', tn('Geometry')],
  ['custom', tn('Custom Photos')], ['black', tn('Black Screen')], ['off', tn('Off')]];
const WALLPAPERS = [['default', tn('Default')], ['aurora', tn('Aurora')], ['midnight', tn('Midnight')],
  ['sunset', tn('Sunset')], ['photo', tn('Custom Photo')]];
const WP_DIMS = [0, 25, 45, 65];
const LOOKS = [['default', tn('Default'), tn('Each app’s own colours.')], ['dark', tn('Dark'), tn('Each logo on a dark tile.')],
  ['clear', tn('Clear'), tn('Frosted glass, with white logos.')], ['tinted', tn('Tinted'), tn('Glass in a colour, with the logo in a pale tint of it.')]];
const TINTS = [[tn('Red'), '#ff453a'], [tn('Orange'), '#ff9f0a'], [tn('Yellow'), '#ffd60a'], [tn('Green'), '#30d158'], [tn('Teal'), '#40c8e0'],
  [tn('Blue'), '#0a84ff'], [tn('Indigo'), '#5e5ce6'], [tn('Purple'), '#bf5af2'], [tn('Pink'), '#ff375f'], [tn('Graphite'), '#8e8e93']];
const TINT_DEFAULT = 'Indigo';
const SIZE_NAMES = { small: tn('Small'), wide: tn('Wide'), large: tn('Large') };
const APPS_MS = 10 * 60 * 1000; /* how long a look at the TV's apps is good for */
const STREMIO_ORIGIN = 'tv.stremioorigin.app'; /* it plays Stremio's titles; paired with Home+, from their start too (stremio-origin.js) */

// Other apps for Jellyfin and Plex, whose names don't say so (the launcher's CLIENTS: util.c)
const CLIENTS = { 'org.litefin.app': 'jellyfin', 'org.moonfin.webos': 'jellyfin', 'com.breezyfin.app': 'jellyfin', 'com.ocenfin.app': 'jellyfin',
  'com.beb.plxnative': 'plex' };

// the sign-in an app's Top Shelf uses, as the launcher works it out (util.c: media_source; YouTube's by its id, settings.c)
function source(app) {
  const name = `${app.id} ${app.title}`.toLowerCase();
  if (CLIENTS[app.id]) return CLIENTS[app.id];
  if (app.id === 'youtube.leanback.v4') return 'youtube'; /* (your subscriptions, in its Top Shelf) */
  return name.includes('stremio') ? 'stremio' : name.includes('jellyfin') ? 'jellyfin' : name.includes('plex') || app.id === 'cdp-30' ? 'plex' : name.includes('emby') ? 'emby' : '';
}

// the choice after cur (or, dir -1, before it), going round; one not on the list counts as past its end
function along(list, cur, dir) {
  const i = list.indexOf(cur);
  return list[((i < 0 ? list.length : i) + (dir < 0 ? list.length - 1 : 1)) % list.length];
}

const minutes = (v, dflt) => (v < 0 ? tr('Never') : tr('%d min', v > 0 ? v : dflt));

module.exports = function createSettings({ log, readConfig, setPrefs, home, setHome, apps, tvApps, accounts, version, elevated, updates,
  language = () => ({ languages: [] }), isOled = () => true, isClock24 = () => false, syncTime, control, restartService } = {}) { /* (/api/language's answer: English alone, without) */
  const step = (id, label, value, desc, set) => ({ id, kind: 'step', label, value, desc, set });
  const toggle = (id, label, on, desc, set) => ({ id, kind: 'toggle', label, value: '', desc, on: !!on, set });
  const action = (id, label, desc, set) => ({ id, kind: 'action', label, value: '', desc, set });
  const inHome = (id, label, value, desc, page) => ({ id, kind: 'home', label, value, desc, page });
  // a pref that's on or off
  const onOff = (id, label, on, desc, key) => toggle(id, label, on, desc, () => setPrefs({ [key]: !on }));

  function remote(h) {
    const on = h.mode !== 'off', chooser = h.mode === 'chooser', rows = [];
    if (chooser) { /* Home Chooser sets what the Home button opens: OK asks it to use Home Max (a check: nothing to step through) */
      rows.push({ id: 'homeButton', kind: 'check', label: tr('Home Button'), value: 'Home Chooser', desc: tr('Home Chooser sets what it opens. OK asks it to use Home Max.'),
        on: false, closes: true, set: () => setHome({ chooser: true }) });
    } else {
      rows.push(step('homeButton', tr('Home Button'), on ? tr('Opens Home Max') : tr('Opens LG Home'), tr('Home Max in place of LG’s home screen, after apps too.'),
        () => setHome({ mode: on ? 'off' : h.noFlashAvailable ? 'redirect' : 'watch', asked: true })));
      rows.push(step('defaultHome', tr('Default Home App'), h.defaultHomeEnabled ? 'Home Max' : tr('LG Home'),
        h.defaultHomeAvailable ? tr('Home Max as the TV’s default Home app. LG Home stays available.') : h.defaultHomeReason || tr('Default Home Max isn’t available on this TV.'),
        () => {
          if (!h.defaultHomeEnabled && !h.defaultHomeAvailable) throw new Error(h.defaultHomeReason || tn('Default Home Max isn’t available on this TV.'));
          return setHome({ defaultHome: !h.defaultHomeEnabled });
        }));
      rows.push(toggle('startupHome', tr('Open Home Max at Startup'), h.startupEnabled,
        tr('Open Home Max after the TV starts. Off leaves startup to the TV.'),
        () => setHome({ startupEnabled: !h.startupEnabled })));
      if (on && h.noFlashAvailable && !h.defaultHomeEnabled) {
        rows.push(toggle('noFlash', tr('No Flash'), h.noFlashActive, tr('LG’s home screen never shows, not even for a moment.'),
          () => setHome({ mode: h.mode === 'watch' ? 'redirect' : 'watch' })));
      }
    }
    if (h.settingsKey.available) { /* Home Max's key filter or LG Input Hook catches the keys */
      rows.push(step('settingsButton', tr('Settings Button'), h.settingsKey.on ? tr('Control Center') : tr('LG Quick Settings'), tr('The Control Center, over other apps too.'),
        () => setHome({ settingsKey: !h.settingsKey.on })));
      rows.push(step('inputButton', tr('Input Button'), h.inputKey.on ? tr('Home Max Inputs') : tr('LG Input Picker'), tr('The Control Center’s inputs, over other apps too.'),
        () => setHome({ inputKey: !h.inputKey.on })));
    }
    const body = h.settingsKey.available ? ''
      : chooser ? tr('LG Input Hook from Homebrew Channel lets the Settings and\nInput buttons open Home Max’s Control Center (see the README).')
        : !h.noFlashAvailable ? tr('On this TV, LG Input Hook from Homebrew Channel opens Home Max\nwithout LG’s home screen showing first (see the README).') : '';
    return { rows, body };
  }

  function display(p, oled) {
    const dim = p.dimMinutes || DIM_DEFAULT, off = p.offMinutes || OFF_DEFAULT;
    const saver = SCREENSAVERS.find(([id]) => id === p.screensaver) || SCREENSAVERS[0];
    const wp = WALLPAPERS.find(([id]) => id === p.wallpaper) || WALLPAPERS[0];
    const wpDim = WP_DIMS.indexOf(Number(p.wallpaperDim)) >= 0 ? Number(p.wallpaperDim) : 45;
    const rows = [
      step('wallpaper', tr('Home Wallpaper'), tr(wp[1]), tr('Background behind tiles: dark, colour gradient or custom photo.'),
        (dir) => setPrefs({ wallpaper: along(WALLPAPERS.map(([id]) => id), wp[0], dir) })),
      inHome('wallpaperPhoto', tr('Choose Wallpaper Photo'), String(p.wallpaperFile || ''), tr('Pick an uploaded photo for the home screen background.'), 'display'),
      step('wallpaperDim', tr('Wallpaper Dim'), tr('%d%%', wpDim), tr('Darkens the wallpaper so tiles and text stay legible.'),
        (dir) => setPrefs({ wallpaperDim: along(WP_DIMS, wpDim, dir) })),
      step('screensaver', tr('Screensaver'), tr(saver[1]), tr('Shown when idle: geometric visuals, custom photos or black.'),
        (dir) => setPrefs({ screensaver: along(SCREENSAVERS.map(([id]) => id), saver[0], dir) })),
      inHome('screensaverPhotos', tr('Screensaver Photos'), '', tr('Upload your own photos from a phone using a QR code.'), 'display'),
      step('dimAfter', tr('Dim After'), minutes(p.dimMinutes, DIM_DEFAULT), tr('With no key pressed, all but the focused tile dims.'),
        (dir) => setPrefs({ dimMinutes: along(DIM, dim, dir) })),
      step('offAfter', tr('Turn Off After'), minutes(p.offMinutes, OFF_DEFAULT), tr('Starts the screensaver, or turns the screen black. A key wakes it.'),
        (dir) => setPrefs({ offMinutes: along(OFF, off, dir) }))
    ];
    if (oled) {
      rows.push(onOff('pixelShift', tr('Pixel Shift'), p.pixelShift !== false, tr('The picture moves a pixel every minute.'), 'pixelShift'));
    }
    return { rows };
  }

  function tiles(p) {
    const look = LOOKS.find(([id]) => id === p.iconLook) || LOOKS[0];
    const on = TINTS.findIndex(([name]) => name.toLowerCase() === String(p.iconTint || '').toLowerCase());
    const tint = on < 0 ? TINTS.findIndex(([name]) => name === TINT_DEFAULT) : on;
    const rows = LOOKS.map(([id, label, desc]) => ({ id: `look-${id}`, kind: 'check', label: tr(label), desc: tr(desc), on: id === look[0], set: () => setPrefs({ iconLook: id }) }));
    if (look[0] === 'tinted') {
      rows.push({ id: 'tint', kind: 'tint', label: tr(TINTS[tint][0]), desc: tr('Left and Right pick another colour.'),
        colours: TINTS.map((t) => t[1]), on: tint,
        set: (dir) => { /* Left and Right stop at the ends; OK goes round, as it does in Home+ */
          const to = TINTS[dir === 'next' ? (tint + 1) % TINTS.length : Math.max(0, Math.min(TINTS.length - 1, tint + dir))];
          return setPrefs({ iconTint: to[0] });
        } });
    }
    return { rows };
  }

  // Language, with a language besides English: Automatic and what it gives, or the one picked. Its list is Home+'s: the
  // row opens Home+ on General.
  function languageRow() {
    const l = language(), name = (t) => (l.languages.find((x) => x.tag === t) || { name: 'English' }).name;
    if (l.languages.length < 2) return null;
    return l.choice === 'auto'
      ? inHome('language', tr('Language'), tr('Automatic'), tr('Follows the TV’s language. Now: %s.', name(l.language)), 'general')
      : inHome('language', tr('Language'), name(l.choice), tr('Home Max stays in this language, whatever the TV’s is.'), 'general');
  }

  function general(p, hidden, lang) {
    const details = DETAILS.find(([id]) => id === p.topShelfDetails) || DETAILS[2];
    const c24 = typeof p.clock24 === 'boolean' ? p.clock24 : isClock24();
    const rows = (lang ? [lang] : []).concat([
      toggle('sounds', tr('Sounds'), p.sounds !== false, tr('A soft tick when focus moves.'), () => setPrefs({ sounds: p.sounds === false })),
      step('clock', tr('Clock'), c24 ? tr('24-Hour') : tr('12-Hour'), tr('The clock at the top right.'), () => setPrefs({ clock24: !c24 })),
      toggle('weatherWidget', tr('Weather Widget'), p.weather !== false, tr('Show current temperature next to the clock.'),
        () => setPrefs({ weather: p.weather === false })),
      inHome('weatherLocation', tr('Weather Location'), '', tr('Search and choose your city for the forecast.'), 'general'),
      step('topShelf', tr('Top Shelf'), p.shelfTurns === false ? tr('Stays Still') : tr('Turns Pages'), tr('A new title every 10 seconds, or only when you ask.'),
        () => setPrefs({ shelfTurns: p.shelfTurns === false })),
      step('topShelfDetails', tr('Top Shelf Details'), tr(details[1]), tr('Off: open hint. Compact: genre and rating. Full: synopsis.'),
        (dir) => setPrefs({ topShelfDetails: along(DETAILS.map(([id]) => id), details[0], dir) })),
      onOff('ytHdThumb', tr('High-Quality Previews (720p)'), p.ytHdThumb !== false,
        tr('Load sharper 720p thumbnails for YouTube when available.'), 'ytHdThumb'),
      onOff('calmColours', tr('Calm Colours'), p.calmColours !== false, tr('Dark app backgrounds, so ambient lights stay calm.'), 'calmColours')
    ]);
    if (hidden) rows.push(inHome('hidden', tr('Hidden Apps'), String(hidden), tr('Apps you’ve hidden, to show them again.'), 'general'));
    return { rows };
  }

  function system(p) {
    const rows = [
      inHome('sysinfo', tr('System Status'), '', tr('Free RAM, storage, IP address and TV uptime.'), 'system')
    ];
    if (elevated()) {
      rows.push(onOff('bootFirst', tr('Launch Home Max First at Boot'), p.bootFirst !== false,
        tr('Runs Home Max service first in init.d and opens Home Max at startup (root).'), 'bootFirst'));
    }
    rows.push(
      onOff('suppressStockHome', tr('Free Stock Home RAM'), p.suppressStockHome !== false, tr('Closes hidden LG Home in background while Home Max is active.'), 'suppressStockHome'),
      onOff('trimSystem', tr('System Trim'), p.trimSystem !== false, tr('Stops LG preloader, telemetry and tunes swap (root).'), 'trimSystem'),
      onOff('bgAirplay', tr('Background AirPlay'), !!p.bgAirplay, tr('Keeps AirPlay and HomeKit loaded in background (root).'), 'bgAirplay'),
      onOff('bgEpg', tr('Live TV Guide (EPG)'), p.bgEpg !== false, tr('DVB channel guide and background tuner data (root).'), 'bgEpg'),
      onOff('bgIot', tr('ThinQ IoT Client'), p.bgIot !== false, tr('LG ThinQ smart home background client (root).'), 'bgIot'),
      action('syncTime', tr('Sync Network Time'), tr('Set the TV clock from the internet right now.'),
        () => (syncTime ? syncTime(true) : Promise.resolve())),
      action('restartService', tr('Restart Service'), tr('Restarts the background Home Max service.'), () => (restartService ? restartService() : Promise.resolve()))
    );
    return { rows };
  }

  function signIns(a, installed) {
    const rows = [], has = (src) => a[src].connected || installed.has(src);
    if (has('stremio')) {
      rows.push(inHome('stremio', 'Stremio', a.stremio.connected ? tr('Signed In') : tr('Not Signed In'), tr('What you’re partway through, with your Trakt progress.'), 'accounts'));
    }
    const so = a.stremioOrigin || {};
    if (so.paired || installed.has('stremio-origin')) {
      rows.push(inHome('stremioOrigin', 'Stremio Origin', so.paired ? tr('Paired') : tr('Not Paired'), tr('Play From Beginning, on a title in its Top Shelf.'), 'accounts'));
    }
    rows.push(inHome('trakt', 'Trakt', a.trakt.connected ? tr('Connected') : a.trakt.configured ? tr('Not Connected') : tr('Not Set Up'), tr('Paused playback, in Stremio’s Top Shelf.'), 'accounts'));
    for (const [src, label] of [['jellyfin', 'Jellyfin'], ['plex', 'Plex'], ['emby', 'Emby']]) {
      if (has(src)) rows.push(inHome(src, label, a[src].connected ? tr('Connected') : tr('Not Connected'), tr('What you’re partway through on your server.'), 'accounts'));
    }
    const yt = a.youtube || {};
    if (yt.connected || installed.has('youtube')) {
      rows.push(inHome('youtube', 'YouTube', yt.connected ? tr('Connected') : yt.configured ? tr('Not Connected') : tr('Not Set Up'),
        tr('New videos from your subscriptions, in YouTube’s Top Shelf.'), 'accounts'));
    }
    rows.push(inHome('tmdb', 'TMDB', a.tmdb.configured ? tr('Set Up') : tr('Not Set Up'), tr('What’s popular on your streaming apps.'), 'accounts'));
    return { rows, body: tr('Each app’s Continue Watching, or what’s popular on it,\nshows when you focus it in the top row.') };
  }

  const about = () => ({
    rows: (updates ? [
      inHome('checkUpdates', tr('Check for Updates'), `Home Max ${version}`, tr('Check for a newer Home Max release.'), 'updates'),
      toggle('automaticUpdates', tr('Automatic Update Checks'), updates.state().automatic,
        tr('Check daily. Updates are installed in the Homebrew Channel.'), () => updates.act({ action: 'automatic', enabled: !updates.state().automatic }))
    ] : []).concat([ /* (a QR code each, and the notices: sheets of Home Max's own) */
      inHome('github', tr('Home Max on GitHub'), '', tr('The guide, the source and new releases, on your phone.'), 'about'),
      inHome('report', tr('Compatibility Report'), '', tr('Say how Home Max runs on this TV, from your phone.'), 'about'),
      inHome('acknowledgements', tr('Acknowledgements'), '', tr('Notices for the services Home Max works with.'), 'about'),
      Object.assign(inHome('remove', tr('Remove Home Max'), '', tr('Undoes everything Home Max set up, then uninstalls it.'), 'about'), { destructive: true })
    ]),
    body: `${elevated() ? tr('Home Max %s, set up with Homebrew Channel', version) : tr('Home Max %s, not set up yet', version)}\n${
      tr('MIT licence · github.com/macsimboho/home-minus · Based on Home+')}`
  });

  // The TV's apps, for Accounts and TV Settings: they don't change while a panel's open, and each key press
  // reads the pages twice, so webOS's long list isn't asked for each time. TV Settings' names come in the
  // language they were asked in: another language asks again
  let known = null, knownAt = 0, knownIn = '', fetchingApps = null;
  async function refreshApps() {
    if (fetchingApps) return fetchingApps;
    const reqIn = tag();
    fetchingApps = Promise.all([apps(), tvApps()]).then(([all, tv]) => {
      fetchingApps = null;
      knownIn = reqIn;
      known = { installed: new Set(all.map(source).concat(all.some((x) => x.id === STREMIO_ORIGIN) ? ['stremio-origin'] : [])), tv };
      knownAt = Date.now();
      return known;
    }, (err) => { fetchingApps = null; throw err; });
    return fetchingApps;
  }
  async function theApps() {
    if (known && knownIn === tag()) {
      if (Date.now() - knownAt > 60000) refreshApps().catch(() => {});
      return known;
    }
    return refreshApps();
  }

  // Settings' pages, as the launcher lists them, those this TV has a use for
  async function pages() {
    const cfg = readConfig(), p = cfg.prefs || {};
    const [h, { installed, tv }, cc] = await Promise.all([home(), theApps(), control ? control.state().catch(() => null) : Promise.resolve(null)]);
    const oled = !!isOled();
    const list = [
      Object.assign({ id: 'remote', name: tr('Remote'), about: tr('What the Home, Settings and Input buttons open.'), icon: 'remote' }, remote(h)),
      Object.assign({ id: 'display', name: oled ? tr('Display & OLED') : tr('Display'), about: tr('Wallpaper, screensaver and screen idle timers.'), icon: 'brightness' }, display(p, oled)),
      Object.assign({ id: 'tiles', name: tr('App Tiles'), about: tr('How every app’s tile looks.'), icon: 'tiles' }, tiles(p))
    ];
    const ccRows = [];
    if (h.settingsKey.available && h.piccap) {
      ccRows.push(onOff('blurVideo', tr('Blur Over Video'), !!p.ccBlurVideo, tr('Pauses PicCap while the Control Center is open.'), 'ccBlurVideo'));
    }
    if (cc && Array.isArray(cc.catalog)) {
      for (const e of cc.catalog) {
        if (!e.available || e.pinned) continue;
        ccRows.push(toggle(`cc-${e.id}`, e.title, e.placed, e.group, async () => {
          const cur = (cc.controls || []).map((c) => ({ id: c.id, size: c.size }));
          const next = e.placed ? cur.filter((c) => c.id !== e.id) : cur.concat([{ id: e.id, size: e.sizes[0] || 'wide' }]);
          await control.act('layout', undefined, { controls: next });
        }));
      }
      const placedList = cc.controls || [];
      if (placedList.length > 1) {
        placedList.forEach((c, idx) => {
          const name = c.name || c.title || c.id;
          ccRows.push(step(`ccpos-${c.id}`, tr('Order: %s', name), `#${idx + 1}`,
            tr('Left or Right moves it earlier or later in the Control Center.'), async (dir) => {
              const cur = (cc.controls || []).map((x) => ({ id: x.id, size: x.size }));
              const i = cur.findIndex((x) => x.id === c.id);
              const to = i + (dir < 0 ? -1 : 1);
              if (i < 0 || to < 0 || to >= cur.length) return;
              const moved = cur.splice(i, 1)[0];
              cur.splice(to, 0, moved);
              await control.act('layout', undefined, { controls: cur });
            }));
        });
      }
      for (const c of placedList) {
        const e = (cc.catalog || []).find((x) => x.id === c.id);
        if (!e || !Array.isArray(e.sizes) || e.sizes.length < 2) continue;
        const name = c.name || c.title || c.id;
        ccRows.push(step(`ccsize-${c.id}`, tr('Size: %s', name), tr(SIZE_NAMES[c.size] || c.size),
          tr('Change how much space this control takes.'), async (dir) => {
            const cur = (cc.controls || []).map((x) => ({ id: x.id, size: x.size }));
            const item = cur.find((x) => x.id === c.id);
            if (!item) return;
            item.size = along(e.sizes, item.size, dir);
            await control.act('layout', undefined, { controls: cur });
          }));
      }
      ccRows.push(action('ccReset', tr('Reset Control Center'), tr('Restore the default quick controls.'), () => control.act('reset')));
    }
    list.push({
      id: 'controlCenter',
      name: tr('Control Center'),
      about: tr('Choose which controls appear in the Control Center.'),
      icon: 'controls',
      rows: ccRows,
      body: h.settingsKey.available && h.piccap
        ? tr('Over other apps, the Control Center’s glass blurs what’s behind it.\nThe TV captures video for one app at a time, and PicCap has it:\n' +
          'Blur Over Video pauses PicCap while the Control Center is open,\nso its glass can blur the video too.')
        : ''
    });
    const lang = languageRow();
    list.push(Object.assign({ id: 'general', name: tr('General'), icon: 'settings',
      about: lang ? tr('Language, widgets, Top Shelf and hidden apps.') : tr('Sounds, widgets, Top Shelf and hidden apps.') },
    general(p, ((cfg.layout || {}).hidden || []).length, lang)));
    list.push({ id: 'accessibility', name: tr('Accessibility'), about: tr('Less motion, and less see-through glass.'), icon: 'access', rows: [
      onOff('reduceMotion', tr('Reduce Motion'), !!p.reduceMotion, tr('Menus appear in place, without growing or sliding.'), 'reduceMotion'),
      onOff('reduceTransparency', tr('Reduce Transparency'), !!p.reduceTransparency, tr('Glass is less see-through, so text stands out.'), 'reduceTransparency')
    ] });
    list.push(Object.assign({ id: 'accounts', name: tr('Accounts'), about: tr('Continue Watching, and what’s popular on your apps.'), icon: 'person' },
      signIns(accounts(), installed)));
    list.push(Object.assign({ id: 'system', name: tr('System & Memory'), about: tr('RAM optimization, background services and time sync.'), icon: 'ram' },
      system(p)));
    if (tv.length) {
      list.push({ id: 'tv', name: tr('TV Settings'), about: tr('LG’s own settings.'), icon: 'tv',
        rows: tv.map((t) => ({ id: `tv-${t.id}`, kind: 'app', label: t.label, value: '', desc: '', app: t.id })) });
    }
    list.push(Object.assign({ id: 'about', name: tr('About'), about: tr('Updates, info and removing Home Max.'), icon: 'info' }, about()));
    return list;
  }

  async function state() {
    const prefs = readConfig().prefs || {};
    return { returnValue: true, pages: await pages(), prefs: Object.assign({ clock24: isClock24() }, prefs) };
  }

  // changes a row, from how things stand now (the panel asks for one at a time, for that)
  async function act(id, dir) {
    const row = [].concat(...(await pages()).map((p) => p.rows)).find((r) => r.id === id);
    if (!row || !row.set) throw new Error(`not a setting: ${id}`);
    await row.set(dir);
    log('settings:', id);
  }

  return { state, act };
};

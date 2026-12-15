/* Home Chooser (github.com/webosbrew/home-chooser): one app that sets what the remote's Home button
 * opens, for every launcher (webosbrew/apps-repo#330). While it's installed the Home button is its, so
 * Home+ takes it no more (service.js): it doesn't open itself over LG Home, when an app quits, at power
 * on or at startup, it has no No Flash and no Default Home App, and its Home bind in LG Input Hook goes.
 * Home+ is one of Home Chooser's launchers by its appinfo's appCategory "home"; to be the one, Home+ asks
 * Home Chooser, which asks the owner ("Use Home+ as Home?").
 *
 * On webOS 4 and 6 to 9 Home Chooser also sets the compositor's key filter list (keyfilter.js), and
 * won't change one that changed since it last did, so there Home+'s key filter stays out of it: the
 * Settings and Input keys are LG Input Hook's to catch. On 5 and on 10 and later it doesn't touch the
 * list, and Home+'s filter may take those two keys (never Home).
 */
'use strict';
const fs = require('fs');
const path = require('path');
const { tn, problem } = require('./lang');

const ID = 'org.webosbrew.homechooser';

// The release's major, as Home Chooser reads it in /etc/starfish-release ("... release 9.2.1-2608
// (...)" is 9). 0 when there's none
function releaseMajor(text) {
  const m = /release (\d+)\.\d+\.\d+/.exec(String(text || ''));
  return m ? Number(m[1]) : 0;
}

// appsDir: the folder the TV's apps are installed in (Home+'s). releaseFile: /etc/starfish-release.
// choiceFile/initdFile/bootDir: Home Chooser's active state files on disk (absent when reset to Stock).
// onChange(active): Home Chooser became active or inactive, and at start when it's active. checkMs: how often it's
// looked for besides when its folders change.
module.exports = function createHomeChooser({
  luna, log, appsDir, releaseFile, onChange, checkMs = 60000,
  choiceFile = process.env.HOMEPLUS_HOMECHOOSER_CHOICE || '/var/lib/webosbrew/homechooser/home',
  initdFile = process.env.HOMEPLUS_HOMECHOOSER_INITD || '/var/lib/webosbrew/init.d/homechooser',
  bootDir = process.env.HOMEPLUS_HOMECHOOSER_BOOT || '/var/lib/webosbrew/homechooser/boot'
}) {
  /* (by a file of its package: an app's folders can outlive it) */
  const installed = () => fs.existsSync(path.join(appsDir, ID, 'appinfo.json'));
  const choice = () => {
    try { return fs.readFileSync(choiceFile, 'utf8').trim(); } catch (e) { return ''; }
  };
  /* Active only while Home Chooser actually holds a non-stock target or boot hook (switching back to Stock deletes these
   * while leaving Home Chooser's app package installed). */
  const active = () => installed() && (!!choice() || fs.existsSync(initdFile) || fs.existsSync(bootDir));
  let major = null; /* (the release doesn't change while the service runs) */
  function release() {
    if (major === null) {
      try { major = releaseMajor(fs.readFileSync(releaseFile, 'utf8')); } catch (e) { major = 0; }
    }
    return major;
  }
  // Home Chooser sets the compositor's key filter list on this TV (a release that can't be read counts
  // as one where it does)
  const ownsKeyFilters = () => active() && !(release() === 5 || release() >= 10);

  let was = false, timer = null;
  function check() {
    const now = active();
    if (now === was) return;
    was = now;
    log('Home Chooser', now ? 'is installed and active: it sets what the Home button opens' : 'was removed or switched to stock');
    Promise.resolve().then(() => onChange(now)).catch((e) => log('Home Chooser:', e.message));
  }
  // 0.5 s after the apps' or state folders change; then each second while Home Chooser's folder is there without
  // its appinfo.json (an install that's still unpacking), for up to 30 s
  function soon(tries) {
    clearTimeout(timer);
    timer = setTimeout(() => {
      syncWatchers();
      check();
      if (!was && tries < 30 && fs.existsSync(path.join(appsDir, ID))) soon(tries + 1);
    }, tries ? 1000 : 500);
    timer.unref();
  }
  const watchers = new Map();
  function watchDir(dir) {
    if (!dir || watchers.has(dir) || !fs.existsSync(dir)) return;
    try {
      const w = fs.watch(dir, { persistent: false }, () => soon(0)).on('error', () => {
        try { w.close(); } catch (e) {}
        watchers.delete(dir);
      });
      watchers.set(dir, w);
    } catch (e) { /* no such folder yet: the timer finds it */ }
  }
  function syncWatchers() {
    watchDir(appsDir);
    watchDir(path.dirname(choiceFile));
    watchDir(path.dirname(path.dirname(choiceFile)));
    watchDir(path.dirname(initdFile));
  }
  let every = null;
  function start() {
    syncWatchers();
    every = setInterval(() => { syncWatchers(); check(); }, checkMs);
    every.unref();
    check();
  }
  // no more looking (tests: before the folder goes. On Windows a watch on a folder that's being deleted
  // can keep its process from ending, persistent or not)
  function stop() {
    for (const w of watchers.values()) {
      try { w.close(); } catch (e) {}
    }
    watchers.clear();
    clearInterval(every);
    clearTimeout(timer);
  }
  // Asks Home Chooser to make appId the Home button's app: it opens and asks the owner. Nothing comes back
  // (the owner may say no), and it drops the request while it isn't set up yet or is busy.
  async function request(appId) {
    if (!installed()) throw new Error(tn('Home Chooser isn\'t installed'));
    const r = await luna('luna://com.webos.applicationManager/launch', { id: ID, params: { request: appId } });
    if (!r || r.returnValue === false) throw problem('Home Chooser didn\'t open: %s', (r && r.errorText) || 'no answer');
    log('Home Chooser asked to use', appId);
    return true;
  }
  return { installed, active, choice, release, ownsKeyFilters, start, stop, request };
};
module.exports.ID = ID;
module.exports.releaseMajor = releaseMajor;

'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('fs');
const os = require('os');
const path = require('path');
const { rmSync } = require('../service/remove');
const createBrowser = require('../service/browser');

test('browser: built-in webOS browser prioritizes recent sites, includes bookmarks, skips chrome://, and launches target URL', async () => {
  const launches = [];
  const rows = [{
    launchPointId: 'com.webos.app.browser_default',
    contents: [
      { type: 'title', titleText: 'Web Browser', onClick: { targetAppId: 'com.webos.app.browser', launchParam: {} } },
      { type: 'bookmark', category: 'Закладки', titleText: 'UASerials', onClick: { targetAppId: 'com.webos.app.browser', launchParam: { target: 'https://uaserials.pro/' } } },
      { type: 'bookmark', category: 'Найбільш Відвідуваний Сайт', titleText: 'UAKino &quot;HD&quot;', onClick: { targetAppId: 'com.webos.app.browser', launchParam: { target: 'https://uakino.best/ua/' } } },
      { type: 'guide', titleText: 'Settings', onClick: { targetAppId: 'com.webos.app.browser', launchParam: { target: 'chrome://settings' } } }
    ]
  }];
  const browser = createBrowser({
    chromiumProfile: path.join(os.tmpdir(), 'nonexistent-chromium-profile-' + Date.now()),
    luna: async (uri, params) => {
      if (uri.endsWith('/getAllContents')) return { returnValue: true, allContents: rows };
      if (uri.endsWith('/launch')) { launches.push(params); return { returnValue: true }; }
      throw new Error(uri);
    }
  });

  const shelf = await browser.featured('com.webos.app.browser');
  assert.equal(shelf.kind, 'web');
  assert.equal(shelf.items.length, 2);
  assert.equal(shelf.items[0].name, 'UAKino "HD"');
  assert.equal(shelf.items[0].genre, 'Last Site');
  assert.equal(shelf.items[0].note, 'uakino.best');
  assert.equal(shelf.items[0].cover, true);
  assert.match(shelf.items[0].background, /google\.com\/s2\/favicons/);
  assert.equal(shelf.items[1].name, 'UASerials');
  assert.equal(shelf.items[1].genre, 'Bookmark');

  assert.equal(browser.has('com.webos.app.browser', shelf.items[0].id), true);
  assert.equal(browser.has('io.github.sarahahzub.chromium', shelf.items[0].id), false);
  await browser.launch('com.webos.app.browser', shelf.items[0].id);
  assert.deepEqual(launches, [{ id: 'com.webos.app.browser', params: { target: 'https://uakino.best/ua/' } }]);
});

test('browser: Chromium reads History, Bookmarks, and local PNG Favicons and launches with target URL', async (t) => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'hp-chromium-'));
  t.after(() => rmSync(dir, { recursive: true, force: true }));

  fs.writeFileSync(path.join(dir, 'History'), 'dummy');
  fs.writeFileSync(path.join(dir, 'Favicons'), 'dummy');
  fs.writeFileSync(path.join(dir, 'Bookmarks'), JSON.stringify({
    roots: {
      bookmark_bar: {
        children: [
          { type: 'url', name: 'MDN Docs', url: 'https://developer.mozilla.org/en-US/' },
          { type: 'url', name: 'Last Page Dup', url: 'https://uakino.best/film/1.html' }
        ]
      }
    }
  }));

  const png = Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52]);
  const launches = [];
  const browser = createBrowser({
    chromiumProfile: dir,
    luna: async (uri, params) => {
      if (uri.endsWith('/launch')) { launches.push(params); return { returnValue: true }; }
      return { returnValue: true };
    },
    exec: (_bin, args, _opts, cb) => {
      const sql = args[2];
      if (sql.includes('FROM urls')) {
        const u1 = Buffer.from('https://uakino.best/film/1.html').toString('hex');
        const t1 = Buffer.from('Last Movie').toString('hex');
        const u2 = Buffer.from('https://example.org/news').toString('hex');
        const t2 = Buffer.from('Example News').toString('hex');
        return cb(null, `${u1}|${t1}\n${u2}|${t2}\n`);
      }
      if (sql.includes('FROM icon_mapping')) {
        const pu = Buffer.from('https://uakino.best/film/1.html').toString('hex');
        return cb(null, `${pu}|${png.toString('hex')}\n`);
      }
      cb(null, '');
    }
  });

  const shelf = await browser.featured('io.github.sarahahzub.chromium');
  assert.equal(shelf.kind, 'web');
  assert.deepEqual(shelf.items.map((x) => [x.name, x.genre]), [
    ['Last Movie', 'Last Site'],
    ['Example News', 'Recent Site'],
    ['MDN Docs', 'Bookmark']
  ]);
  assert.match(shelf.items[0].background, /^\/web-icon\/[0-9a-f]{16}$/);
  const key = shelf.items[0].background.slice('/web-icon/'.length);
  assert.ok(browser.icon(key).equals(png));
  assert.match(shelf.items[2].background, /google\.com\/s2\/favicons/);

  await browser.launch('io.github.sarahahzub.chromium', shelf.items[0].id);
  assert.deepEqual(launches, [{ id: 'io.github.sarahahzub.chromium', params: { target: 'https://uakino.best/film/1.html' } }]);
});

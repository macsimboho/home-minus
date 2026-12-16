'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const crypto = require('crypto');
const fs = require('fs');
const os = require('os');
const path = require('path');
const { URLSearchParams } = require('url');
const { rmSync } = require('../service/remove');
const { mockServer, configStore, quiet, until, freshRequire, startService } = require('./helpers');

const APP = 'youtube.leanback.v4';
const form = (body) => {
  const o = {};
  new URLSearchParams(body).forEach((v, k) => { o[k] = v; });
  return o;
};

test('youtube tv: built-in TV OAuth signs in without Google Cloud keys and interleaves FYP + Subscriptions', async (t) => {
  let polls = 0;
  let browseCalls = [];
  const srv = await mockServer((req, url, body) => {
    if (url.pathname === '/tv') {
      return {
        body: '<html><script>ytcfg.set({"INNERTUBE_API_KEY":"TV_KEY_123","INNERTUBE_CLIENT_VERSION":"7.20261213.19.00"});</script></html>',
        type: 'text/html'
      };
    }
    if (url.pathname === '/o/oauth2/device/code') {
      return {
        json: {
          device_code: 'tv-dev-1',
          user_code: 'ABCD-EFGH',
          verification_url: 'https://www.google.com/device',
          expires_in: 1800,
          interval: 0.01
        }
      };
    }
    if (url.pathname === '/o/oauth2/token') {
      const f = form(body);
      if (f.grant_type === 'refresh_token') {
        return { json: { access_token: 'tv-access-2', expires_in: 3600 } };
      }
      return ++polls < 2
        ? { status: 428, json: { error: 'authorization_pending' } }
        : { json: { access_token: 'tv-access-1', refresh_token: 'tv-refresh-1', expires_in: 3600 } };
    }
    if (url.pathname === '/youtubei/v1/browse') {
      const j = JSON.parse(body || '{}');
      browseCalls.push({ auth: req.headers.authorization, browseId: j.browseId, client: j.context && j.context.client });
      if (j.browseId === 'FEwhat_to_watch') {
        return {
          json: {
            contents: {
              tvBrowseRenderer: {
                content: {
                  tvSurfaceContentRenderer: {
                    content: {
                      sectionListRenderer: {
                        contents: [{
                          shelfRenderer: {
                            content: {
                              horizontalListRenderer: {
                                items: [
                                  {
                                    tileRenderer: {
                                      onSelectCommand: { watchEndpoint: { videoId: 'fypvid00001' } },
                                      header: {
                                        tileHeaderRenderer: {
                                          thumbnail: { thumbnails: [{ url: 'https://i.ytimg.com/vi/fypvid00001/hq720.jpg', width: 1280 }] },
                                          thumbnailOverlays: [{ thumbnailOverlayTimeStatusRenderer: { text: { simpleText: '14:20' }, style: 'DEFAULT' } }]
                                        }
                                      },
                                      metadata: {
                                        tileMetadataRenderer: {
                                          title: { runs: [{ text: 'FYP Video One' }] },
                                          lines: [
                                            { lineRenderer: { items: [{ lineItemRenderer: { text: { simpleText: 'Science Channel' } } }] } },
                                            { lineRenderer: { items: [{ lineItemRenderer: { text: { simpleText: '2 days ago' } } }] } }
                                          ]
                                        }
                                      }
                                    }
                                  },
                                  {
                                    tileRenderer: {
                                      onSelectCommand: { reelWatchEndpoint: { videoId: 'shortvideo1' } },
                                      header: {
                                        tileHeaderRenderer: {
                                          thumbnail: { thumbnails: [{ url: 'https://i.ytimg.com/vi/shortvideo1/hqdefault.jpg', width: 480 }] },
                                          thumbnailOverlays: [{ thumbnailOverlayTimeStatusRenderer: { text: { simpleText: '0:35' }, style: 'SHORTS' } }]
                                        }
                                      },
                                      metadata: { tileMetadataRenderer: { title: { simpleText: 'Ignore Short' } } }
                                    }
                                  }
                                ]
                              }
                            }
                          }
                        }]
                      }
                    }
                  }
                }
              }
            }
          }
        };
      }
      if (j.browseId === 'FEsubscriptions') {
        return {
          json: {
            contents: {
              gridVideoRenderer: {
                videoId: 'subvid00002',
                title: { simpleText: 'Subscribed Upload' },
                ownerText: { runs: [{ text: 'Maker Channel' }] },
                publishedTimeText: { simpleText: '3 hours ago' },
                lengthText: { simpleText: '22:05' },
                thumbnail: { thumbnails: [{ url: 'https://i.ytimg.com/vi/subvid00002/maxresdefault.jpg', width: 1280 }] }
              }
            }
          }
        };
      }
    }
    return null;
  });
  t.after(() => srv.close());

  process.env.HOMEPLUS_YOUTUBE_TV_OAUTH = `${srv.base}/o/oauth2`;
  process.env.HOMEPLUS_YOUTUBE_TV_URL = `${srv.base}/tv`;
  process.env.HOMEPLUS_YOUTUBE_INNERTUBE = `${srv.base}/youtubei/v1`;
  const createYouTube = freshRequire('../service/youtube');
  const store = configStore();
  const emitted = [];
  const yt = createYouTube(Object.assign({}, store, {
    log: quiet,
    emit: (e) => emitted.push(e),
    builtInTv: true,
    locale: () => 'uk',
    region: async () => 'UA'
  }));

  assert.equal(yt.status().configured, true, 'built-in TV auth requires no Google Cloud config');
  const dev = await yt.startDevice();
  assert.deepEqual(dev.pending, { code: 'ABCD-EFGH', url: 'google.com/device' });

  await until(() => yt.status().connected, 3000, 'TV OAuth poll connects');
  assert.equal(store.get().youtubeAuthMode, 'tv');
  assert.equal(store.get().youtubeAccess, 'tv-access-1');

  await until(() => emitted.includes('featured'), 3000, 'featured list loads on connect');
  const shelf = await yt.featured(APP);
  assert.equal(shelf.kind, 'fyp');
  assert.deepEqual(shelf.items.map((x) => [x.id, x.name, x.genre]), [
    ['yt:fypvid00001', 'FYP Video One', 'Science Channel'],
    ['yt:subvid00002', 'Subscribed Upload', 'Maker Channel']
  ]);
  assert.equal(yt.contentId(APP, shelf.items[0].id), 'v=fypvid00001');
  assert.equal(browseCalls.length >= 2, true);
  assert.equal(browseCalls[0].client.clientName, 'TVHTML5');
  assert.equal(browseCalls[0].client.hl, 'uk');
  assert.equal(browseCalls[0].client.gl, 'UA');
});

test('youtube tv: ytHdThumb upgrades YouTube thumbnails to maxresdefault by default and toggles off via prefs', async (t) => {
  const origThumb = 'https://i.ytimg.com/vi/fypvid00001/hq720.jpg';
  const hdThumb = 'https://i.ytimg.com/vi/fypvid00001/maxresdefault.jpg';
  const key = (u) => '/img/' + crypto.createHash('sha1').update(u).digest('hex').slice(0, 16);

  const srv = await mockServer((req, url, body) => {
    if (url.pathname === '/tv') {
      return {
        body: '<html><script>ytcfg.set({"INNERTUBE_API_KEY":"TV_KEY_123","INNERTUBE_CLIENT_VERSION":"7.20261213.19.00"});</script></html>',
        type: 'text/html'
      };
    }
    if (url.pathname === '/youtubei/v1/browse') {
      const j = JSON.parse(body || '{}');
      if (j.browseId === 'FEwhat_to_watch') {
        return {
          json: {
            contents: {
              tvBrowseRenderer: {
                content: {
                  tvSurfaceContentRenderer: {
                    content: {
                      sectionListRenderer: {
                        contents: [{
                          shelfRenderer: {
                            content: {
                              horizontalListRenderer: {
                                items: [{
                                  tileRenderer: {
                                    onSelectCommand: { watchEndpoint: { videoId: 'fypvid00001' } },
                                    header: {
                                      tileHeaderRenderer: {
                                        thumbnail: { thumbnails: [{ url: origThumb, width: 1280 }] },
                                        thumbnailOverlays: [{ thumbnailOverlayTimeStatusRenderer: { text: { simpleText: '14:20' }, style: 'DEFAULT' } }]
                                      }
                                    },
                                    metadata: { tileMetadataRenderer: { title: { simpleText: 'FYP HD Test' } } }
                                  }
                                }]
                              }
                            }
                          }
                        }]
                      }
                    }
                  }
                }
              }
            }
          }
        };
      }
      return { json: {} };
    }
    return null;
  });
  t.after(() => srv.close());

  const d = fs.mkdtempSync(path.join(os.tmpdir(), 'homeplus-yt-hd-'));
  fs.mkdirSync(path.join(d, 'config'), { recursive: true });
  fs.writeFileSync(path.join(d, 'apps.txt'), 'youtube.leanback.v4|YouTube');
  fs.writeFileSync(path.join(d, 'config', 'config.json'), JSON.stringify({
    youtubeAuthMode: 'tv',
    youtubeAccess: 'tv-access-1',
    youtubeRefresh: 'tv-refresh-1',
    youtubeExpires: Date.now() + 3600 * 1000
  }));

  const s = await startService(d, {
    HOMEPLUS_PREVIEW_KEEP_CONFIG: '1',
    HOMEPLUS_YOUTUBE_TV_OAUTH: `${srv.base}/o/oauth2`,
    HOMEPLUS_YOUTUBE_TV_URL: `${srv.base}/tv`,
    HOMEPLUS_YOUTUBE_INNERTUBE: `${srv.base}/youtubei/v1`
  });
  try {
    const on = (await s.call('GET', `/api/featured?app=${APP}`)).json;
    assert.equal(on.kind, 'fyp');
    assert.equal(on.items[0].background, key(`${hdThumb}\0${origThumb}`));

    await s.call('POST', '/api/prefs', { body: { ytHdThumb: false } });
    const off = (await s.call('GET', `/api/featured?app=${APP}`)).json;
    assert.equal(off.items[0].background, key(origThumb));

    await s.call('POST', '/api/youtube/disconnect', { body: {} });
    await s.call('POST', '/api/prefs', { body: { youtubeFeed: 'fyp', youtubeFallback: false } });
    const noFb = (await s.call('GET', `/api/featured?app=${APP}`)).json;
    assert.equal(noFb.kind, 'empty');
    assert.deepEqual(noFb.items, []);
  } finally {
    await s.stop();
    rmSync(d, { recursive: true, force: true, maxRetries: 5 });
  }
});

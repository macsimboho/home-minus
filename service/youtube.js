/* YouTube: new videos from the channels you subscribe to, in YouTube's Top Shelf.
 *
 * The row YouTube publishes for LG's home isn't the owner's (CLAUDE.md, Known TV quirks), and YouTube's API no
 * longer gives a home feed. It does give the owner's subscriptions, through the YouTube Data API v3 and an OAuth
 * client of the owner's own: a Google Cloud project with that API on, and a client of the type "TVs and Limited
 * Input devices", whose Client ID and secret are pasted on a phone (keys.js). Signing in is Google's device flow:
 * the TV shows a code to enter at google.com/device, so no password touches the TV, and Home+ asks only to read
 * (youtube.readonly).
 *
 * The list: the first MAX_CHANNELS subscriptions in YouTube's own order (asked again after 6 h), each one's newest
 * videos, newest first, without live and upcoming ones. A channel's videos come from its long-form list (UULF...,
 * what its Videos tab shows: no Shorts, no live streams). That list isn't documented, so a channel without one has
 * all its uploads (UU...) instead, less anything up to 3 minutes long, as a Short can be (and a channel whose lists
 * can't be read is passed over). A project may spend 10,000 units a day, and each channel costs one or two (its two
 * lists), so the list is fetched only when it's asked for, and again no sooner than DAILY_UNITS a day allows at what
 * the last one cost. It's kept in memory only.
 */
'use strict';

const http = require('http');
const https = require('https');
const { URL, URLSearchParams } = require('url');
const { tr, tn } = require('./lang');
const { requestJSON, requestOptions } = require('./net');

const APP = 'youtube.leanback.v4';
const OAUTH = process.env.HOMEPLUS_GOOGLE_OAUTH || 'https://oauth2.googleapis.com';
const API = process.env.HOMEPLUS_YOUTUBE_API || 'https://www.googleapis.com/youtube/v3';
const SCOPE = 'https://www.googleapis.com/auth/youtube.readonly';
const TV_OAUTH = process.env.HOMEPLUS_YOUTUBE_TV_OAUTH || 'https://www.youtube.com/o/oauth2';
const TV_URL = process.env.HOMEPLUS_YOUTUBE_TV_URL || 'https://www.youtube.com/tv';
const INNERTUBE = process.env.HOMEPLUS_YOUTUBE_INNERTUBE || 'https://www.youtube.com/youtubei/v1';
const TV_CLIENT_ID = '861556708454-d6dlm3lh05idd8npek18k6be8ba3oc68.apps.googleusercontent.com';
const TV_CLIENT_SECRET = 'SboVhoG9s0rNafixCSGGKXAT';
const TV_SCOPE = 'http://gdata.youtube.com https://www.googleapis.com/auth/youtube';
const TV_UA = 'Mozilla/5.0 (Web0S; Linux/SmartTV) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/94.0.4606.128 Safari/537.36 WebAppManager';
const TV_FALLBACK_VER = '7.20261213.19.00';
const CLIENT_ID = /^[\w.-]+\.apps\.googleusercontent\.com$/;
const CHANNEL = /^UC[\w-]{22}$/, VIDEO = /^[\w-]{11}$/;
const MAX_CHANNELS = 200, PER_CHANNEL = 3, MAX_ITEMS = 15, PARALLEL = 6;
const DAY_MS = 24 * 3600 * 1000, SUBS_MS = 6 * 3600 * 1000, FEED_MIN_MS = 30 * 60 * 1000, RETRY_MS = 10 * 60 * 1000;
const TV_CFG_MS = 6 * 3600 * 1000;
const DAILY_UNITS = 7000; /* of the project's 10,000 */
const SHORT_S = 60, MAYBE_SHORT_S = 180; /* a Short is up to 3 minutes */
const UNREADABLE = ['playlistItemsNotAccessible', 'playlistOperationUnsupported']; /* a list's own refusals */
const FIRST_WAIT_MS = 5000, WARM_MS = 1500;
const VALID_FEEDS = ['fyp_subs', 'fyp', 'subs', 'trending'];

const form = (fields) => new URLSearchParams(fields).toString();

// Google's OAuth endpoints take a form and answer JSON
function oauth(path, fields, base = OAUTH) {
  return requestJSON('POST', base + path, { body: form(fields), timeout: 15000,
    headers: { 'Content-Type': 'application/x-www-form-urlencoded' } });
}

function fetchText(url, headers = {}) {
  return new Promise((resolve, reject) => {
    let u;
    try { u = new URL(url); } catch (e) { reject(e); return; }
    const mod = u.protocol === 'https:' ? https : u.protocol === 'http:' ? http : null;
    if (!mod) { reject(new Error(`unsupported URL: ${url}`)); return; }
    const req = mod.request(requestOptions(u, { method: 'GET', headers, timeout: 10000 }), (res) => {
      let buf = '';
      res.setEncoding('utf8');
      res.on('data', (c) => { if (buf.length < 1024 * 1024) buf += c; });
      res.on('end', () => resolve({ status: res.statusCode, text: buf }));
    });
    req.on('timeout', () => req.destroy(new Error(`timed out: ${u.host}`)));
    req.on('error', reject);
    req.end();
  });
}

function parseClockDuration(text) {
  const parts = String(text || '').trim().split(':').map(Number);
  if (!parts.length || parts.some((n) => !Number.isFinite(n) || n < 0)) return 0;
  return parts.reduce((acc, n) => acc * 60 + n, 0);
}

function runsText(v) {
  if (!v) return '';
  if (typeof v.simpleText === 'string') return v.simpleText.trim();
  if (typeof v.content === 'string') return v.content.trim();
  if (Array.isArray(v.runs)) return v.runs.map((r) => (r && r.text) || '').join('').trim();
  return '';
}

function bestThumb(thumbs, videoId) {
  const list = Array.isArray(thumbs) ? thumbs.filter((t) => t && typeof t.url === 'string') : [];
  let url = '';
  let bestW = -1;
  for (const t of list) {
    let u = t.url.startsWith('//') ? `https:${t.url}` : t.url;
    if (!/^https:\/\//.test(u)) continue;
    const w = Number(t.width) || 0;
    if (w >= bestW) { bestW = w; url = u; }
  }
  return url || (VIDEO.test(videoId) ? `https://i.ytimg.com/vi/${videoId}/hqdefault.jpg` : '');
}

function extractInnerTubeVideos(root, sourceLabel) {
  const out = [];
  const seen = new Set();
  function pushVideo(v) {
    if (!v || !VIDEO.test(v.id || '') || seen.has(v.id) || v.isShort) return;
    if (v.seconds > 0 && v.seconds <= SHORT_S) return;
    seen.add(v.id);
    out.push(v);
  }
  function walk(node) {
    if (!node || typeof node !== 'object') return;
    if (Array.isArray(node)) { for (const x of node) walk(x); return; }

    if (node.tileRenderer && typeof node.tileRenderer === 'object') {
      const t = node.tileRenderer;
      const we = t.onSelectCommand && t.onSelectCommand.watchEndpoint;
      const re = t.onSelectCommand && t.onSelectCommand.reelWatchEndpoint;
      const id = (we && we.videoId) || '';
      const header = t.header && t.header.tileHeaderRenderer;
      const meta = t.metadata && t.metadata.tileMetadataRenderer;
      const overlays = (header && header.thumbnailOverlays) || [];
      let sec = 0, isLive = false, isShort = !!re || t.style === 'TILE_STYLE_YPC_SHORTS';
      for (const ov of overlays) {
        const ts = ov && ov.thumbnailOverlayTimeStatusRenderer;
        if (!ts) continue;
        if (ts.style === 'SHORTS') isShort = true;
        if (ts.style === 'LIVE') isLive = true;
        const txt = runsText(ts.text);
        if (/shorts/i.test(txt)) isShort = true;
        else if (!sec) sec = parseClockDuration(txt);
      }
      const lines = Array.isArray(meta && meta.lines) ? meta.lines.map((l) => {
        const items = l && l.lineRenderer && Array.isArray(l.lineRenderer.items) ? l.lineRenderer.items : [];
        return items.map((i) => runsText(i && i.lineItemRenderer && i.lineItemRenderer.text)).filter(Boolean).join(' · ');
      }).filter(Boolean) : [];
      const title = runsText(meta && meta.title);
      if (id && title && !isLive) {
        pushVideo({
          id,
          title,
          channel: lines[0] || '',
          published: lines[1] || '',
          seconds: sec,
          isShort,
          sourceLabel,
          picture: bestThumb(header && header.thumbnail && header.thumbnail.thumbnails, id)
        });
      }
      return;
    }

    const gr = node.gridVideoRenderer || node.videoRenderer || node.compactVideoRenderer;
    if (gr && typeof gr === 'object') {
      const id = gr.videoId || '';
      const title = runsText(gr.title);
      const ov = Array.isArray(gr.thumbnailOverlays) ? gr.thumbnailOverlays : [];
      let sec = parseClockDuration(runsText(gr.lengthText)), isShort = !!(gr.navigationEndpoint && gr.navigationEndpoint.reelWatchEndpoint);
      let isLive = false;
      for (const o of ov) {
        const ts = o && o.thumbnailOverlayTimeStatusRenderer;
        if (!ts) continue;
        if (ts.style === 'SHORTS') isShort = true;
        if (ts.style === 'LIVE') isLive = true;
        if (!sec) sec = parseClockDuration(runsText(ts.text));
      }
      const channel = runsText(gr.ownerText || gr.shortBylineText || gr.longBylineText);
      const published = runsText(gr.publishedTimeText) || runsText(gr.shortViewCountText);
      if (id && title && !isLive) {
        pushVideo({
          id,
          title,
          channel,
          published,
          seconds: sec,
          isShort,
          sourceLabel,
          picture: bestThumb(gr.thumbnail && gr.thumbnail.thumbnails, id)
        });
      }
      return;
    }

    for (const k of Object.keys(node)) walk(node[k]);
  }
  walk(root);
  return out;
}

// resolves with what the promise gives, or with nothing once ms go by (the promise carries on)
function within(promise, ms) {
  let timer;
  return Promise.race([promise, new Promise((resolve) => { timer = setTimeout(resolve, ms); })])
    .then((v) => { clearTimeout(timer); return v; });
}

// "PT1H2M3S" in seconds; live and upcoming videos have "P0D"
function duration(iso) {
  const m = /^P(?:(\d+)D)?(?:T(?:(\d+)H)?(?:(\d+)M)?(?:(\d+)S)?)?$/.exec(String(iso || ''));
  return m ? ((Number(m[1] || 0) * 24 + Number(m[2] || 0)) * 60 + Number(m[3] || 0)) * 60 + Number(m[4] || 0) : 0;
}

// the biggest picture there is: maxres is 1280×720, the ones after it smaller (standard and high with black bars)
function picture(thumbnails) {
  const t = thumbnails || {};
  const best = ['maxres', 'standard', 'high', 'medium', 'default'].map((k) => t[k])
    .find((p) => p && typeof p.url === 'string' && /^https:\/\//.test(p.url));
  return best ? best.url : '';
}

// at most this many bytes of UTF-8, cut between characters (the launcher's buffers are bytes)
function fit(text, bytes) {
  const s = String(text || '').trim();
  if (Buffer.byteLength(s) <= bytes) return s;
  const chars = Array.from(s);
  let n = 0, used = Buffer.byteLength('…');
  while (n < chars.length && used + Buffer.byteLength(chars[n]) <= bytes) used += Buffer.byteLength(chars[n++]);
  return `${chars.slice(0, n).join('').trim()}…`;
}

// a description as a synopsis: its first lines that aren't links, hashtags or chapters (a line of hashtags: each
// word is one; looked at word by word, as one pattern over the line, /^(#\S+\s*)+$/, backtracks for ever on some)
const hashtags = (l) => l.split(/\s+/).every((w) => /^#\S/.test(w));
function blurb(description) {
  const lines = String(description || '').split('\n').map((l) => l.trim())
    .filter((l) => l && !/https?:\/\/|www\./i.test(l) && !hashtags(l) && !/^\(?\d{1,2}:\d{2}/.test(l));
  let out = '';
  for (const l of lines) {
    if (out && out.length + l.length > 300) break;
    out = out ? `${out} ${l}` : l;
  }
  return fit(out, 400);
}

function playTime(seconds) {
  const m = Math.max(1, Math.round(seconds / 60));
  return m < 60 ? tr('%d min', m) : m % 60 ? tr('%d hr %d min', Math.floor(m / 60), m % 60) : tr('%d hr', Math.floor(m / 60));
}

// English has a form for one and a form for more, each a text of its own; a translation gives both the form that's
// right for any number, as the language's file has no plural rules
const AGO = { minute: [tn('%d minute ago'), tn('%d minutes ago')], hour: [tn('%d hour ago'), tn('%d hours ago')],
  day: [tn('%d day ago'), tn('%d days ago')], week: [tn('%d week ago'), tn('%d weeks ago')],
  month: [tn('%d month ago'), tn('%d months ago')], year: [tn('%d year ago'), tn('%d years ago')] };

function age(ms) {
  const ago = (n, unit) => tr(AGO[unit][n === 1 ? 0 : 1], n);
  const min = Math.floor(Math.max(0, ms) / 60000), h = Math.floor(min / 60), d = Math.floor(h / 24);
  if (min < 1) return tr('Just now');
  if (min < 60) return ago(min, 'minute');
  if (h < 24) return ago(h, 'hour');
  if (d < 7) return ago(d, 'day');
  if (d < 31) return ago(Math.floor(d / 7), 'week');
  return d < 365 ? ago(Math.floor(d / 30), 'month') : ago(Math.floor(d / 365), 'year');
}

// fn on each, PARALLEL at a time; the first failure stops the rest from starting, and is thrown
async function each(list, fn) {
  const out = [];
  let next = 0, failed = null;
  const worker = async () => {
    while (!failed && next < list.length) {
      const i = next++;
      try { out[i] = await fn(list[i]); } catch (e) { failed = failed || e; }
    }
  };
  await Promise.all(Array.from({ length: Math.min(PARALLEL, list.length) }, worker));
  if (failed) throw failed;
  return out;
}

module.exports = function createYouTube({ readConfig, writeConfig, log, emit = () => {}, builtInTv = false, locale = () => 'en', region = async () => 'US' }) {
  let pending = null; /* { code, url, device, expiresAt, interval, mode, clientId, secret, oauthBase }: a code on show */
  let pollTimer = null, error = '';
  let renewing = null; /* a new access token on its way */
  let signIn = 0; /* which sign-in it is: what comes after it's forgotten (a renewal, a list) isn't kept */
  let subs = { at: 0, ids: [] };
  let feed = { at: 0, videos: null, cost: 0, kind: 'subscriptions', mode: '' };
  const feedMode = () => {
    const p = readConfig().prefs || {};
    return VALID_FEEDS.includes(p.youtubeFeed) ? p.youtubeFeed : 'fyp_subs';
  };
  const fallbackEnabled = () => {
    const p = readConfig().prefs || {};
    return p.youtubeFallback !== false;
  }; /* videos: [{ id, title, channel, description, seconds, at, note, picture }] */
  let tvCfg = { at: 0, apiKey: '', clientVersion: TV_FALLBACK_VER };
  let fetching = null, failedAt = 0;

  const creds = () => {
    const cfg = readConfig();
    if (cfg.youtubeClientId && cfg.youtubeClientSecret) {
      return { cfg, mode: 'custom', clientId: cfg.youtubeClientId, secret: cfg.youtubeClientSecret, oauthBase: OAUTH, scope: SCOPE };
    }
    if (builtInTv) {
      return { cfg, mode: 'tv', clientId: TV_CLIENT_ID, secret: TV_CLIENT_SECRET, oauthBase: TV_OAUTH, scope: TV_SCOPE };
    }
    return { cfg, mode: 'none', clientId: '', secret: '', oauthBase: OAUTH, scope: SCOPE };
  };

  function status() {
    const { cfg, clientId, secret } = creds();
    if (pending && Date.now() > pending.expiresAt) pending = null;
    return { configured: !!(clientId && secret), connected: !!cfg.youtubeAccess,
      pending: pending ? { code: pending.code, url: pending.url } : null, error };
  }

  // the sign-in and what came of it go (in cfg, to be written), and what's still on its way for it with them
  function forget(cfg) {
    signIn++;
    delete cfg.youtubeAccess;
    delete cfg.youtubeRefresh;
    delete cfg.youtubeExpires;
    delete cfg.youtubeAuthMode;
    subs = { at: 0, ids: [] };
    feed = { at: 0, videos: null, cost: 0, kind: 'subscriptions' };
  }

  function setup(clientId, secret) {
    const id = String(clientId || '').trim(), s = String(secret || '').trim();
    if (!CLIENT_ID.test(id)) throw new Error(tn('That isn’t a Google OAuth Client ID: one ends in .apps.googleusercontent.com'));
    if (!s) throw new Error(tn('YouTube needs the client’s secret too'));
    const cfg = readConfig(), was = !!cfg.youtubeAccess;
    if (cfg.youtubeClientId !== id || cfg.youtubeAuthMode === 'tv') forget(cfg); /* another client's sign-in is no good with this one */
    cfg.youtubeClientId = id;
    cfg.youtubeClientSecret = s;
    writeConfig(cfg);
    error = '';
    if (was && !cfg.youtubeAccess) emit('featured'); /* (its Top Shelf, without them) */
    return status();
  }

  function saveTokens(t, mode) {
    const cfg = readConfig();
    cfg.youtubeAccess = t.access_token;
    if (t.refresh_token) cfg.youtubeRefresh = t.refresh_token;
    cfg.youtubeExpires = Date.now() + (Number(t.expires_in) || 3600) * 1000;
    if (mode) cfg.youtubeAuthMode = mode;
    writeConfig(cfg);
  }

  // why Google wouldn't start a sign-in, in words for the TV
  function refusal(r) {
    const j = r.json || {}, why = j.error || j.error_code || '';
    if (why === 'invalid_client') return tr('Google doesn’t know that client. It must be a “TVs and Limited Input devices” client');
    if (why === 'rate_limit_exceeded') return tr('Google has had too many sign-ins from this client. Try again later');
    if (why === 'invalid_scope' || why === 'unauthorized_client') return tr('That client can’t sign in on a TV. Make it a “TVs and Limited Input devices” client');
    return tr('Google didn’t start the sign-in (%s)', why || r.status);
  }

  async function startDevice() {
    const { mode, clientId, secret, oauthBase, scope } = creds();
    clearTimeout(pollTimer);
    pending = null;
    error = '';
    if (!clientId || !secret) {
      error = tr('YouTube isn’t set up: add its client on the keys page first');
      return status();
    }
    let r;
    try {
      r = await oauth('/device/code', { client_id: clientId, scope }, oauthBase);
    } catch (e) {
      error = tr('Couldn’t reach Google: %s', e.message);
      log('youtube: Couldn’t reach Google:', e.message);
      return status();
    }
    const d = r.json || {};
    if (r.status !== 200 || !d.device_code || !d.user_code) {
      error = refusal(r);
      log('youtube: no code:', r.status, d.error || d.error_code || '');
      return status();
    }
    pending = { code: String(d.user_code), url: String(d.verification_url || 'https://www.google.com/device').replace(/^https?:\/\/(www\.)?/, ''),
      device: d.device_code, expiresAt: Date.now() + (Number(d.expires_in) || 1800) * 1000,
      interval: Number(d.interval) > 0 ? Number(d.interval) : 5, mode, clientId, secret, oauthBase };
    log('youtube: sign-in code issued');
    poll(pending);
    return status();
  }

  // asks Google whether the code was entered, every interval, until it was, or was turned down, or expired
  function poll(p) {
    pollTimer = setTimeout(async () => {
      if (pending !== p) return; /* (another sign-in since) */
      if (Date.now() > p.expiresAt) { pending = null; return; }
      let r = null;
      try {
        r = await oauth('/token', { client_id: p.clientId, client_secret: p.secret, device_code: p.device,
          grant_type: 'urn:ietf:params:oauth:grant-type:device_code' }, p.oauthBase);
      } catch (e) {
        log('youtube: poll error', e.message);
      }
      if (pending !== p) return;
      const j = (r && r.json) || {};
      if (r && r.status === 200 && j.access_token) {
        saveTokens(j, p.mode);
        pending = null;
        log('youtube: connected (' + p.mode + ')');
        refresh().catch(() => {}); /* its Top Shelf, now */
        return;
      }
      if (j.error === 'slow_down') p.interval += 5;
      else if (r && j.error !== 'authorization_pending') { /* turned down, expired, or the secret is wrong */
        pending = null;
        error = j.error === 'access_denied' ? tr('You said no on your phone, so YouTube isn’t connected')
          : j.error === 'invalid_client' ? tr('Google didn’t take the client’s secret. Paste it again on the keys page')
            : j.error === 'expired_token' || j.error === 'invalid_grant' ? '' : tr('Google stopped the sign-in (%s)', j.error || r.status);
        log('youtube: sign-in ended:', r.status, j.error || '');
        return;
      }
      poll(p);
    }, p.interval * 1000);
  }

  // Google ended the sign-in (revoked on the account's page, a week in "Testing", six months unused): signed out
  function endedByGoogle(why) {
    const cfg = readConfig();
    forget(cfg);
    writeConfig(cfg);
    error = tr('Google ended the YouTube sign-in. Sign in again in Settings → Accounts');
    log('youtube: signed out by Google:', why);
    emit('featured');
  }

  function notSignedIn() {
    const e = new Error('YouTube isn’t signed in');
    e.status = 401;
    return e;
  }

  function authFor(cfg) {
    if (cfg.youtubeAuthMode === 'tv' || (builtInTv && !cfg.youtubeClientId)) {
      return { mode: 'tv', clientId: TV_CLIENT_ID, secret: TV_CLIENT_SECRET, oauthBase: TV_OAUTH };
    }
    return { mode: 'custom', clientId: cfg.youtubeClientId || '', secret: cfg.youtubeClientSecret || '', oauthBase: OAUTH };
  }

  async function renew() {
    const cfg = readConfig(), was = signIn, auth = authFor(cfg);
    if (!cfg.youtubeRefresh || !auth.clientId || !auth.secret) {
      endedByGoogle('no refresh token');
      throw notSignedIn();
    }
    const r = await oauth('/token', { client_id: auth.clientId, client_secret: auth.secret, refresh_token: cfg.youtubeRefresh, grant_type: 'refresh_token' }, auth.oauthBase);
    if (signIn !== was) throw notSignedIn(); /* signed out, or another client set, while Google answered: not kept */
    const j = r.json || {};
    if (r.status === 200 && j.access_token) {
      saveTokens(j, auth.mode);
      return j.access_token;
    }
    if (j.error === 'invalid_grant' || j.error === 'invalid_client' || j.error === 'unauthorized_client') {
      endedByGoogle(j.error);
      throw notSignedIn();
    }
    throw new Error(`Google didn’t renew the sign-in (${r.status} ${j.error || ''})`);
  }

  // an access token: the one there is, or a new one 5 minutes before it runs out (one request for every caller)
  async function token() {
    const cfg = readConfig();
    if (!cfg.youtubeAccess) throw notSignedIn();
    if (Date.now() < (cfg.youtubeExpires || 0) - 5 * 60 * 1000) return cfg.youtubeAccess;
    if (!renewing) renewing = renew().then((t) => { renewing = null; return t; }, (e) => { renewing = null; throw e; });
    return renewing;
  }

  // the Data API: its answer, or an error with its status and YouTube's reason
  async function api(name, params, again) {
    const used = await token();
    const r = await requestJSON('GET', `${API}/${name}?${form(params)}`, { timeout: 15000,
      headers: { Authorization: `Bearer ${used}` } });
    if (r.status === 200 && r.json) return r.json;
    if (r.status === 401 && !again) { /* turned down before its time: a new one (once), unless another request has one already */
      const cfg = readConfig();
      if (cfg.youtubeAccess === used) {
        cfg.youtubeExpires = 0;
        writeConfig(cfg);
      }
      return api(name, params, true);
    }
    const e = r.json && r.json.error, reason = e && Array.isArray(e.errors) && e.errors[0] ? e.errors[0].reason || '' : '';
    const err = new Error(`YouTube ${name}: ${r.status}${reason ? ` ${reason}` : ''}`);
    err.status = r.status;
    err.reason = reason;
    throw err;
  }

  async function subscriptions() {
    if (subs.at && Date.now() - subs.at < SUBS_MS) return { ids: subs.ids, cost: 0 };
    const ids = [], was = signIn;
    let page = '', cost = 0;
    do {
      const j = await api('subscriptions', Object.assign({ part: 'snippet', mine: 'true', maxResults: '50', order: 'relevance' },
        page ? { pageToken: page } : {}));
      cost++;
      for (const s of j.items || []) {
        const c = s && s.snippet && s.snippet.resourceId && s.snippet.resourceId.channelId;
        if (typeof c === 'string' && CHANNEL.test(c) && ids.indexOf(c) < 0) ids.push(c);
      }
      page = typeof j.nextPageToken === 'string' ? j.nextPageToken : '';
    } while (page && ids.length < MAX_CHANNELS);
    if (signIn !== was) throw notSignedIn(); /* (signed out while they came: not kept for the next sign-in) */
    subs = { at: Date.now(), ids: ids.slice(0, MAX_CHANNELS) };
    return { ids: subs.ids, cost };
  }

  // a channel's newest videos: from its long-form list, or all its uploads where it has none (or none it can read)
  async function channelVideos(channel) {
    let cost = 0;
    for (const [list, long] of [[`UULF${channel.slice(2)}`, true], [`UU${channel.slice(2)}`, false]]) {
      cost++;
      try {
        const j = await api('playlistItems', { part: 'contentDetails', playlistId: list, maxResults: String(PER_CHANNEL) });
        const items = (j.items || []).map((i) => i && i.contentDetails)
          .filter((c) => c && VIDEO.test(c.videoId || '') && Date.parse(c.videoPublishedAt) > 0);
        return { long, cost, items };
      } catch (e) {
        if (e.status !== 404 && UNREADABLE.indexOf(e.reason) < 0) throw e; /* (no such list, or one that can't be read) */
      }
    }
    return { long: true, cost, items: [] };
  }

  async function fetchFeed() {
    const s = await subscriptions();
    let cost = s.cost;
    const newest = new Map();
    for (const l of await each(s.ids, channelVideos)) {
      cost += l.cost;
      for (const c of l.items) if (!newest.has(c.videoId)) newest.set(c.videoId, { id: c.videoId, at: Date.parse(c.videoPublishedAt), long: l.long });
    }
    const candidates = Array.from(newest.values()).sort((a, b) => b.at - a.at).slice(0, 50);
    const videos = [];
    if (candidates.length) {
      const j = await api('videos', { part: 'snippet,contentDetails', id: candidates.map((c) => c.id).join(','), maxResults: '50' });
      cost++;
      const found = new Map((j.items || []).filter((v) => v && v.id).map((v) => [v.id, v]));
      for (const c of candidates) {
        const v = found.get(c.id), sn = v && v.snippet, cd = v && v.contentDetails;
        if (!sn || !cd || sn.liveBroadcastContent !== 'none') continue; /* (gone, live or upcoming) */
        const seconds = duration(cd.duration);
        if (seconds <= (c.long ? SHORT_S : MAYBE_SHORT_S)) continue;
        videos.push({ id: c.id, title: String(sn.title || ''), channel: String(sn.channelTitle || ''), description: String(sn.description || ''),
          seconds, at: c.at, picture: picture(sn.thumbnails) });
        if (videos.length >= MAX_ITEMS) break;
      }
    }
    return { videos, channels: s.ids.length, cost, kind: 'subscriptions' };
  }

  async function tvContext() {
    if (tvCfg.apiKey && Date.now() - tvCfg.at < TV_CFG_MS) return tvCfg;
    try {
      const r = await fetchText(TV_URL, { 'User-Agent': TV_UA });
      const key = (r.text.match(/"INNERTUBE_API_KEY":"([^"]+)"/) || [])[1] || tvCfg.apiKey;
      const ver = (r.text.match(/"INNERTUBE_CLIENT_VERSION":"([^"]+)"/) || [])[1] || TV_FALLBACK_VER;
      if (key) tvCfg = { at: Date.now(), apiKey: key, clientVersion: ver };
    } catch (e) {
      log('youtube tv cfg:', e.message);
    }
    if (!tvCfg.apiKey) throw new Error('YouTube TV configuration unavailable');
    return tvCfg;
  }

  async function innerBrowse(browseId, ctx, hl, gl, again) {
    const used = await token();
    const r = await requestJSON('POST', `${INNERTUBE}/browse?key=${encodeURIComponent(ctx.apiKey)}`, {
      timeout: 15000,
      headers: {
        Authorization: `Bearer ${used}`,
        'User-Agent': TV_UA,
        'X-YouTube-Client-Name': '85',
        'X-YouTube-Client-Version': ctx.clientVersion
      },
      body: {
        context: { client: { clientName: 'TVHTML5', clientVersion: ctx.clientVersion, hl, gl } },
        browseId
      }
    });
    if (r.status === 200 && r.json) return r.json;
    if (r.status === 401 && !again) {
      const cfg = readConfig();
      if (cfg.youtubeAccess === used) { cfg.youtubeExpires = 0; writeConfig(cfg); }
      return innerBrowse(browseId, ctx, hl, gl, true);
    }
    const err = new Error(`YouTube browse ${browseId}: ${r.status}`);
    err.status = r.status;
    throw err;
  }

  async function fetchInnerTubeFeed(mode) {
    const was = signIn;
    const ctx = await tvContext();
    const gl = String((await region().catch(() => 'US')) || 'US').toUpperCase();
    const hl = String(locale() || 'en').split('-')[0] || 'en';
    const wantFyp = mode === 'fyp' || mode === 'fyp_subs';
    const wantSubs = mode === 'subs' || mode === 'fyp_subs';
    const [fypJson, subJson] = await Promise.all([
      wantFyp ? innerBrowse('FEwhat_to_watch', ctx, hl, gl) : Promise.resolve(null),
      wantSubs ? innerBrowse('FEsubscriptions', ctx, hl, gl).catch(() => null) : Promise.resolve(null)
    ]);
    if (signIn !== was) throw notSignedIn();
    const fyp = fypJson ? extractInnerTubeVideos(fypJson, tn('For You')) : [];
    const subsList = subJson ? extractInnerTubeVideos(subJson, tn('Subscriptions')) : [];
    const videos = [];
    const seen = new Set();
    let fi = 0, si = 0;
    while (videos.length < MAX_ITEMS && (fi < fyp.length || si < subsList.length)) {
      const pick = mode === 'subs' ? subsList[si++]
        : mode === 'fyp' ? fyp[fi++]
          : (si < subsList.length && (videos.length % 2 === 1 || fi >= fyp.length)) ? subsList[si++] : fyp[fi++];
      if (!pick || seen.has(pick.id)) continue;
      seen.add(pick.id);
      videos.push(pick);
    }
    return { videos, channels: 0, cost: wantFyp && wantSubs ? 2 : 1, kind: mode === 'subs' ? 'subscriptions' : 'fyp' };
  }

  // how long a list is good for: no more than DAILY_UNITS a day, at what the last one cost
  const goodFor = () => Math.max(FEED_MIN_MS, Math.ceil(feed.cost * DAY_MS / DAILY_UNITS));

  // the list again (once at a time); a new one is announced, for the launcher to ask for it
  function refresh(modeOverride) {
    const mode = modeOverride || feedMode();
    if (mode === 'trending') return Promise.resolve([]);
    if (!fetching) {
      const was = signIn;
      fetching = (async () => {
        try {
          const auth = authFor(readConfig());
          const f = auth.mode === 'tv' ? await fetchInnerTubeFeed(mode) : await fetchFeed();
          if (signIn !== was) throw notSignedIn(); /* (as for its subscriptions) */
          const before = (feed.videos || []).map((v) => v.id).join();
          feed = { at: Date.now(), videos: f.videos, cost: f.cost, kind: f.kind || 'subscriptions', mode };
          failedAt = 0;
          log(auth.mode === 'tv'
            ? `youtube (tv): ${f.videos.length} videos (${f.cost} units)`
            : `youtube: ${f.videos.length} videos from ${f.channels} channels (${f.cost} units)`);
          if (f.videos.map((v) => v.id).join() !== before) emit('featured');
          return feed.videos;
        } catch (e) {
          failedAt = Date.now();
          log('youtube: list not updated:', e.message);
          throw e;
        } finally {
          fetching = null;
        }
      })();
    }
    return fetching;
  }

  function onPrefChange(b) {
    if (!b) return;
    if (typeof b.youtubeFeed === 'string') {
      const next = feedMode();
      if (next !== feed.mode) {
        feed = { at: 0, videos: null, cost: 0, kind: 'subscriptions', mode: '' };
        if (next !== 'trending' && readConfig().youtubeAccess) refresh(next).catch(() => {});
      }
      emit('featured');
    } else if (typeof b.youtubeFallback === 'boolean') {
      emit('featured');
    }
  }

  // YouTube's Top Shelf: personalized FYP / Subscriptions (TV OAuth) or Data API Subscriptions; never shows Trending while loading
  async function featured(appId) {
    if (appId !== APP) return null;
    const mode = feedMode(), fb = fallbackEnabled();
    if (mode === 'trending') return null;
    if (!readConfig().youtubeAccess) return fb ? null : { kind: 'empty', provider: '', items: [] };
    if (feed.mode && feed.mode !== mode) {
      feed = { at: 0, videos: null, cost: 0, kind: 'subscriptions', mode: '' };
    }
    const resting = failedAt && Date.now() - failedAt < RETRY_MS;
    if (!resting && feed.videos && Date.now() - feed.at > goodFor()) refresh(mode).catch(() => {}); /* this one now, the new one next */
    if (!resting && !feed.videos) await within(refresh(mode).catch(() => null), FIRST_WAIT_MS);
    if (!readConfig().youtubeAccess) return fb ? null : { kind: 'empty', provider: '', items: [] };
    if (fetching && (!feed.videos || !feed.videos.length)) return { kind: 'loading', provider: '', loading: true, items: [] };
    if (!feed.videos || !feed.videos.length) return fb ? null : { kind: 'empty', provider: '', items: [] };
    const now = Date.now();
    return { kind: feed.kind || 'subscriptions', provider: '', items: feed.videos.map((v) => {
      const parts = [];
      if (v.seconds > 0) parts.push(playTime(v.seconds));
      if (v.at) parts.push(age(now - v.at));
      else if (v.published) parts.push(v.published);
      else if (v.sourceLabel) parts.push(tr(v.sourceLabel));
      return {
        id: `yt:${v.id}`, name: fit(v.title, 190), type: '', genre: fit(v.channel, 60), year: 0, rating: 0,
        overview: v.description ? blurb(v.description) : (v.sourceLabel ? tr(v.sourceLabel) : ''),
        note: parts.join('  ·  '), background: v.picture, logo: ''
      };
    }) };
  }

  // the content ID that opens a video of the list in YouTube (as LG's home opens one), for its Top Shelf's id
  function contentId(appId, id) {
    const m = /^yt:([\w-]{11})$/.exec(typeof id === 'string' ? id : '');
    return appId === APP && m ? `v=${m[1]}` : null;
  }

  // signs out here, and asks Google to end Home+'s access too
  function disconnect() {
    const cfg = readConfig(), grant = cfg.youtubeRefresh || cfg.youtubeAccess;
    forget(cfg);
    writeConfig(cfg);
    clearTimeout(pollTimer);
    pending = null;
    error = '';
    if (grant) {
      emit('featured'); /* its Top Shelf, without them */
      oauth('/revoke', { token: grant }).then((r) => log('youtube: signed out', r.status === 200 ? '(access revoked)' : `(revoke: ${r.status})`),
        (e) => log('youtube: signed out (revoke failed:', `${e.message})`));
    }
    return status();
  }

  // the list ready before its Top Shelf is first asked for
  function start() {
    if (readConfig().youtubeAccess && feedMode() !== 'trending') setTimeout(() => refresh().catch(() => {}), WARM_MS);
  }

  return { status, setup, startDevice, disconnect, featured, contentId, start, onPrefChange };
};

Object.assign(module.exports, { duration, age, playTime, blurb, fit });

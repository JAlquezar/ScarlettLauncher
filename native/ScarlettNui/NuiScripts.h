// SPDX-License-Identifier: Apache-2.0
// The page that holds the others, and what every page of a resource finds already there.
#pragma once

namespace scarlett::nui {

/// One frame per resource, each with its own origin. This page only places them and hands them their messages.
inline constexpr const char* kRootPage = R"html(<!doctype html>
<html><head><meta charset="utf-8"><title>Scarlett</title>
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; script-src 'nonce-scarlett'; style-src 'nonce-scarlett'; frame-src https: http: nui:">
<style nonce="scarlett">html,body{margin:0;height:100%;overflow:hidden;background:transparent;user-select:none}
iframe{position:absolute;left:0;top:0;width:100%;height:100%;border:0;background:transparent;pointer-events:none}iframe.pointer{pointer-events:auto}iframe.resting{left:-300vw}</style></head>
<body><script nonce="scarlett">
'use strict';
const pages = new Map();
let typing = '', held = '', mayRest = true, letters = 1;
const tell = (t, id, ok) => chrome.webview.postMessage({ t, id, ok });
const again = frame => { if (document.activeElement) document.activeElement.blur(); frame.focus(); };
// The browser knows which page is under the pointer from the last picture that reached the screen, which is some behind the one that is made now.
const aim = (id, frames) => requestAnimationFrame(() => frames > 1 ? aim(id, frames - 1) : tell('aim', id, true));
// A click that falls between the pages is of nobody. It must not take the keyboard from them, nor select them: the browser would paint them all grey.
addEventListener('mousedown', e => { e.preventDefault(); tell('clicked', '', true); }, true);
// Out of the view, a page that shows nothing and does not have the control is not painted.
const size = p => p.frame.contentWindow.postMessage({ scarlettText: letters }, p.origin);
const rest = (id, p) => p.frame.classList.toggle('resting', mayRest && !p.seen && id !== held);
const drop = id => { const p = pages.get(id); if (p) { pages.delete(id); p.frame.remove(); } };
const orders = {
  open(m) {
    drop(m.id);
    const frame = document.createElement('iframe');
    const page = { frame, origin: m.origin, waiting: [], ready: false, seen: true, placed: false };
    frame.name = 'scarlett:' + m.id + (m.data ? '\n' + m.data : '');
    frame.sandbox = 'allow-scripts allow-same-origin allow-forms allow-pointer-lock';
    frame.allow = 'autoplay *; clipboard-write *; fullscreen *; encrypted-media *';
    frame.style.zIndex = m.layer;
    frame.addEventListener('load', () => {
      page.ready = true;
      if (letters !== 1) size(page);
      for (const d of page.waiting.splice(0)) frame.contentWindow.postMessage(d, page.origin);
      tell('loaded', m.id, true);
      if (typing === m.id) again(frame);  // it had the keyboard before it was here, and the new document does not
    });
    pages.set(m.id, page);
    frame.src = m.url;
    document.body.append(frame);
  },
  close(m) { drop(m.id); },
  say(m) {
    const p = pages.get(m.id);
    if (!p) return;
    p.seen = true;
    rest(m.id, p);
    let d;
    try { d = JSON.parse(m.d); } catch { tell('bad', m.id, false); return; }
    if (p.ready) p.frame.contentWindow.postMessage(d, p.origin); else if (p.waiting.length < 1000) p.waiting.push(d);
  },
  layer(m) { const p = pages.get(m.id); if (p) p.frame.style.zIndex = m.layer; },
  focus(m) {
    typing = m.keyboard ? m.id : '';
    held = m.keyboard || m.pointer ? m.id : '';
    for (const [id, p] of pages) rest(id, p);
    for (const [id, p] of pages) p.frame.classList.toggle('pointer', p.placed || (m.pointer && id === m.id));
    const p = pages.get(m.id);
    if (p && (m.keyboard || m.pointer)) p.frame.focus(); else if (document.activeElement) document.activeElement.blur();
    tell('focus', m.id, true);
    if (m.pointer) aim(m.id, 4);
  },
  // A page for an object: it has the measures that its resource asked for, and is made smaller until it fits in its place.
  place(m) {
    const p = pages.get(m.id);
    if (!p) return;
    Object.assign(p.frame.style, { left: m.x + 'px', top: m.y + 'px', width: m.wide + 'px', height: m.high + 'px', transformOrigin: '0 0', transform: `scale(${m.scale})` });
    p.placed = true;
    p.frame.classList.add('pointer');
  },
  letters(m) { letters = m.size; for (const p of pages.values()) if (p.ready) size(p); },
  rest(m) { mayRest = m.on; for (const [id, p] of pages) rest(id, p); },
};
chrome.webview.addEventListener('message', e => { const f = orders[e.data.t]; if (f) f(e.data); });
// Whether the player writes in a page: in the phone of the game, only then has it every key.
addEventListener('message', e => {
  if (!e.data) return;
  const { scarlettWriting: writing, scarlettSeen: seen, scarlettClicked: clicked } = e.data;
  for (const [id, p] of pages) {
    if (p.frame.contentWindow !== e.source) continue;
    if (typeof writing === 'boolean') tell('writing', id, writing);
    if (clicked === true) tell('clicked', id, true);
    if (typeof seen === 'boolean') { p.seen = seen; rest(id, p); tell('seen', id, seen); }
  }
});
// A key that comes here is one that a resource should have: the next ones go to it again.
addEventListener('keydown', () => { const p = pages.get(typing); if (p) again(p.frame); });
tell('root', '', true);
</script></body></html>)html";

/// Runs in every frame before its own scripts. Calls such as https://<resource>/<name> are not places of any network:
/// they are sent to the origin of the page itself, where the program that draws it answers them.
inline constexpr const char* kPageScript = R"js((() => {
  'use strict';
  if (window === window.top) return;
  const prefix = 'cfx-nui-', host = location.hostname, tag = /^scarlett:([^\n#]+)(#loading|#board\d)?(?:\n([^]+))?$/.exec(window.name || '');
  let id = tag ? tag[1] : '';
  if (host.startsWith(prefix)) { if (id.toLowerCase() !== host.slice(prefix.length)) id = host.slice(prefix.length); }
  else if (!tag || window.parent !== window.top) return;
  const base = 'https://' + prefix + id.toLowerCase(), own = id.toLowerCase();
  if (tag && tag[3] && window.parent === window.top) {  // a loading screen finds what the server says of itself
    let told = {};
    try { told = JSON.parse(tag[3]); } catch { /* without it */ }
    const address = String(told.address || ''), facts = Object(told.facts);
    window.nuiHandoverData = Object.assign({}, facts.handover, { serverAddress: address });
    window.addEventListener('load', () => window.postMessage(Object.assign({}, facts.server, { address, type: 'vimpServer', eventName: 'vimpServer' }), location.origin));
  }
  if (window.parent === window.top) {
    // How big the player wants the letters. The page does what it wants with it: calc(2vh * var(--scarlett-text, 1)).
    window.addEventListener('message', e => {
      if (e.source !== window.parent || !e.data || typeof e.data.scarlettText !== 'number') return;
      e.stopImmediatePropagation();
      document.documentElement.style.setProperty('--scarlett-text', e.data.scarlettText);
    }, true);
    // Chromium paints an opaque background under a frame whose colour scheme is not the one of the page that holds it: a dark page
    // would cover the game. So its root goes without one, and its body, with everything inside, has the one that the page asked for.
    const clear = new CSSStyleSheet(), wanted = new CSSStyleSheet();
    clear.replaceSync(':root:root:root{color-scheme:light only!important}');
    const see = () => {
      const root = document.documentElement;
      if (!root) return;
      document.adoptedStyleSheets = document.adoptedStyleSheets.filter(s => s !== clear && s !== wanted);
      const own = getComputedStyle(root), meta = document.querySelector('meta[name="color-scheme" i]');
      const scheme = own.colorScheme === 'normal' ? (meta && meta.content) || 'normal' : own.colorScheme, colour = own.color;
      wanted.replaceSync(`:where(:root){color:${colour}}:where(body){color-scheme:${CSS.supports('color-scheme', scheme) ? scheme : 'normal'}}`);
      document.adoptedStyleSheets = [wanted, ...document.adoptedStyleSheets, clear];
    };
    // Where text goes, letters are letters. An element that goes away with the cursor in it does not say anything, so it is looked at.
    let writing = false, look = 0;
    const takes = e => Boolean(e && e.getClientRects && e.getClientRects().length) && (e.isContentEditable || (!e.readOnly && !e.disabled
      && (e.tagName === 'TEXTAREA' || (e.tagName === 'INPUT' && !/^(button|checkbox|color|file|hidden|image|radio|range|reset|submit)$/.test(e.type)))));
    const say = now => {
      if (now === writing) return;
      writing = now;
      window.parent.postMessage({ scarlettWriting: now }, '*');
      clearInterval(look);
      if (now) look = setInterval(() => { if (!takes(document.activeElement)) say(false); }, 200);
    };
    // The browser takes the mouse and the keyboard by different ways, and the keyboard is faster: what is typed after a click waits for this.
    window.addEventListener('mousedown', () => window.parent.postMessage({ scarlettClicked: true }, '*'), true);
    document.addEventListener('focusin', e => say(takes(e.target)), true);
    document.addEventListener('focusout', e => say(takes(e.relatedTarget)), true);
    document.adoptedStyleSheets = [clear];
    document.addEventListener('DOMContentLoaded', see);
    window.addEventListener('load', see);
  }
  const realFetch = window.fetch.bind(window), RealRequest = window.Request;
  const placeOf = raw => {
    let u;
    try { u = new URL(raw, document.baseURI); } catch { return null; }
    if ((u.protocol !== 'https:' && u.protocol !== 'http:') || u.port || u.hostname.startsWith(prefix)) return null;
    if (u.hostname !== own && (u.hostname.includes('.') || u.hostname === 'localhost')) return null;
    return base + '/.scarlett/call/' + u.hostname + u.pathname + u.search;
  };
  const mode = location.origin === base ? 'same-origin' : 'cors';
  window.fetch = (input, init) => {
    const request = input instanceof RealRequest ? input : null;
    const to = placeOf(request ? request.url : String(input));
    if (!to) return realFetch(input, init);
    const headers = new Headers((init && init.headers) || (request ? request.headers : undefined));
    headers.set('X-Scarlett', '1');
    const more = Object.assign({}, init, { headers, mode, credentials: 'omit' });
    if (!request) return realFetch(to, more);
    const method = more.method || request.method;
    if (method === 'GET' || method === 'HEAD' || more.body !== undefined) return realFetch(to, Object.assign({ method }, more));
    return request.clone().arrayBuffer().then(body => realFetch(to, Object.assign({}, more, { method, body })));
  };
  const open = XMLHttpRequest.prototype.open;
  XMLHttpRequest.prototype.open = function (method, url, ...rest) {
    const to = placeOf(String(url));
    open.call(this, method, to || url, ...rest);
    if (to) this.setRequestHeader('X-Scarlett', '1');
  };
  const beacon = navigator.sendBeacon.bind(navigator);
  navigator.sendBeacon = (url, data) => beacon(placeOf(String(url)) || url, data);
  const post = (path, body, level) => realFetch(base + path, { method: 'POST', headers: { 'X-Scarlett': String(level || 0) }, body: String(body).slice(0, 4000), mode, credentials: 'omit' }).catch(() => {});
  window.GetParentResourceName = () => id;
  window.invokeNative = (what, value) => { if (what === 'openUrl') post('/.scarlett/link', value); };
  const text = v => { if (typeof v === 'string') return v; if (v instanceof Error) return v.stack || String(v); try { return JSON.stringify(v); } catch { return String(v); } };
  for (const [name, level] of [['log', 0], ['info', 0], ['warn', 1], ['error', 2]]) {
    const real = console[name].bind(console);
    console[name] = (...all) => { real(...all); post('/.scarlett/log', all.map(text).join(' '), level); };
  }
  window.addEventListener('error', e => { if (e.message) post('/.scarlett/log', e.message + (e.filename ? ' (' + e.filename.replace(base + '/', '') + ':' + e.lineno + ')' : ''), 2); });
  window.addEventListener('unhandledrejection', e => post('/.scarlett/log', 'unhandled rejection: ' + text(e.reason), 2));
})();)js";

}  // namespace scarlett::nui

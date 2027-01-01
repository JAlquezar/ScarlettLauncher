// SPDX-License-Identifier: Apache-2.0
// Whether anything of a page is seen. Each page looks at itself once in each second and says it to the one that holds them all, which takes
// out of the view the ones that are empty: Chromium does not paint what is outside, and the clocks, the sound and the messages go on.
// When in doubt, a page is seen: taking one that has something out of the view would be worse than painting one that has nothing.
#pragma once

namespace scarlett::nui {

inline constexpr const char* kRestScript = R"js(
(() => {
  'use strict';
  if (window === window.top || window.parent !== window.top) return;
  const AFTER = 3000, MANY = 4000;
  const drawn = /^(img|canvas|video|iframe|embed|object|input|textarea|select|button|progress|meter|svg|hr|frame)$/i;
  const clear = c => c === 'transparent' || (/^rgba\(/.test(c) ? /, 0\)$/.test(c) : /\/ 0\)$/.test(c));
  const inside = r => r.width > 0 && r.height > 0 && r.right > 0 && r.bottom > 0 && r.left < innerWidth && r.top < innerHeight;
  const added = (e, which) => { const c = getComputedStyle(e, which).content; return c !== 'none' && c !== 'normal'; };
  const writes = e => {
    for (const n of e.childNodes) {
      if (n.nodeType !== 3 || !n.data.trim()) continue;
      const range = document.createRange();
      range.selectNodeContents(n);
      if ([...range.getClientRects()].some(inside)) return true;
    }
    return false;
  };
  const paints = (e, s) => {
    if (writes(e) || s.boxShadow !== 'none' || added(e, '::before') || added(e, '::after')) return true;
    const filled = !clear(s.backgroundColor) || s.backgroundImage !== 'none';
    if (filled && (e === document.documentElement || e === document.body)) return true;  // theirs fills the whole page, whatever their size
    if (!inside(e.getBoundingClientRect())) return false;
    return drawn.test(e.localName) || e.localName.includes('-') || (e.localName === 'audio' && e.controls) || filled
      || (s.backdropFilter && s.backdropFilter !== 'none') || (s.outlineStyle !== 'none' && parseFloat(s.outlineWidth) > 0)
      || ['Top', 'Right', 'Bottom', 'Left'].some(k => parseFloat(s['border' + k + 'Width']) > 0 && !clear(s['border' + k + 'Color']));
  };
  const seen = () => {
    if (document.getAnimations().some(a => a.playState === 'running')) return true;
    if ([...document.querySelectorAll('audio,video')].some(m => !m.paused)) return true;
    const left = [document.documentElement];
    for (let n = 0; left.length; ++n) {
      if (n > MANY) return true;
      const e = left.pop(), s = getComputedStyle(e);
      if (s.display === 'none' || s.opacity === '0') continue;
      if (s.visibility === 'visible' && paints(e, s)) return true;
      if (e.shadowRoot) left.push(...e.shadowRoot.children);
      left.push(...e.children);
    }
    return false;
  };
  let since = 0, told = true;
  const say = now => { if (now !== told) { told = now; window.parent.postMessage({ scarlettSeen: now }, '*'); } };
  const wake = () => { since = performance.now(); say(true); };
  setInterval(() => {
    if (document.readyState !== 'complete' || seen()) { since = 0; say(true); return; }
    since = since || performance.now();
    if (performance.now() - since >= AFTER) say(false);
  }, 1000);
  // Something may come out of a message, or of a change in what has a place on the page, and it may need frames for that: it has them already.
  window.addEventListener('message', e => { if (e.source === window.parent) wake(); }, true);
  const placed = n => n.nodeType === 1 && n.getClientRects().length > 0;
  new MutationObserver(all => {
    if (!told && all.some(m => placed(m.target.nodeType === 1 ? m.target : m.target.parentElement || m.target) && m.target !== document.documentElement && m.target !== document.body || [...m.addedNodes].some(placed))) wake();
  }).observe(document, { subtree: true, childList: true, attributes: true, characterData: true });
})();)js";

}  // namespace scarlett::nui

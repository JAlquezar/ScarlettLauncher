// The panel of Scarlett inside of the game (Apache-2.0). The plugin says what there is and this draws it. What is done here goes to it
// by name: "set/voiceVolume", "bind/phone", "run"... and "launcher" for what only the launcher can do.
'use strict';

const at = id => document.getElementById(id);
const tell = (name, body = '') => fetch(`https://${GetParentResourceName()}/${name}`, { method: 'POST', body: String(body) }).catch(() => {});
const order = what => tell('launcher', JSON.stringify(what));
const make = (tag, text, name) => { const e = document.createElement(tag); if (text != null) e.textContent = text; if (name) e.className = name; return e; };
const fill = (text, ...values) => text.replace(/\{(\d)\}/g, (_, n) => values[n]);
const drawing = (path, name) => {
  const svg = document.createElementNS('http://www.w3.org/2000/svg', 'svg'), line = document.createElementNS('http://www.w3.org/2000/svg', 'path');
  svg.setAttribute('viewBox', '0 0 24 24');
  svg.setAttribute('class', name ?? '');
  line.setAttribute('d', path);
  svg.append(line);
  return svg;
};
const STAR = 'M12 3l2.7 5.8 6.3.8-4.6 4.4 1.2 6.3L12 17.2 6.4 20.3l1.2-6.3L3 9.6l6.3-.8z', LOCK = 'M6 11h12v9H6zM8.5 11V7.5a3.5 3.5 0 0 1 7 0V11';

const TABS = ['servers', 'settings', 'keys', 'console'];
let state = { tab: 'servers', language: 'en', launcher: null, server: '', version: '', clean: false, values: {}, keys: [] };
let words = WORDS.en, told = null, tab = 'servers';
const value = name => state.values[name] ?? '';

// ---------------------------------------------------------------- the lines of a tab

let rows = [];                // of now: { id, element, enter, left, right, note, sure, drop, usual }
const chosen = {};            // by tab, the id of the line where the player is. "tabs": the ones of above
let sure = '';                // a line that was pressed once and asks for another
const index = () => rows.findIndex(r => r.id === chosen[tab]);
const current = () => rows[index()];

function line(id, label, more = {}) {
  const element = make('div');
  element.setAttribute('role', 'option');
  element.append(make('b', label));
  for (const part of more.parts ?? []) if (part) element.append(part);
  const row = { id, label, element, ...more };
  element.addEventListener('mousemove', () => { if (!asking && !catching && chosen[tab] !== id) { chosen[tab] = id; sure = ''; mark(); } });
  element.addEventListener('click', () => { if (catching) return; chosen[tab] = id; mark(); row.enter?.(); });
  return row;
}
const head = text => ({ element: make('h3', text) });
const plain = text => ({ element: make('p', text) });

/// "‹ value ›": with the arrows, or with the mouse.
function turns(text, left, right) {
  const all = make('span'), less = make('i', '‹'), more = make('i', '›');
  less.addEventListener('click', e => { e.stopPropagation(); left(); });
  more.addEventListener('click', e => { e.stopPropagation(); right(); });
  all.append(less, text, more);
  return all;
}

function show(list) {
  const box = at('rows'), was = box.scrollTop;
  rows = list.filter(r => r.id);
  box.replaceChildren(...list.map(r => r.element));
  box.scrollTop = was;
  if (chosen[tab] !== 'tabs' && index() < 0) chosen[tab] = rows[0]?.id;
  mark();
}

/// Only what changes when the player goes from one line to another.
function mark() {
  const here = current();
  for (const r of rows) {
    r.element.classList.toggle('on', r === here);
    r.element.classList.toggle('sure', r === here && sure === r.id);
    r.element.setAttribute('aria-selected', r === here);
  }
  here?.element.scrollIntoView({ block: 'nearest' });
  if (here === rows[0]) at('rows').scrollTop = 0;  // with its heading
  at('tabs').classList.toggle('on', chosen[tab] === 'tabs');
  drawAbout(here);
  drawKeys(here);
}

function drawAbout(row) {
  const all = [];
  if (row?.server) all.push(...aboutServer(row.server));
  else if (row?.news) all.push(...aboutNews(row.news));
  else if (row) {
    all.push(make('h2', row.label));
    for (const text of [row.note, catching === row.id && words.pressNote]) if (text) all.push(make('p', text));
  }
  for (const text of [row?.warning, row && sure === row.id && row.sure, tab === 'settings' && state.launcher === false && words.closedSettings]) if (text) all.push(make('p', text, 'warn'));
  at('about').replaceChildren(...all);
}

function drawKeys(row) {
  const all = [];
  const key = (name, does, button) => { const s = make('span'); s.append(make('kbd', name), ...(button && state.pad ? [make('kbd', button)] : []), does); all.push(s); };
  const [accept, back] = written();
  if (catching) key('Esc', words.back, back);
  else {
    if (tab === 'console') key('Enter', words.run, accept);
    else if (row?.enter && (row.does || row.drop || !row.left)) key('Enter', row.does ?? words.change, accept);
    if (row?.left) key('← →', row.drop ? words.gamepad : words.change);
    if (row?.drop) { key(words.erase, words.none); key('⌫', words.usual); }
    if (row?.server) key('F', words.favorite);
    if (tab === 'servers' && state.launcher) { key('R', words.again); key('/', words.search); }
    key(tab === 'console' ? 'Ctrl Tab' : 'Q E', words.tab);
    key('Esc', words.close, back);
  }
  const box = at('rows');
  if (tab !== 'console' && box.scrollHeight > box.clientHeight + 4) all.push(make('span', `${index() + 1} / ${rows.length}`, 'count'));
  at('keys').replaceChildren(...all);
}

function move(by) {
  sure = '';
  const now = index(), next = now + by;
  if (chosen[tab] === 'tabs') { if (by > 0) chosen[tab] = rows[0]?.id; }
  else if (next < 0) chosen[tab] = 'tabs';
  else chosen[tab] = rows[Math.min(next, rows.length - 1)]?.id;
  mark();
}

function go(to) {
  if (catching) stopCatching();
  tab = to;
  sure = '';
  document.activeElement?.blur();
  tell('tab', tab);
  draw();
  at('rows').scrollTop = 0;
  if (tab === 'console') at('order').focus();
}
const turnTab = by => go(TABS[(TABS.indexOf(tab) + by + TABS.length) % TABS.length]);

function draw() {
  at('tabs').replaceChildren(...TABS.map(t => {
    const b = make('b', words[t], t === tab ? 'open' : '');
    b.setAttribute('role', 'tab');
    b.addEventListener('click', () => go(t));
    return b;
  }));
  at('where').textContent = `${state.server ? fill(words.playing, state.server) : words.alone}  ·  ${fill(words.version, state.version)}`;
  at('lists').hidden = tab === 'console';
  at('console').hidden = tab !== 'console';
  at('search').hidden = tab !== 'servers' || state.launcher === false;
  at('search').placeholder = words.searchHere;
  at('filter').placeholder = words.filter;
  at('order').placeholder = words.order;
  if (tab === 'console') { rows = []; drawHints(); drawKeys(); if (!at('lines').childNodes.length) drawLines(); }
  else show({ servers: serverRows, settings: settingRows, keys: keyRows }[tab]());
  if (tab === 'settings') drawMoves();
}

// ---------------------------------------------------------------- servers

let launcher = { list: [], news: [], looking: false, entry: { phase: '' }, here: '' };
const VIEWS = ['all', 'rising', 'favorites', 'recent'];
let view = 'all';
const typed = () => at('search').value.trim();
const isAddress = text => /^(https?:\/\/)?(\[[0-9a-f:]+\]|[a-z0-9-]+(\.[a-z0-9-]+)+|localhost)(:\d{1,5})?\/?$/i.test(text) || /^[a-z0-9]{4}([- ][a-z0-9]{4}){2}$/i.test(text);

function enter(row, address, name) {
  if (state.server && sure !== row.id) { sure = row.id; return mark(); }
  sure = '';
  started = true;
  order({ do: 'enter', address, name });
}

function serverRows() {
  if (state.launcher === false) return [line('closed', words.closed, { note: words.closedNote }), ...leaveRow()];
  const text = typed().toLowerCase(), leaving = state.server ? fill(words.sureLeave, state.server) : '', list = launcher.list;
  const all = [];
  if (isAddress(typed()) && !list.some(s => s.address === typed())) {
    const r = line('direct', fill(words.direct, typed()), { note: words.directNote, does: words.enter, sure: leaving });
    r.enter = () => enter(r, typed(), typed());
    all.push(r);
  }
  if (!text) {
    const quick = line('quick', words.quick, { note: words.quickNote, does: words.enter, sure: leaving });
    quick.enter = () => { if (state.server && sure !== 'quick') { sure = 'quick'; return mark(); } sure = ''; started = true; order({ do: 'quick' }); };
    all.push(quick, ...leaveRow());
    all.push(...newsRow());
    const turn = by => { view = VIEWS[(VIEWS.indexOf(view) + by + VIEWS.length) % VIEWS.length]; draw(); };
    all.push(line('view', words.view, { enter: () => turn(1), left: () => turn(-1), right: () => turn(1), parts: [turns(words[view], () => turn(-1), () => turn(1))] }));
  }
  // When nobody is filling up, the ones with more people.
  const rising = !text && view === 'rising', some = rising && list.some(s => s.gained > 0);
  const fits = list.filter(s => text ? `${s.name} ${s.tags.join(' ')} ${s.region} ${s.shown}`.toLowerCase().includes(text) : rising ? s.up !== false && (some ? s.gained > 0 : s.players > 0) : view === 'favorites' ? s.favorite : view === 'recent' ? s.last > 0 : true);
  const rank = s => (s.up === false ? 2 : s.up ? 0 : 1);
  fits.sort((a, b) => (rising ? (b.gained ?? 0) - (a.gained ?? 0) || b.players - a.players : view === 'recent' && !text ? b.last - a.last : rank(a) - rank(b) || b.favorite - a.favorite || b.players - a.players || (a.ping ?? 9999) - (b.ping ?? 9999)) || a.name.localeCompare(b.name));
  for (const s of fits) {
    const star = drawing(STAR, s.favorite ? 'star full' : 'star');
    star.addEventListener('click', e => { e.stopPropagation(); order({ do: 'favorite', address: s.address }); });
    const here = launcher.here && s.address === launcher.here;
    const r = line(s.address, s.name, { server: s, does: words.enter, sure: leaving, parts: [
      (s.password || s.list) && drawing(LOCK),
      here && make('span', words.here),
      s.gained > 0 && s.up !== false && make('span', `+${s.gained}`, 'gained'),
      make('span', s.max > 0 && s.up !== false ? `${s.players} / ${s.max}` : '', 'people'),
      make('span', s.up === false ? '-' : s.ping != null ? `${s.ping} ms` : '', 'ping' + (s.ping == null ? '' : s.ping < 70 ? ' good' : s.ping > 140 ? ' slow' : ''))] });
    r.element.prepend(star);
    r.element.classList.toggle('down', s.up === false);
    if (!here) r.enter = () => enter(r, s.address, s.name);
    all.push(r);
  }
  if (fits.length === 0) all.push(plain(state.launcher === null ? words.wait : launcher.looking ? words.looking : text ? words.noneFound : { all: words.noneAll, rising: words.noneRising, favorites: words.noneFavorites, recent: words.noneRecent }[view]));
  else if (launcher.looking) all.push(plain(words.looking));
  return all;
}
const leaveRow = () => (state.server ? [line('leave', fill(words.leave, state.server), { note: words.leaveNote, does: words.pick, enter: () => tell('run', '/disconnect') })] : []);

function ago(seconds) {
  const gone = Math.max(0, Date.now() / 1000 - seconds), say = new Intl.RelativeTimeFormat(state.language, { numeric: 'auto' });
  return gone < 3600 ? say.format(-Math.round(gone / 60), 'minute') : gone < 86400 ? say.format(-Math.round(gone / 3600), 'hour') : say.format(-Math.round(gone / 86400), 'day');
}

function aboutServer(s) {
  const facts = make('dl');
  const fact = (name, what) => { if (what !== '' && what != null) facts.append(make('dt', name), make('dd', what)); };
  fact(words.players, s.max > 0 ? `${s.players} / ${s.max}` : '');
  fact(words.gained, s.gained > 0 ? `+${s.gained}` : '');
  fact(words.ping, s.ping != null ? `${s.ping} ms` : '');
  fact(words.region, s.region);
  fact(words.runs, s.version);
  fact(words.needs, s.mods > 0 ? s.mods : '');
  fact(words.last, s.last > 0 ? ago(s.last) : '');
  return [make('h2', s.name), s.about && make('p', s.about), s.tags.length > 0 && make('p', s.tags.map(t => '#' + t).join('  ')), facts, make('p', s.shown),
    s.password && make('p', words.password), s.list && make('p', words.guests),
    (s.note || s.up !== true) && make('p', s.note || (s.up === false ? words.silent : words.unknown), s.up === false || s.note ? 'warn' : '')].filter(Boolean);
}

let reading = 0;
function newsRow() {
  const all = launcher.news;
  if (all.length === 0) return [];
  reading %= all.length;
  const turn = by => { reading = (reading + by + all.length) % all.length; draw(); };
  const row = line('news', words.news, { enter: () => turn(1), left: () => turn(-1), right: () => turn(1), parts: [turns(`${reading + 1} / ${all.length}`, () => turn(-1), () => turn(1))] });
  row.news = all[reading];
  return [row];
}
function aboutNews(n) {
  const day = n.date && new Intl.DateTimeFormat(state.language, { day: 'numeric', month: 'long', timeZone: 'UTC' }).format(new Date(n.date));
  return [make('h2', n.title), make('p', day || words.notice), n.text && make('p', n.text)].filter(Boolean);
}

// ---------------------------------------------------------------- what the launcher asks before entering

let asking = null, pick = 0, asked = '', started = false;

function size(bytes) {
  const mb = bytes / 1048576, say = n => n.toLocaleString(state.language, { maximumFractionDigits: n < 10 ? 1 : 0 });
  return mb >= 1024 ? `${say(mb / 1024)} GB` : mb >= 0.1 ? `${say(mb)} MB` : `${say(Math.max(1, bytes / 1024))} KB`;
}

function question(e) {
  const answer = more => () => order({ do: 'answer', number: e.number, ...more });
  const yes = (text, more = {}) => [text, answer({ yes: true, ...more })], no = [words.no, answer({ yes: false })], stop = [words.cancel, () => order({ do: 'cancel' })];
  const titled = (title, text, ...choices) => ({ title: fill(title, e.server || e.address), text, choices });
  switch (e.phase) {
    case 'looking': return titled(words.lookingAt, words.moment, stop);
    case 'joining': return titled(words.joining, words.moment, stop);
    case 'waiting': return titled(words.waiting, e.text, stop);
    case 'inside': return titled(words.inside, words.insideText, [words.ok, () => order({ do: 'cancel' })]);
    case 'failed': return titled(e.server || e.address ? words.failed : words.failedAny, e.text, [words.ok, () => order({ do: 'cancel' })]);
    case 'ask': break;
    default: return null;
  }
  const secret = remember => [remember ? words.remember : words.once, () => { if (at('secret').value) order({ do: 'answer', number: e.number, yes: true, remember, text: at('secret').value }); else at('secret').focus(); }];
  switch (e.ask) {
    case 'rules': return titled(words.rules, e.text, yes(words.accept), no);
    case 'password': return { ...titled(words.passwordOf, e.text, secret(false), secret(true), no), secret: true };
    case 'silent': return titled(words.silentTitle, e.text, yes(words.tryIt), no);
    case 'download': return titled(words.download, `${e.bytes < 0 ? words.filesUnknown : fill(words.files, e.files, size(e.bytes))}\n\n${words.downloadText}`, yes(words.yesOnce), yes(words.yesAlways, { always: true }), no);
    case 'otherKey': return { ...titled(words.otherKey, e.text, yes(words.trust), no), careful: true };
    default: return null;
  }
}

function drawEntry() {
  const e = launcher.entry ?? { phase: '' }, guide = !e.phase && tab === 'settings' && state.wheel?.guide ? state.wheel : null, now = JSON.stringify([e, state.language, guide && [guide.guide, guide.which, guide.again]]);
  if (now === asked) return;
  asked = now;
  // How the one of before ended was already said.
  if (e.phase === 'inside' && !started) { order({ do: 'cancel' }); return; }
  if (e.phase && e.phase !== 'inside' && e.phase !== 'failed') started = true;
  const was = asking;
  asking = guide ? wheelQuestion(guide) : question(e);
  if (e.phase === 'inside') { started = false; setTimeout(() => order({ do: 'cancel' }), 4000); }
  at('veil').hidden = !asking;
  if (!asking) { if (was) { at('secret').value = ''; at('secret').blur(); } return; }
  at('title').textContent = asking.title;
  at('text').textContent = asking.text;
  at('seen').hidden = !asking.seen;
  at('text').scrollTop = 0;
  at('secret').hidden = !asking.secret;
  pick = asking.careful ? asking.choices.length - 1 : 0;
  drawChoices();
  if (asking.secret) { at('secret').value = ''; at('secret').focus(); } else document.activeElement?.blur();
}

function drawChoices() {
  at('choices').replaceChildren(...asking.choices.map(([text, does], i) => {
    const e = make('div', text, i === pick ? 'on' : '');
    e.setAttribute('role', 'option');
    e.addEventListener('mousemove', () => { if (pick !== i) { pick = i; drawChoices(); } });
    e.addEventListener('click', does);
    return e;
  }));
}

function keyInQuestion(e) {
  const all = asking.choices;
  if (e.key === 'Enter' && e.repeat) ;  // still the one that opened this
  else if (e.key === 'Escape') all[all.length - 1][1]();
  else if (e.key === 'Enter') all[pick][1]();
  else if (e.key === 'ArrowDown' || e.key === 'ArrowUp' || e.key === 'Tab') {
    const by = e.key === 'ArrowUp' || e.shiftKey ? -1 : 1, text = at('text');
    // A long text is read before going on.
    if (e.key !== 'Tab' && text.scrollHeight > text.clientHeight + 4 && (by > 0 ? text.scrollTop + text.clientHeight < text.scrollHeight - 4 : pick === 0 && text.scrollTop > 0)) text.scrollTop += by * text.clientHeight * 0.8;
    else { pick = (pick + by + all.length) % all.length; drawChoices(); }
  } else return;
  e.preventDefault();
}

// ---------------------------------------------------------------- settings

let microphones = null, level = 0;
const put = (name, what) => { state.values[name] = String(what); tell(`set/${name}`, what); draw(); };

function choice(id, label, note, all, now, set) {
  const i = Math.max(0, all.findIndex(c => c[0] === now)), turn = by => set(all[(i + by + all.length) % all.length][0]);
  return line(id, label, { note, enter: () => turn(1), left: () => turn(-1), right: () => turn(1), parts: [turns(all[i][1], () => turn(-1), () => turn(1))] });
}
const yesNo = name => choice(name, words[name], words[name + 'Note'], [['true', words.yes], ['false', words.off]], value(name), v => put(name, v));
function slider(name, least, most, step, text) {
  const now = Number(value(name)) || 0, bar = make('span', null, 'bar');
  bar.style.setProperty('--full', (now - least) / (most - least));
  const turn = by => put(name, Math.min(most, Math.max(least, (Math.round(now / step) + by) * step)));
  return line(name, words[name], { note: words[name + 'Note'], left: () => turn(-1), right: () => turn(1), parts: [bar, turns(text(now), () => turn(-1), () => turn(1))] });
}

// The steering wheel: only when there is one.
let moves = {};
const MOVING = { wheelTurn: 'turn', wheelGas: 'gas', wheelBrake: 'brake', seen: 'seen' };
function drawMoves() { for (const id in MOVING) at(id)?.style.setProperty('--full', (moves[MOVING[id]] ?? 0) / 100); }

function wheelQuestion(w) {
  const name = w.guide[0].toUpperCase() + w.guide.slice(1), button = { VIEW: 'View', MENU: 'Menu' }[w.which] ?? w.which;
  const choices = [[words.cancel, () => tell('wheel/cancel')]];
  if (w.skip) choices.unshift([words.skip, () => tell('wheel/skip')]);
  return { title: fill(words[`wheel${name}`], button), text: (w.again ? `${words.wheelAgain}\n\n` : '') + fill(words[`wheel${name}Text`], button, w.at, w.of), choices, seen: !['still', 'button'].includes(w.guide) };
}

function wheelRows() {
  const w = state.wheel;
  if (!w) return [];
  const on = choice('wheelOn', words.wheelOn, [w.name, words.wheelOnNote].filter(Boolean).join('\n\n'), [[true, words.yes], [false, words.off]], !w.off, v => tell('wheel/on', v ? 1 : 0));
  if (w.off) return [head(words.wheel), on];
  const set = (name, now) => { w[name] = now; tell(`wheel/${name}`, now); draw(); };
  const number = (name, least, most, step, text, more = {}) => {
    const bar = make('span', null, 'bar'), turn = by => set(name, Math.min(most, Math.max(least, (Math.round(w[name] / step) + by) * step)));
    bar.style.setProperty('--full', (w[name] - least) / (most - least));
    return line(name, words[name], { note: words[`${name}Note`], left: () => turn(-1), right: () => turn(1), parts: [bar, turns(text(w[name]), () => turn(-1), () => turn(1))], ...more });
  };
  const guide = line('wheelGuide', words.wheelGuide, { note: words.wheelGuideNote, does: words.begin, enter: () => tell('wheel/guide'), warning: w.ready ? '' : words.wheelNeeds, parts: [!w.ready && make('span', '!', 'warn')] });
  if (!w.ready) return [head(words.wheel), on, guide];
  const bar = (id, name) => { const b = make('span', null, name); b.id = id; return b; };
  const degrees = n => fill(words.turned, n), percent = n => `${n} %`;
  return [
    head(words.wheel), on,
    line('wheelNow', words.wheelNow, { note: words.wheelNowNote, warning: w.whole ? '' : words.wheelLost, parts: [bar('wheelTurn', 'bar turn'), bar('wheelBrake', 'bar short'), bar('wheelGas', 'bar short level')] }),
    guide,
    line('wheelButtons', words.wheelButtons, { note: words.wheelButtonsNote, does: words.begin, enter: () => tell('wheel/buttons'), parts: [make('span', w.buttons)] }),
    number('lock', 90, w.degrees, 30, degrees), number('degrees', 180, 2520, 30, degrees), number('dead', 0, 30, 1, percent), number('curve', 50, 250, 10, n => percent(n - 100)),
    w.motor && number('force', 0, 100, 5, percent, { note: [words.forceNote, w.push === 0 && words.forceLooks].filter(Boolean).join('\n\n'), warning: w.stopped ? words.forceStopped : '' }),
    line('wheelForget', words.wheelForget, { note: words.wheelForgetNote, sure: words.sureForget, enter: () => { if (sure !== 'wheelForget') { sure = 'wheelForget'; return mark(); } sure = ''; tell('wheel/forget'); mark(); } }),
  ].filter(Boolean);
}

function settingRows() {
  const mics = microphones?.length ? [['', words.windows], ...microphones.map(m => [m[0], m[1]])] : [['', microphones ? words.noMicrophone : words.moment]];
  const meter = make('span', null, 'bar level');
  meter.id = 'level';
  meter.style.setProperty('--full', level / 100);
  const mic = choice('microphone', words.microphone, words.microphoneNote, mics, microphones?.find(m => m[2])?.[0] ?? '', id => { for (const m of microphones ?? []) m[2] = m[0] === id; tell('microphone', id); draw(); });
  mic.element.insertBefore(meter, mic.element.lastChild);
  const far = state.keys.find(k => k[0] === 'voicerange');
  return [
    head(words.voice), yesNo('voiceEnabled'), mic,
    choice('clean', words.clean, words.cleanNote, [[true, words.yes], [false, words.off]], state.clean, on => { state.clean = on; tell('clean', on ? 1 : 0); draw(); }),
    choice('voicePushToTalk', words.voicePushToTalk, words.voicePushToTalkNote, [['true', fill(words.hold, value('keyVoicePtt') || 'V')], ['false', words.open]], value('voicePushToTalk'), v => put('voicePushToTalk', v)),
    slider('voiceVolume', 0, 150, 5, n => `${n} %`), slider('voiceRangeMeters', 10, 120, 5, n => fill(words.metres, n)),
    line('distance', words.distance, { note: words.distanceNote, does: words.keys, enter: far && (() => { chosen.keys = 'voicerange'; go('keys'); }), parts: [far ? far[2] === '-' ? make('span', words.none) : make('kbd', far[2]) : make('span', words.distanceNone)] }),
    ...wheelRows(),
    head(words.privacy), ...['homeGuard', 'askDownload', 'returnsAlone', 'pingServers', 'streamerPrivacy'].map(yesNo),
    head(words.menu), choice('language', words.language, words.languageNote, [['en', 'English'], ['es', 'Español'], ['pt', 'Português']], state.language, v => { state.language = v; words = WORDS[v]; put('language', v); }),
    choice('textSize', words.textSize, words.textSizeNote, [['100', words.textNormal], ['115', words.textBig], ['130', words.textBigger]], value('textSize') || '100', v => put('textSize', v)),
  ];
}

// ---------------------------------------------------------------- keys

const OWN = [['keyMenu', null, 'F1'], ['keyChat', 'padChat', 'Y'], ['keyScoreboard', 'padScoreboard', 'F2'], ['keyCharacter', 'padCharacter', 'F3'], ['keyShop', 'padShop', 'F11'], ['keyVoicePtt', 'padVoice', 'V'], ['keyVoiceRadio', null, 'B']];
const PADS = ['none', 'lb_up', 'lb_down', 'lb_left', 'lb_right', 'rb_up', 'rb_down', 'rb_left', 'rb_right', 'back', 'touchpad', 'l3_r3'];
const ARROWS = { up: '↑', down: '↓', left: '←', right: '→' };
/// As they are written on the gamepad that is in use: what accepts, what goes back, the two of the top, the one of the middle and the sticks.
const WRITTEN = { Xbox: ['A', 'B', 'LB', 'RB', 'View', 'LS + RS'], 'DualShock 4': ['✕', '○', 'L1', 'R1', 'Share', 'L3 + R3'], DualSense: ['✕', '○', 'L1', 'R1', 'Create', 'L3 + R3'], 'Switch Pro': ['B', 'A', 'L', 'R', '−', 'LS + RS'] };
const written = () => WRITTEN[state.pad] ?? WRITTEN.Xbox;
function padName(id) {
  const [, , left, right, middle, sticks] = written(), [side, way] = String(id).split('_');
  return id === 'back' ? middle : id === 'touchpad' ? 'Touchpad' : id === 'l3_r3' ? sticks : ARROWS[way] ? `${side === 'lb' ? left : right} + ${ARROWS[way]}` : '';
}
/// As the browser calls the keys, and as the plugin does.
const KEYS = { Tab: 'TAB', Insert: 'INSERT', Home: 'HOME', End: 'END', PageUp: 'PAGEUP', PageDown: 'PAGEDOWN', Backquote: 'GRAVE', Space: 'SPACE', CapsLock: 'CAPITAL', Enter: 'RETURN', NumpadEnter: 'RETURN', Pause: 'PAUSE', ScrollLock: 'SCROLL', NumLock: 'NUMLOCK',
  ArrowUp: 'UP', ArrowDown: 'DOWN', ArrowLeft: 'LEFT', ArrowRight: 'RIGHT', ShiftLeft: 'LSHIFT', ShiftRight: 'RSHIFT', ControlLeft: 'LCONTROL', ControlRight: 'RCONTROL', AltLeft: 'LMENU', AltRight: 'RMENU', ContextMenu: 'APPS',
  NumpadMultiply: 'MULTIPLY', NumpadAdd: 'ADD', NumpadSubtract: 'SUBTRACT', NumpadDecimal: 'DECIMAL', NumpadDivide: 'DIVIDE', Comma: 'COMMA', Period: 'PERIOD', Minus: 'MINUS', Equal: 'PLUS', Semicolon: 'SEMICOLON', Slash: 'SLASH', Quote: 'APOSTROPHE', BracketLeft: 'LBRACKET', BracketRight: 'RBRACKET', Backslash: 'BACKSLASH', IntlBackslash: 'OEM_102' };
/// The place of these changes with the keyboard of each country, so the number that Windows gives them is what counts.
const PLACES = { 186: 'SEMICOLON', 187: 'PLUS', 188: 'COMMA', 189: 'MINUS', 190: 'PERIOD', 191: 'SLASH', 192: 'GRAVE', 219: 'LBRACKET', 220: 'BACKSLASH', 221: 'RBRACKET', 222: 'APOSTROPHE', 226: 'OEM_102' };
const ONLY_OWN = /^(TAB|INSERT|HOME|END|PAGEUP|PAGEDOWN|TILDE|F\d{1,2}|[A-Z0-9])$/;

function nameOf(e) {
  if (e.keyCode >= 65 && e.keyCode <= 90) return String.fromCharCode(e.keyCode);
  if (/^Digit\d$/.test(e.code)) return e.code.slice(5);
  if (/^Numpad\d$/.test(e.code)) return 'NUMPAD' + e.code.slice(6);
  if (/^F([1-9]|1[0-2])$/.test(e.code)) return e.code;
  return PLACES[e.keyCode] ?? KEYS[e.code] ?? '';
}

let catching = '', wrong = '';
function startCatching(id) { catching = id; wrong = ''; tell('typing', 2); draw(); }
function stopCatching() { catching = ''; tell('typing', 0); }
/// For the warning: a key that two things have.
const same = key => (key === 'TILDE' ? 'GRAVE' : key);

function keyRows() {
  const uses = new Map(), use = (key, label) => { if (key && key !== 'NONE' && key !== '-') uses.set(same(key), [...(uses.get(same(key)) ?? []), label]); };
  for (const [name] of OWN) use(value(name), words[name]);
  for (const [, label, key] of state.keys) use(key, label);
  const row = (id, label, key, note, more, set) => {
    const others = (uses.get(same(key)) ?? []).filter(l => l !== label), none = !key || key === 'NONE' || key === '-';
    return line(id, label, {
      note, enter: () => startCatching(id), drop: () => set('NONE'), usual: () => set('default'), set,
      warning: catching === id && wrong ? wrong : others.length ? fill(words.both, others.join(', ')) : '',
      ...more, parts: [...(more.parts ?? []), catching === id ? make('span', words.press) : none ? make('span', words.none) : make('kbd', key), others.length > 0 && make('span', '!', 'warn')],
    });
  };
  const all = [head(words.own)];
  for (const [name, pad, usual] of OWN) {
    const more = { own: true };
    if (pad) {
      const now = Math.max(0, PADS.indexOf(value(pad)));
      const turn = by => put(pad, PADS[(now + by + PADS.length) % PADS.length]);
      Object.assign(more, { left: () => turn(-1), right: () => turn(1), parts: [now > 0 && make('span', padName(PADS[now]), 'pad')] });
    }
    all.push(row(name, words[name], value(name), pad ? `${fill(words.pad, padName(value(pad)) || words.padNone)}\n${words.padNote}` : name === 'keyMenu' ? words.menuNone : '', more, key => put(name, key === 'default' ? usual : key)));
  }
  all.push(head(words.ofServer));
  for (const [command, label, key] of state.keys) all.push(row(command, label, key, fill(words.resource, command), {}, now => { tell(`bind/${encodeURIComponent(command)}`, now === 'NONE' ? 'none' : now); }));
  if (state.keys.length === 0) all.push(plain(state.server ? words.noKeys : words.noServer));
  return all;
}

function caught(name) {
  const row = rows.find(r => r.id === catching);
  if (!row) return stopCatching();
  if (row.own && name === 'GRAVE') name = 'TILDE';
  if (!name || (row.own && !ONLY_OWN.test(name))) { wrong = row.own ? words.notThat : words.notThatServer; return draw(); }
  stopCatching();
  row.set(name);
  draw();
}

// ---------------------------------------------------------------- console

const lines = [], past = [];
let back = 0;
const hide = text => (value('streamerPrivacy') === 'true' ? text.replace(/\b\d{1,3}(\.\d{1,3}){3}\b/g, 'x.x.x.x') : text);
const fitsFilter = l => !at('filter').value || l[2].toLowerCase().includes(at('filter').value.toLowerCase());
function lineOf([time, kind, text]) {
  const p = make('p', null, kind === 'told' ? 'told' : /\b(ERROR|FAIL|failed|exception)\b/i.test(text) ? 'bad' : /\bWARNING\b/i.test(text) ? 'warn' : '');
  p.append(make('time', time), hide(text));
  return p;
}
function drawLines() {
  const fit = lines.filter(fitsFilter);
  at('lines').replaceChildren(...(fit.length ? fit.map(lineOf) : [make('p', words.nothing)]));
  at('lines').scrollTop = at('lines').scrollHeight;
}
function addLines(all) {
  const box = at('lines'), below = box.scrollTop + box.clientHeight > box.scrollHeight - 30, first = lines.length === 0;
  lines.push(...all);
  if (first) return drawLines();
  for (const l of all.filter(fitsFilter)) box.append(lineOf(l));
  while (lines.length > 1000) { if (fitsFilter(lines.shift())) box.firstChild?.remove(); }
  if (below) box.scrollTop = box.scrollHeight;
}
function drawHints() {
  const text = at('order').value.trim().toLowerCase(), fit = text ? words.orders.filter(o => o[0].startsWith(text.split(' ')[0]) || ('/' + text).startsWith(o[0])) : [];
  at('hints').replaceChildren(...(fit.length === 1 ? [make('b', fit[0][0]), ` ${fit[0][1]}`] : fit.length ? [fit.map(o => o[0]).join('   ')] : [words.orders.map(o => o[0]).join('   ')]));
}
function runOrder() {
  const text = at('order').value.trim();
  if (!text) return;
  past.push(text);
  back = past.length;
  at('order').value = '';
  tell('run', text);
  drawHints();
}
at('order').addEventListener('input', drawHints);
at('filter').addEventListener('input', drawLines);

// ---------------------------------------------------------------- what comes from the player

at('search').addEventListener('input', () => { delete chosen.servers; draw(); });
for (const form of ['ask', 'orders']) at(form).addEventListener('submit', e => e.preventDefault());
addEventListener('focusin', e => { if (e.target.tagName === 'INPUT') tell('typing', 1); });
addEventListener('focusout', e => { if (e.target.tagName === 'INPUT' && !catching) tell('typing', 0); });

// The next part may have a field with the cursor in it, and the letter that opened it is not for it. Its text can come after the key is up.
let spare = '';
addEventListener('beforeinput', e => { if (spare && e.data?.toLowerCase() === spare) e.preventDefault(); spare = ''; }, true);
addEventListener('keydown', e => {
  if (catching) {
    e.preventDefault();
    if (e.repeat) return;
    if (e.key === 'Escape') { stopCatching(); draw(); } else caught(nameOf(e));
    return;
  }
  if (asking) return keyInQuestion(e);
  const field = document.activeElement?.tagName === 'INPUT' ? document.activeElement : null, row = current();
  const used = () => e.preventDefault();
  if (spare && e.repeat) return used();
  spare = '';
  if (e.key === 'Tab') { used(); if (e.ctrlKey || tab !== 'console') return turnTab(e.shiftKey ? -1 : 1); return (field === at('order') ? at('filter') : at('order')).focus(); }
  if (e.key === 'Escape') {
    used();
    if (field === at('search')) { if (field.value) { field.value = ''; delete chosen.servers; draw(); } field.blur(); return; }
    if (field === at('filter') && field.value) { field.value = ''; return drawLines(); }
    if (sure) { sure = ''; return mark(); }
    return tell('close');
  }
  if (tab === 'console') {
    const box = at('lines');
    if (e.key === 'Enter' && field === at('order')) { used(); runOrder(); }
    else if (e.key === 'PageUp' || e.key === 'PageDown') { used(); box.scrollTop += (e.key === 'PageUp' ? -0.8 : 0.8) * box.clientHeight; }
    else if (field === at('order') && (e.key === 'ArrowUp' || e.key === 'ArrowDown') && past.length) {
      used();
      back = Math.min(past.length, Math.max(0, back + (e.key === 'ArrowUp' ? -1 : 1)));
      field.value = past[back] ?? '';
      drawHints();
    }
    return;
  }
  if (e.key === 'ArrowDown' || e.key === 'ArrowUp') { used(); field?.blur(); return move(e.key === 'ArrowDown' ? 1 : -1); }
  if (e.key === 'Enter') { used(); if (e.repeat) return; field?.blur(); if (chosen[tab] === 'tabs') return move(1); return row?.enter?.(); }
  if (field) return;
  if (e.key === 'PageDown' || e.key === 'PageUp') { used(); return move(e.key === 'PageDown' ? 10 : -Math.min(10, Math.max(0, index()))); }
  if (e.key === 'ArrowLeft' || e.key === 'ArrowRight') {
    used();
    if (chosen[tab] === 'tabs') { const to = TABS[(TABS.indexOf(tab) + (e.key === 'ArrowLeft' ? -1 : 1) + TABS.length) % TABS.length]; if (to !== 'console') chosen[to] = 'tabs'; return go(to); }
    return (e.key === 'ArrowLeft' ? row?.left : row?.right)?.();
  }
  if (e.ctrlKey || e.altKey || e.metaKey) { if (e.ctrlKey && e.code === 'KeyF' && tab === 'servers') { used(); at('search').focus(); } return; }
  if (row?.drop && e.key === 'Delete') return row.drop();
  if (row?.drop && e.key === 'Backspace') return row.usual();
  const letter = e.key.toLowerCase();
  used();
  spare = letter;
  if (letter === 'q') turnTab(-1);
  else if (letter === 'e') turnTab(1);
  else if (tab === 'servers' && e.key === '/' && !at('search').hidden) at('search').focus();
  else if (tab === 'servers' && letter === 'r') order({ do: 'refresh' });
  else if (tab === 'servers' && letter === 'f' && row?.server) order({ do: 'favorite', address: row.server.address });
});
// The buttons of the mouse that are not for clicking can be the key of a resource.
addEventListener('mousedown', e => {
  const name = { 1: 'MOUSE_MIDDLE', 3: 'MOUSE_EXTRABTN1', 4: 'MOUSE_EXTRABTN2' }[e.button];
  if (e.button !== 0) e.preventDefault();
  if (catching && name) caught(name);
});
addEventListener('mouseup', e => { if (e.button > 2) e.preventDefault(); });

// ---------------------------------------------------------------- what comes from the plugin

addEventListener('message', e => {
  if (e.source !== window.parent) return;  // only from the plugin: the pages of the servers are in the same place
  const m = e.data ?? {};
  if (m.type === 'state') {
    state = m;
    words = WORDS[m.language] ?? WORDS.en;
    document.documentElement.lang = m.language;
    document.documentElement.style.setProperty('--scarlett-text', (Number(m.values.textSize) || 100) / 100);  // here also without a server
    const first = told === null;
    if (m.tab !== told) { told = m.tab; if (m.tab !== tab || first) { tab = m.tab; if (catching) stopCatching(); if (tab === 'console') setTimeout(() => at('order').focus()); } }
    draw();
    drawEntry();
  } else if (m.type === 'launcher') {
    const list = m.said.list ?? launcher.list, news = m.said.news ?? launcher.news, changed = list !== launcher.list || news !== launcher.news || m.said.looking !== launcher.looking || m.said.here !== launcher.here;
    launcher = { list, news, looking: !!m.said.looking, entry: m.said.entry ?? { phase: '' }, here: m.said.here ?? '' };
    if (changed && tab === 'servers') draw();
    drawEntry();
  } else if (m.type === 'microphones') { microphones = m.all; if (tab === 'settings') draw(); }
  else if (m.type === 'wheel') { moves = m.now; drawMoves(); }
  else if (m.type === 'level') { level = m.now; at('level')?.style.setProperty('--full', level / 100); }
  else if (m.type === 'lines') addLines(m.all);
});

draw();
tell('ready');

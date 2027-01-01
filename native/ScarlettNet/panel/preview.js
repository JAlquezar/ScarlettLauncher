// An invented game for preview.html. It does not go inside of the plugin.
'use strict';
{
  const asked = new URLSearchParams(location.search), language = asked.get('language') || 'en';
  document.documentElement.style.background = 'linear-gradient(160deg, #6f93a8, #31505f 55%, #1f2a22)';
  const say = data => postMessage(data, '*');
  const values = { keyChat: 'Y', keyScoreboard: 'F2', keyCharacter: 'F3', keyShop: 'F11', keyVoicePtt: 'V', keyVoiceRadio: 'B', keyMenu: 'F1', padChat: 'lb_up', padScoreboard: 'lb_down', padCharacter: 'rb_right', padShop: 'rb_left', padVoice: 'rb_down',
    voiceEnabled: 'true', voicePushToTalk: 'true', voiceVolume: '100', voiceRangeMeters: '35', homeGuard: 'true', returnsAlone: 'true', askDownload: 'true', pingServers: 'true', streamerPrivacy: 'false', textSize: asked.get('text') || '100', language };
  const keys = [['voicerange', language === 'es' ? 'Susurrar, hablar o gritar' : 'Whisper, speak or shout', 'F9'], ['admin-menu', 'Administration', 'F4'], ['+playerlist', 'Players', 'F2'], ['use', 'Use the place where you are', 'E'], ['phone', 'Phone', '-']];
  const row = (name, address, players, max, ping, more = {}) => ({ id: address, name, address, shown: address, region: 'EU', about: '', tags: [], players, max, password: false, list: false, mods: 0, version: '2.51.0', gained: 0, up: ping != null, ping, note: '', favorite: false, last: 0, ...more });
  const list = [
    row('Vice Nights RP', '203.0.113.10:30120', 84, 128, 24, { about: 'Roleplay in Spanish and English. Jobs, houses and a city that never sleeps.', tags: ['roleplay', 'es', 'economy'], favorite: true, last: Date.now() / 1000 - 7200 }),
    row('Leonida Drift Club', '203.0.113.11:30120', 31, 64, 48, { tags: ['cars'], password: true, gained: 9 }),
    row('Freeroam EU #1', '203.0.113.12:30120', 12, 64, 31, { last: Date.now() / 1000 - 90000 }),
    row('A server with a very long name that does not fit in one line of the list', '203.0.113.13:30120', 0, 32, 160, { mods: 3 }),
    row('My test server', '192.168.1.40:30120', 0, 8, null, { up: false, note: language === 'es' ? 'No responde' : 'It does not answer', favorite: true }),
  ];
  const news = [{ id: 'a', date: '2027-01-01', title: 'Change server without leaving the game', text: 'F1 opens the Scarlett menu: the list of servers, quick play, your settings and your keys.', url: '' }, { id: 'b', date: '2026-12-31', title: 'Play with friends using a code', text: 'The server gives a code of twelve letters and numbers. Whoever writes it where the address goes can join.', url: '' }];
  const entry = { '': { phase: '' }, looking: { phase: 'looking', server: list[0].name }, joining: { phase: 'joining', server: list[0].name }, waiting: { phase: 'waiting', server: list[0].name, text: 'You are number 3 in the queue.' },
    failed: { phase: 'failed', server: list[0].name, text: 'The server is full.' }, inside: { phase: 'inside', server: list[0].name, address: list[0].address },
    rules: { phase: 'ask', ask: 'rules', number: 1, server: list[0].name, text: '1. Respect everybody.\n2. No cheats.\n3. Speak with your character.\n4. What happens in the city stays in the city.' },
    password: { phase: 'ask', ask: 'password', number: 2, server: list[1].name, text: '' }, silent: { phase: 'ask', ask: 'silent', number: 3, server: list[2].name, text: 'The port of the game (UDP 30121) does not answer.' },
    download: { phase: 'ask', ask: 'download', number: 4, server: list[0].name, text: '', files: 214, bytes: 73400320 }, otherKey: { phase: 'ask', ask: 'otherKey', number: 5, server: list[0].name, text: 'This server showed another key than the last time.' } };
  // ?wheel=ready, new, off or a step of its guide: left, gas, push, button...
  const which = asked.get('wheel'), wheel = which === 'off' ? { off: true } : which && { name: 'G923 Racing Wheel', ready: which !== 'new', whole: true, motor: true, stopped: false, degrees: 900, lock: 540, dead: 1, curve: 110, force: 50, push: 0, buttons: 10,
    guide: ['ready', 'new'].includes(which) ? '' : which, which: 'LB', at: 5, of: 10, skip: ['clutch', 'hand', 'push', 'button'].includes(which), again: !!asked.get('again') };
  let tab = asked.get('tab') || 'servers', now = entry[asked.get('entry') || ''];
  const state = () => say({ type: 'state', tab, language: values.language, version: 'preview', launcher: asked.get('launcher') !== 'no', server: asked.get('in') ? list[0].name : '', clean: true, wheel: tab === 'settings' && wheel ? { ...wheel } : null, pad: asked.get('pad') || '', values: { ...values }, keys: keys.map(k => [...k]) });
  const launcher = () => asked.get('launcher') === 'no' || say({ type: 'launcher', said: { number: 1, list, news, looking: false, entry: { address: '', server: '', text: '', ask: 'none', number: 0, files: 0, bytes: 0, ...now }, here: asked.get('in') ? list[0].address : '', settings: values } });
  window.GetParentResourceName = () => 'scarlett.panel';
  window.calls = [];
  if (asked.get('pick')) setTimeout(() => { chosen[tab] = asked.get('pick'); draw(); }, 300);
  const real = window.fetch.bind(window);
  window.fetch = async (url, init = {}) => {
    if (!String(url).startsWith('https://scarlett.panel/')) return real(url, init);
    const name = decodeURIComponent(String(url).slice(23)), body = init.body ?? '';
    window.calls.push([name, body]);
    if (name === 'ready') {
      say({ type: 'microphones', all: [['a', 'Microphone (USB Audio)', true], ['b', 'Headset (Wireless)', false]] });
      say({ type: 'level', now: 37 });
      say({ type: 'wheel', now: { turn: -40, gas: 65, brake: 20, clutch: 0, hand: 0, seen: 60 } });
      say({ type: 'lines', all: [['10:20:01', 'log', 'ScarlettNet.asi loaded'], ['10:20:04', 'log', '[net] ping 24 ms, 0 % lost, server 203.0.113.10:30121'], ['10:20:05', 'log', '[pages] WARNING a page took 2 seconds'], ['10:20:09', 'told', '> /mic'], ['10:20:09', 'told', '1: Microphone (USB Audio)']] });
    }
    if (name === 'tab') tab = body;
    if (name.startsWith('set/')) values[name.slice(4)] = body;
    if (name.startsWith('wheel/') && wheel) { const what = name.slice(6); if (what === 'on') wheel.off = body !== '1'; else if (what === 'cancel' || what === 'skip') wheel.guide = ''; else if (what === 'guide') wheel.guide = 'still'; else if (what === 'buttons') wheel.guide = 'button'; else if (what in wheel) wheel[what] = Number(body); }
    if (name.startsWith('bind/')) for (const k of keys) if (k[0] === name.slice(5)) k[2] = body === 'none' ? '-' : body;
    if (name === 'launcher') { const order = JSON.parse(body); if (order.do === 'favorite') { const s = list.find(s => s.address === order.address); if (s) s.favorite = !s.favorite; } if (order.do === 'cancel' || order.do === 'answer') now = entry['']; if (order.do === 'enter') now = entry.joining; }
    state();
    launcher();
    return new Response('{}');
  };
}

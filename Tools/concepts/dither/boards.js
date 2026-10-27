'use strict';
// The concept boards drawn with widgets.js: the HUD, the inventory, the menus, the kit, the common
// elements by day and night, and a bar's motion. render.py serves the assets and saves what export() sends back.
const $ = id => document.getElementById(id);
const PIXEL_ICONS = ['heart', 'clock', 'conditions/bolt', 'conditions/drop', 'conditions/sun', 'conditions/thermometer', 'conditions/humidity', 'conditions/wind_arrow', 'conditions/cloud'];
const HOTBAR = [['log/birch', 23], ['planks/oak', 48], ['torch', 16], ['stone', 64], ['water_bucket', 1], ['dirt', 12], ['flower/poppy', 3], ['stick', 9], ['pig_spawn_egg', 1]];

// blocktool's item-icons sheet: each row is an icon as a 1080p slot shows it (48 px) enlarged 3
// times, on a dark slot and on a light background. The two backdrops give back the alpha.
function iconsFromSheet(img) {
  const c = document.createElement('canvas');
  c.width = img.naturalWidth; c.height = img.naturalHeight;
  const g = c.getContext('2d'); g.drawImage(img, 0, 0);
  const dark = [34, 38, 45], light = [196, 200, 208], icons = [];
  for (let r = 0; r < Math.floor((img.naturalHeight - 12) / 156); r++) {
    const dd = g.getImageData(12, 12 + r * 156, 144, 144).data, ld = g.getImageData(168, 12 + r * 156, 144, 144).data;
    const out = document.createElement('canvas'); out.width = 48; out.height = 48;
    const og = out.getContext('2d'), im = og.createImageData(48, 48);
    for (let y = 0; y < 48; y++) for (let x = 0; x < 48; x++) {
      const i = ((y * 3 + 1) * 144 + x * 3 + 1) * 4, o = (y * 48 + x) * 4;
      const a = Math.max(0, Math.min(1, [0, 1, 2].reduce((s, k) => s + 1 - (ld[i + k] - dd[i + k]) / (light[k] - dark[k]), 0) / 3));
      for (let k = 0; k < 3; k++) im.data[o + k] = a > 0.01 ? (dd[i + k] - (1 - a) * dark[k]) / a : 0;
      im.data[o + 3] = Math.round(a * 255);
    }
    og.putImageData(im, 0, 0);
    icons.push(out);
  }
  return icons;
}

async function loadAssets() {
  const json = async url => { const r = await fetch(url); if (!r.ok) throw new Error(`${url}: ${r.status}`); return r.json(); };
  await Promise.all([...document.images].map(im => im.complete && im.naturalWidth ? 0 : new Promise((ok, no) => { im.onload = ok; im.onerror = () => no(new Error('image ' + im.src)); })));
  await document.fonts.load('8px "Silkscreen"'); await document.fonts.load('16px "DotGothic16"');
  if (!document.fonts.check('8px "Silkscreen"') || !document.fonts.check('16px "DotGothic16"')) throw new Error('fonts did not load');
  const short = id => id.replace('voxeltech:', '');
  const sheet = iconsFromSheet($('sheet'));
  const icons = new Map((await json('items.json')).map((id, k) => [short(id), sheet[k]]));
  const pix = {};
  for (const file of PIXEL_ICONS) { const icon = await json(`definitions/icons/${file}.json`); pix[short(icon.id)] = icon; }
  const stats = (await json('definitions/entities/player.json')).stats.map(s => ({ ...s, icon: pix[short(s.icon)] }));
  return { icons, all: iconsFromSheet($('allsheet')), pix, stats };
}

// The world strip: two to a row under the minimap, one row on the inventory's left side.
function worldStrip(b, x, y, entries, pairs) {
  let cx = x;
  entries.forEach(([icon, value], k) => {
    const ix = pairs ? x + (k % 2) * 156 : cx, iy = pairs ? y + Math.floor(k / 2) * 28 : y;
    b.pix(icon, ix, iy, 2);
    const w = 22 + (value ? 6 + b.text(value, ix + 28, iy + Math.round((22 - capH('label')) / 2), 'label') : 0);
    cx += w + 16;
  });
}

function tooltip(b, x, y) {
  b.panel(x, y, 132, 66, { style: 'solid' });
  b.text('Birch Log', (x + 5) * S, (y + 5) * S, 'body');
  b.text('Block · stacks to 64', (x + 5) * S, (y + 14) * S, 'body', C.faint);
  b.text('You carry 46', (x + 5) * S, (y + 23) * S, 'body', C.faint);
  b.divider(x + 4, y + 32, 124);
  let kx = x + 5;
  kx += b.keyHint(kx, y + 36, 'R', 'Recipes');
  b.keyHint(kx, y + 36, 'U', 'Uses');
  b.keyHint(x + 5, y + 50, 'A', 'Bookmark');
  b.keyHint(x + 62, y + 50, 'SHIFT', 'More');
}

// The chat's lines, newest at the bottom: a head and a name before what players say, none before a
// command's answer (faint) or a refusal (red).
function chatLines(b, x, y, h) {
  const lines = [
    ['mara', 'Mara', 'found a lava lake past the white cliffs'],
    ['theo', 'Theo', 'bring buckets, I have none'],
    [null, null, 'Theo set the time to 14:00', C.faint],
    ['ash', 'Ash', 'on my way'],
    [null, null, 'Unknown command: /tpp', C.red],
  ];
  lines.forEach(([head, who, msg, color], k) => {
    const ly = y + h - 5 - (lines.length - k) * 10;
    let sx = (head ? x + 15 : x + 4) * S;
    if (head) b.head(head, x + 4, ly + 1);
    if (who) sx += b.text(who, sx, (ly + 3) * S, 'body', C.amber) + 9;
    b.text(msg, sx, (ly + 3) * S, 'body', color || C.ink);
  });
}

// The craft being made, over the hotbar: its icon, name, progress, and a small mark to cancel it.
function craftStrip(b, x, y) {
  b.panel(x, y, 160, 20);
  b.item('planks/oak', x + 1, y + 1);
  const nameW = b.text('Oak Planks', (x + 22) * S, (y + 3) * S, 'body');
  b.text('×4', (x + 22) * S + nameW + 8, (y + 3) * S + 1, 'label', C.amber);
  b.text('62%', (x + 146) * S, (y + 3) * S + 1, 'label', C.faint, { align: 'right' });
  b.progress(x + 22, y + 14, 124, 2, 0.62);
  b.L.art(CROSS, x + 151, y + 8, { X: C.faint });
}

function hotbar(b, x, y) {
  b.panel(x, y, 176, 24);
  HOTBAR.forEach(([id, n], i) => { b.slot(x + 3 + i * 19, y + 3, 18, i === 2 ? 'hand' : 'idle'); b.item(id, x + 3 + i * 19, y + 3, n); });
}

// The 3x3 crafting grid, the arrow and the output.
function craftingPanel(b, x, y) {
  b.panel(x, y, 122, 64);
  for (let r = 0; r < 3; r++) for (let c = 0; c < 3; c++) b.slot(x + 9 + c * 19, y + 4 + r * 19);
  b.item('planks/oak', x + 28, y + 4); b.item('planks/oak', x + 28, y + 23);
  b.L.art(CRAFT_ARROW, x + 71, y + 28, { X: C.ink });
  b.slot(x + 87, y + 19, 26); b.item('stick', x + 87, y + 19, 4, { size: 26 });
}

function hud(name, A) {
  const b = new Board(name, $('forest'), A), P = A.pix;
  // Look-at panel, top middle.
  b.panel(246, 6, 148, 26);
  b.item('log/birch', 250, 10);
  b.text('Birch Log', 271 * S, 11 * S, 'body');
  b.text('Logs · Wood', 271 * S, 20 * S, 'body', C.faint);
  b.text('1.2 s', 389 * S, 11 * S + 2, 'label', C.faint, { align: 'right' });
  // The aiming ring: four lines of three GUI pixels.
  b.L.art(RING, 318, 178, { X: C.ink });
  // Minimap and the world strip under it, 6 GUI pixels from the corner.
  b.panel(528, 6, 106, 106);
  b.image(b.cut($('map'), [200, 330, 300, 300]), 531 * S, 9 * S, 300, 300);
  b.T.art(PLAYER_ARROW, 578, 56, { K: C.k0, I: C.ink });
  b.head('mara', 602, 35, b.T);
  b.text('N', 581 * S, 10 * S, 'label', C.ink, { align: 'center', outline: true });
  b.text('BIRCH FOREST', 529 * S, 116 * S, 'label', C.ink, { outline: true });
  worldStrip(b, 529 * S, 116 * S + 18, [[P.clock, '14:20'], [P.sun, ''], [P.thermometer, '21 °C'], [P.humidity, '62%'], [P.wind_arrow, '12 km/h']], true);
  // Stat bars, bottom right, 6 GUI pixels from the corner, with no numbers.
  A.stats.forEach((stat, k) => b.statBar(544, 293 + k * 21, 90, 19, stat, [0.75, 0.52, 0.88][k]));
  craftStrip(b, 240, 306);
  hotbar(b, 232, 330);
  // Chat, in the bottom-left corner with the minimap's 6 GUI pixels to the edges.
  b.panel(6, 234, 200, 120);
  chatLines(b, 6, 234, 120);
  b.crop('hotbar', 660, 900, 600, 180);
  b.crop('stats', 1560, 860, 360, 220);
  b.crop('corner', 1570, 10, 345, 480);
  b.crop('chat', 0, 690, 660, 390);
  return b;
}

function inventory(name, A) {
  const b = new Board(name, $('aurora'), A), P = A.pix;
  // Left: the world strip, the player, stats and equipment.
  b.text('ICE SPIKES', 27 * S, 6 * S, 'label', C.ink, { outline: true });
  worldStrip(b, 27 * S, 6 * S + 18, [[P.clock, '22:40'], [P.cloud, ''], [P.thermometer, '-12 °C'], [P.humidity, '71%'], [P.wind_arrow, '18 km/h']], false);
  b.image(b.cut($('player'), [98, 24, 152, 296], true), 375 - 114, 236, 228, 444);
  A.stats.forEach((stat, k) => b.statBar(27, 242 + k * 21, 196, 19, stat, [0.75, 0.52, 0.88][k]));
  b.panel(27, 309, 196, 45);
  b.slot(31, 313); b.item('flannel_shirt', 31, 313);
  b.slot(50, 313); b.item('jeans', 50, 313);
  b.slot(69, 313); b.text('SHOES', 78 * S, 313 * S + Math.round((54 - capH('tiny')) / 2), 'tiny', C.faint, { align: 'center', shadow: false });
  // Middle: crafting grid, arrow and output; the queue off its right side.
  craftingPanel(b, 259, 100);
  [['planks/oak', 4], ['torch', 4], ['stick', 8]].forEach(([id, n], k) => { b.slot(385, 100 + k * 22); b.item(id, 385, 100 + k * 22, n); });
  b.progress(385, 119, 18, 1, 0.62);
  // Backpack and belt.
  b.panel(231, 172, 178, 88);
  const pack = [
    [['stone', 64], ['dirt', 37], ['sand', 12], ['granite', 20], null, ['ore/iron', 6], ['ore/copper', 9], ['ore/coal', 15], null],
    [['log/birch', 23], ['log/oak', 8], ['planks/spruce', 30], null, ['work_boots', 1], null, ['cactus', 4], ['pumpkin', 2], null],
    [['gravel', 9], ['flower/lavender', 5], null, ['ice', 7], ['packed_ice', 3], null, ['bucket', 1], ['lava_bucket', 1], null],
  ];
  pack.forEach((row, r) => row.forEach((it, c) => {
    const x = 235 + c * 19, y = 176 + r * 19;
    b.slot(x, y, 18, r === 1 && c === 0 ? 'hover' : 'idle');
    if (it) b.item(it[0], x, y, it[1]);
  }));
  HOTBAR.forEach(([id, n], c) => {
    const x = 235 + c * 19, y = 238;
    b.slot(x, y, 18, c === 2 ? 'hand' : 'idle'); b.item(id, x, y, n);
    b.text(String(c + 1), (x + 1) * S + 2, (y + 1) * S + 2, 'tiny', C.faint, { shadow: false });
  });
  // Right: the item browser, flush with the right edge.
  b.panel(470, 0, 170, 360, { sides: 'l' });
  b.tab(474, 4, 26, 12, 'ALL', true);
  b.tab(502, 4, 54, 12, 'BOOKMARKS', false, true);
  b.tab(558, 4, 46, 12, 'HISTORY', false);
  b.field(474, 20, 162, 13);
  b.textIn('Search   @blocks  #planks', 478, 20, 13, 'body', C.faint);
  for (let r = 0; r < 16; r++) for (let c = 0; c < 9; c++) {
    const k = r * 9 + c + 6;
    if (k < A.all.length) b.item(k, 474 + c * 18, 36 + r * 18);
  }
  b.button(474, 330, 14, 14, '', 'idle'); b.L.art(TRI_L, 479, 334, { X: C.ink });
  b.button(622, 330, 14, 14, '', 'idle'); b.L.art(TRI_R, 628, 334, { X: C.ink });
  b.textIn('2 / 5', 555, 330, 14, 'label', C.ink, { align: 'center' });
  // The tooltip under the pointer, over everything else.
  b.cursor(242, 203);
  b.raise();
  tooltip(b, 252, 212);
  b.crop('middle', 680, 290, 600, 540);
  b.crop('left', 60, 700, 640, 380);
  return b;
}

function menu(name, A) {
  const b = new Board(name, $('sunset'), A);
  b.logo('VOXELTECH', 27, 96, 3);
  b.panel(27, 131, 98, 97);
  b.button(31, 135, 90, 20, 'Continue', 'hover');
  b.button(31, 158, 90, 20, 'Click again: new world', 'confirm');
  b.button(31, 181, 90, 20, 'Settings', 'pressed');
  b.button(31, 204, 90, 20, 'Quit game', 'idle');
  // Settings, centered.
  const x = 213, y = 92, w = 214, h = 170;
  b.panel(x, y, w, h);
  b.tab(x + 4, y + 4, 60, 13, 'GRAPHICS', true);
  b.tab(x + 66, y + 4, 40, 13, 'GAME', false);
  b.divider(x + 4, y + 19, w - 8);
  const rows = [['Quality', 'Epic'], ['Shadows', 'High'], ['Far terrain detail', 'Normal'], ['Detail distance', '384 m'], ['Particles', 'On'], ['Field of view', null], ['Frame limit', '144']];
  rows.forEach(([label, value], k) => {
    const ry = y + 24 + k * 17;
    b.textIn(label, x + 6, ry, 14, 'body');
    if (value) b.choice(x + 96, ry, 112, 14, value);
    else b.slider(x + 96, ry, 112, 14, 0.55, '90°');
  });
  b.button(x + 4, y + h - 22, 56, 18, 'Back', 'idle');
  b.cursor(x + 96 + Math.round(88 * 0.55), y + 24 + 5 * 17 + 7);
  // The loading panel beside it at launch.
  b.panel(230, 300, 180, 36);
  b.text('Loading the land here...', 236 * S, 306 * S, 'body');
  b.text('64%', 404 * S, 306 * S + 1, 'label', C.faint, { align: 'right' });
  b.comet(236, 324, 168, 3, 108);
  b.crop('menu', 60, 270, 900, 440);
  return b;
}

function kit(name, A) {
  const b = new Board(name, $('forest'), A);
  // Solid paper everywhere but two windows onto the world.
  b.L.rect(0, 0, GW, GH, C.p1);
  b.L.dith(0, 0, GW, GH, C.p0, (i, j) => 0.15 + 0.7 * j / GH, 8);
  for (const [x, y, w, h] of [[16, 246, 190, 100], [436, 300, 190, 46]]) for (let j = y; j < y + h; j++) for (let i = x; i < x + w; i++) b.L.erase(i, j);
  b.text('DITHER KIT', 16 * S, 10 * S, 'title');
  b.text('1 GUI pixel = 1 dither cell = 3 screen pixels at 1080p. Frosted paper, light from the top, an edge of dots that follows the light.', 16 * S, 22 * S, 'body', C.faint);
  const head = (t, x, y) => b.text(t, x * S, y * S, 'label', C.amber);

  head('PALETTE', 16, 36);
  const swatches = [['k0', C.k0], ['p0', C.p0], ['p1', C.p1], ['p2', C.p2], ['p3', C.p3], ['p4', C.p4], ['rim', C.rim], ['empty', C.empty], ['ink', C.ink], ['faint', C.faint], ['amber', C.amber], ['red', C.red], ...A.stats.map(s => [s.id, s.color])];
  swatches.forEach(([label, color], i) => {
    const x = 16 + (i % 8) * 23, y = 44 + Math.floor(i / 8) * 30;
    b.L.rect(x, y, 18, 18, color); b.outline(x, y, 18, 18);
    b.text(color.slice(1).toUpperCase(), x * S, (y + 20) * S, 'tiny', C.faint, { shadow: false });
    b.text(label.toUpperCase(), x * S, (y + 23) * S + 2, 'tiny', C.ink, { shadow: false });
  });

  head('ORDERED DITHER', 16, 108);
  [2, 4, 8].forEach((n, k) => {
    const y = 116 + k * 13;
    b.L.rect(16, y, 150, 10, C.p0);
    b.L.dith(16, y, 150, 10, C.ink, (i) => i / 149, n);
    b.text(`BAYER ${n}`, 172 * S, y * S + 8, 'tiny', C.faint, { shadow: false });
  });

  head('TYPE', 16, 160);
  b.logo('VOXELTECH', 16, 170, 2);
  b.text('SILKSCREEN: LABELS, KEYS, COUNTS 64', 16 * S, 186 * S, 'label');
  b.text('DotGothic16: words, chat, tooltips, menus', 16 * S, 196 * S, 'body');
  b.text('TINY: SLOT KEYS 1 2 3', 16 * S, 208 * S, 'tiny', C.faint, { shadow: false });

  head('PLATES OVER THE WORLD', 16, 234);
  [['frost', 'FROST'], ['solid', 'SOLID']].forEach(([style, label], k) => {
    const x = 20 + k * 62;
    b.panel(x, 252, 58, 70, { style });
    b.slot(x + 6, 258); b.item('torch', x + 6, 258, 16);
    b.slot(x + 25, 258, 18, 'hover'); b.item('ore/iron', x + 25, 258, 6);
    b.text('Birch', (x + 5) * S, 282 * S, 'body');
    b.text('Log', (x + 5) * S, 291 * S, 'body', C.faint);
    b.text(label, (x + 29) * S, 327 * S, 'label', C.ink, { align: 'center', outline: true });
  });

  const X2 = 226;
  head('BUTTONS', X2, 36);
  ['idle', 'hover', 'pressed'].forEach((state, k) => {
    b.button(X2 + k * 64, 44, 60, 18, 'Settings', state);
    b.text(state.toUpperCase(), (X2 + 30 + k * 64) * S, 63 * S + 1, 'tiny', C.faint, { align: 'center', shadow: false });
  });
  b.button(X2, 70, 60, 18, 'Settings', 'disabled');
  b.button(X2 + 64, 70, 124, 18, 'Click again: new world', 'confirm');
  head('TABS', X2, 96);
  b.tab(X2, 104, 60, 13, 'GRAPHICS', true);
  b.tab(X2 + 62, 104, 40, 13, 'GAME', false, true);
  b.tab(X2 + 104, 104, 44, 13, 'AUDIO', false);
  head('CHOICE AND SLIDER', X2, 126);
  b.choice(X2, 134, 112, 14, 'Normal');
  b.slider(X2, 152, 112, 14, 0.55, '90°');
  head('TEXT BOX', X2, 174);
  b.field(X2, 182, 160, 13); b.textIn('Search   @blocks  #planks', X2 + 4, 182, 13, 'body', C.faint);
  b.field(X2, 199, 160, 13); const typed = b.textIn('#planks', X2 + 4, 199, 13, 'body');
  b.L.rect(X2 + 5 + Math.ceil(typed / S), 201, 1, 9, C.ink);
  head('KEY HINTS', X2, 220);
  let kx = X2;
  kx += b.keyHint(kx, 228, 'R', 'Recipes');
  kx += b.keyHint(kx, 228, 'U', 'Uses');
  b.keyHint(kx, 228, 'A', 'Bookmark');
  b.keyHint(X2, 242, 'SHIFT', 'More');
  head('DIVIDER AND LOADERS', X2, 260);
  b.divider(X2, 270, 186);
  [['CRAFT', () => b.progress(X2, 278, 120, 2, 0.62)], ['LOADING', () => b.comet(X2, 286, 120, 3, 84)], ['BREAK', () => b.progress(X2, 296, 20, 1, 0.65)]].forEach(([label, draw], k) => {
    draw();
    b.text(label, (X2 + 126) * S, (277 + k * 9) * S, 'tiny', C.faint, { shadow: false });
  });

  const X3 = 436;
  head('SLOTS', X3, 36);
  [['idle', null, 'EMPTY'], ['idle', 'granite', 'ITEM'], ['hover', 'granite', 'HOVER'], ['hand', 'torch', 'IN HAND'], ['missing', 'planks/oak', 'MISSING'], ['idle', 'log/birch', 'DRAGGED']].forEach(([state, id, label], k) => {
    const x = X3 + 1 + k * 30;
    b.slot(x, 45, 18, state);
    if (id) b.item(id, x, 45, k === 1 ? 20 : 1, { drag: label === 'DRAGGED' });
    b.text(label, (x + 9) * S, 66 * S, 'tiny', C.faint, { align: 'center', shadow: false });
  });
  b.slot(X3 + 1, 74); b.text('SHIRT', (X3 + 10) * S, 74 * S + Math.round((54 - capH('tiny')) / 2), 'tiny', C.faint, { align: 'center', shadow: false });
  b.slot(X3 + 31, 74, 26); b.item('stick', X3 + 31, 74, 4, { size: 26 });
  b.text('NAMED EMPTY', (X3 + 10) * S, 95 * S, 'tiny', C.faint, { align: 'center', shadow: false });
  b.text('OUTPUT', (X3 + 44) * S, 103 * S, 'tiny', C.faint, { align: 'center', shadow: false });
  head('STAT BARS', X3, 112);
  A.stats.forEach((stat, k) => b.statBar(X3, 120 + k * 21, 160, 19, stat, [0.75, 0.52, 0.18][k]));
  head('TOOLTIP', X3, 188);
  tooltip(b, X3, 198);
  b.text('Unknown command: /tpp', X3 * S, 270 * S, 'body', C.red);
  b.text('Mara', X3 * S, 280 * S, 'body', C.amber);
  b.text('found a lava lake', X3 * S + tw('Mara', 'body') + 9, 280 * S, 'body');
  head('FADE THROUGH DITHER LEVELS', X3, 292);
  [1, 0.75, 0.5, 0.25].forEach((fade, k) => {
    const x = X3 + 4 + k * 47;
    b.panel(x, 304, 42, 26, { style: 'solid', fade });
    b.text(Math.round(fade * 100) + '%', (x + 21) * S, 311 * S, 'label', C.ink, { align: 'center', outline: true });
  });
  b.crop('controls', 660, 90, 620, 830);
  b.crop('slots', 1300, 90, 600, 600);
  return b;
}

// The common elements by day (top) and by night (bottom).
function dayNight(name, A) {
  const bg = document.createElement('canvas'); bg.width = W; bg.height = H;
  const g = bg.getContext('2d'); g.imageSmoothingQuality = 'high';
  g.drawImage($('forest'), 0, 380, 3840, 1080, 0, 0, W, H / 2);
  g.drawImage($('aurora'), 0, 760, 3840, 1080, 0, H / 2, W, H / 2);
  const b = new Board(name, bg, A);
  [18, 198].forEach((y0) => {
    b.text('CHAT', 12 * S, (y0 - 10) * S, 'label', C.ink, { outline: true });
    b.panel(12, y0, 200, 120);
    chatLines(b, 12, y0, 120);
    b.text('CRAFTING, CRAFT STRIP, BUTTONS', 226 * S, (y0 - 10) * S, 'label', C.ink, { outline: true });
    craftingPanel(b, 226, y0);
    craftStrip(b, 226, y0 + 72);
    b.button(226, y0 + 100, 78, 18, 'Continue', 'idle');
    b.button(308, y0 + 100, 78, 18, 'Settings', 'hover');
    b.text('HOTBAR AND STAT BARS', 402 * S, (y0 - 10) * S, 'label', C.ink, { outline: true });
    hotbar(b, 402, y0);
    A.stats.forEach((stat, k) => b.statBar(402, y0 + 32 + k * 21, 176, 19, stat, [0.75, 0.52, 0.18][k]));
  });
  b.crop('day', 20, 20, 1200, 420);
  b.crop('night', 20, 560, 1200, 420);
  return b;
}

// A bar's motion frame by frame: a hit (health 75% to 40%) and a drink (hydration 40% to 75%).
function motion(name, A) {
  const b = new Board(name, null, A);
  b.L.rect(0, 0, GW, GH, C.p1);
  b.L.dith(0, 0, GW, GH, C.p0, (i, j) => 0.15 + 0.7 * j / GH, 8);
  b.text('BAR MOTION', 16 * S, 10 * S, 'title');
  b.text('The fill eases in 0.35 s, its end dithered soft while it moves. A loss leaves a pale chip that dissolves.', 16 * S, 22 * S, 'body', C.faint);
  const times = [0, 0.05, 0.1, 0.15, 0.25, 0.35, 0.5, 0.75, 1];
  [['A HIT: HEALTH 75% TO 40%', A.stats[0], 0.75, 0.4], ['A DRINK: HYDRATION 40% TO 75%', A.stats[2], 0.4, 0.75]].forEach(([label, stat, from, to], k) => {
    const x = 16 + k * 312;
    b.text(label, x * S, 38 * S, 'label', C.amber);
    times.forEach((t, r) => {
      const y = 48 + r * 23;
      b.textIn(t.toFixed(2) + ' S', x, y, 19, 'label', C.faint);
      b.statBar(x + 42, y, 250, 19, stat, to, { from, t });
    });
  });
  b.text('AT REST: THE LAST COLUMN HOLDS THE FRACTION', 16 * S, 256 * S, 'label', C.amber);
  [0, 0.25, 0.5, 0.75].forEach((frac, r) => {
    const y = 266 + r * 21;
    b.textIn(`+${frac.toFixed(2)} PX`, 16, y, 19, 'label', C.faint);
    b.statBar(16 + 58, y, 250, 19, A.stats[1], (124 + frac) / 248);
  });
  b.crop('hit', 40, 130, 900, 630);
  b.crop('drink', 975, 130, 900, 630);
  b.crop('rest', 40, 760, 960, 300);
  return b;
}

const BOARDS = { '1_hud': hud, '2_inventory': inventory, '3_menu': menu, '4_kit': kit, '5_daynight': dayNight, '6_motion': motion };

async function put(name, canvas, type = 'image/png', quality) {
  const blob = await new Promise(r => canvas.toBlob(r, type, quality));
  await fetch('out/' + name, { method: 'PUT', body: blob });
}

// The full 1920x1080 board, a smaller JPEG to look at, and each crop enlarged twice.
async function exportBoard(b) {
  const full = b.compose();
  await put(b.name + '.png', full);
  const preview = document.createElement('canvas'); preview.width = 1456; preview.height = 819;
  const pg = preview.getContext('2d'); pg.imageSmoothingQuality = 'high'; pg.drawImage(full, 0, 0, 1456, 819);
  await put(b.name + '_preview.jpg', preview, 'image/jpeg', 0.9);
  for (const c of b.crops) {
    const z = document.createElement('canvas'); z.width = c.sw * 2; z.height = c.sh * 2;
    const zg = z.getContext('2d'); zg.imageSmoothingEnabled = false; zg.drawImage(full, c.sx, c.sy, c.sw, c.sh, 0, 0, c.sw * 2, c.sh * 2);
    await put(`${b.name}_${c.name}_x2.png`, z);
  }
}

async function main() {
  const assets = await loadAssets();
  const only = new URLSearchParams(location.search).get('only');
  for (const [name, draw] of Object.entries(BOARDS)) if (!only || name.startsWith(only)) await exportBoard(draw(name, assets));
}

main().then(() => { document.title = 'done'; })
  .catch(async e => { document.title = 'error'; await fetch('out/log.txt', { method: 'PUT', body: String(e && e.stack || e) }); });

'use strict';
// The dither UI kit. One GUI pixel is 3 screen pixels at 1080p (FVoxelTheme::Scale) and one dither
// cell is one GUI pixel. Panels are frosted plates: the world blurred behind, paper over it, shaded
// by dithering only between neighboring tones, and a 1-pixel edge of dots that follows the light,
// with the glass between them. Every element inside paints its own background, and small ones read
// at a glance (slots, fields, tabs, keys) are flat: dither stays on edges, large gradients and motion.
const S = 3, GW = 640, GH = 360, W = 1920, H = 1080;

const C = {
  k0: '#05070A', p0: '#0B0F15', p1: '#121821', p2: '#1A222D', p3: '#26303D', p4: '#36424F',
  rim: '#62748A', empty: '#4B5058', ink: '#ECE5D3', faint: '#A39E90', amber: '#FFC65C',
  red: '#FF6B5E', redInk: '#FFB2A8', redFill: '#4A1A1C',
};
const RGB = new Map();
function rgb(hex) {
  let c = RGB.get(hex);
  if (!c) { c = [1, 3, 5].map(i => parseInt(hex.slice(i, i + 2), 16)); RGB.set(hex, c); }
  return c;
}
function mix(a, b, t) {
  const A = rgb(a), B = rgb(b);
  return '#' + A.map((v, i) => Math.round(v + (B[i] - v) * t).toString(16).padStart(2, '0')).join('');
}

// Ordered dither thresholds in (0, 1).
const B2 = [[0, 2], [3, 1]];
const B4 = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]];
const B8 = [...Array(8)].map((_, y) => [...Array(8)].map((_, x) => 4 * B4[y & 3][x & 3] + B2[y >> 2][x >> 2]));
function bayer(x, y, n) {
  if (n === 2) return (B2[y & 1][x & 1] + 0.5) / 4;
  if (n === 8) return (B8[y & 7][x & 7] + 0.5) / 64;
  return (B4[y & 3][x & 3] + 0.5) / 16;
}
const on = (x, y, level, n = 4) => level > 0 && bayer(x, y, n) < level;

// ---------- pixel art ----------
const HEADS = {
  ash: { pixels: ['HHHHHHHH', 'HHHHHHHH', 'HSSSSSSH', 'SSSSSSSS', 'SEWSSWES', 'SSSSSSSS', 'SSSMMSSS', 'SSSSSSSS'], palette: { H: '#D9B44A', S: '#D7A47F', E: '#3B6FC4', W: '#F2F2F2', M: '#9C5B4B' } },
  mara: { pixels: ['HHHHHHHH', 'HHHHHHHH', 'HSSSSSSH', 'HSSSSSSH', 'SEWSSWES', 'SSSSSSSS', 'SSSMMSSS', 'HSSSSSSH'], palette: { H: '#2B1D16', S: '#8D5A3B', E: '#2A1E14', W: '#EDE6DA', M: '#5E3426' } },
  theo: { pixels: ['HHHHHHHH', 'HHHHHHHH', 'SHSSSSHS', 'SSSSSSSS', 'SEWSSWES', 'SSSSSSSS', 'SSMMMMSS', 'SSSSSSSS'], palette: { H: '#B4532A', S: '#E8B898', E: '#4C8A3C', W: '#F5F5F5', M: '#B06A5A' } },
};
const CURSOR = ['K.........', 'KK........', 'KIK.......', 'KIIK......', 'KIIIK.....', 'KIIIIK....', 'KIIIIIK...', 'KIIIIIIK..', 'KIIIKKKKK.', 'KIKIK.....', 'KK.KIK....', 'K..KIK....', '....KIK...', '....KK....'];
const PLAYER_ARROW = ['...K...', '..KIK..', '..KIK..', '.KIIIK.', '.KIIIK.', 'KIIKIIK', 'KKK.KKK'];
const CRAFT_ARROW = ['.......X....', '.......XX...', '.......XXX..', 'XXXXXXXXXXX.', 'XXXXXXXXXXXX', 'XXXXXXXXXXX.', '.......XXX..', '.......XX...', '.......X....'];
const RING = ['.XXX.', 'X...X', 'X...X', 'X...X', '.XXX.'];
const CROSS = ['X.X', '.X.', 'X.X'];
const TRI_L = ['..X', '.XX', 'XXX', '.XX', '..X'];
const TRI_R = ['X..', 'XX.', 'XXX', 'XX.', 'X..'];

// ---------- text ----------
const FONTS = {
  label: { family: 'Silkscreen', px: 8, scale: 2 },
  title: { family: 'Silkscreen', px: 8, scale: 3 },
  tiny: { family: 'Silkscreen', px: 8, scale: 1 },
  body: { family: 'DotGothic16', px: 16, scale: 1 },
};
const scratch = document.createElement('canvas').getContext('2d');
const MASKS = new Map();
// Drawn 4 times larger, then one sample in the middle of each font pixel: a pixel font stays
// exactly on its grid instead of losing strokes to antialiasing.
function mask(str, font) {
  const key = font + '|' + str;
  let m = MASKS.get(key);
  if (m) return m;
  const F = FONTS[font], SS = 4;
  scratch.font = `${F.px * SS}px "${F.family}"`;
  const adv = Math.round(scratch.measureText(str).width / SS);
  const w = adv + 4, h = F.px * 2, base = Math.round(F.px * 1.4);
  const big = document.createElement('canvas'); big.width = w * SS; big.height = h * SS;
  const bg = big.getContext('2d');
  bg.font = scratch.font; bg.textBaseline = 'alphabetic'; bg.fillStyle = '#fff';
  bg.fillText(str, 2 * SS, base * SS);
  const bd = bg.getImageData(0, 0, w * SS, h * SS).data;
  const c = document.createElement('canvas');
  c.width = w; c.height = h;
  const g = c.getContext('2d'), im = g.createImageData(w, h);
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
    const a = bd[((y * SS + SS / 2) * w * SS + x * SS + SS / 2) * 4 + 3] > 127 ? 255 : 0, o = (y * w + x) * 4;
    im.data[o] = im.data[o + 1] = im.data[o + 2] = 255; im.data[o + 3] = a;
  }
  g.putImageData(im, 0, 0);
  m = { canvas: c, adv, base, data: im.data, w, h };
  MASKS.set(key, m);
  return m;
}
const METRICS = {};
function metrics(font) {
  if (METRICS[font]) return METRICS[font];
  const m = mask('H', font);
  let top = 0;
  while (top < m.h && ![...Array(m.w).keys()].some(x => m.data[(top * m.w + x) * 4 + 3])) top++;
  return (METRICS[font] = { capTop: top, cap: m.base - top });
}
const tw = (str, font) => mask(str, font).adv * FONTS[font].scale;
const capH = font => metrics(font).cap * FONTS[font].scale;
const TINTS = new Map();
function tinted(str, font, color) {
  const key = font + '|' + color + '|' + str;
  let c = TINTS.get(key);
  if (c) return c;
  const m = mask(str, font);
  c = document.createElement('canvas'); c.width = m.w; c.height = m.h;
  const g = c.getContext('2d');
  g.drawImage(m.canvas, 0, 0); g.globalCompositeOperation = 'source-in'; g.fillStyle = color; g.fillRect(0, 0, m.w, m.h);
  TINTS.set(key, c);
  return c;
}

// ---------- layers ----------
class Layer {
  constructor() { this.d = new Float32Array(GW * GH * 4); }
  px(x, y, color, a = 1) {
    if (x < 0 || y < 0 || x >= GW || y >= GH || a <= 0) return;
    const c = rgb(color), d = this.d, i = (y * GW + x) * 4, da = d[i + 3], oa = a + da * (1 - a);
    for (let k = 0; k < 3; k++) d[i + k] = (c[k] * a + d[i + k] * da * (1 - a)) / oa;
    d[i + 3] = oa;
  }
  rect(x, y, w, h, color, a = 1) { for (let j = y; j < y + h; j++) for (let i = x; i < x + w; i++) this.px(i, j, color, a); }
  // Dots of color where the threshold is under the level; the level may depend on the local position.
  // The pattern starts at the element's corner, so every slot and button dithers the same way.
  dith(x, y, w, h, color, level, n = 4) {
    for (let j = y; j < y + h; j++) for (let i = x; i < x + w; i++) {
      const l = typeof level === 'function' ? level(i - x, j - y) : level;
      if (on(i - x, j - y, l, n)) this.px(i, j, color);
    }
  }
  // Paints its own pixels with the color fn(i, j) returns, replacing what was there: an element's
  // background, so the shading of the panel under it never shows inside it. It never becomes more
  // see-through than what it covers.
  paint(x, y, w, h, fn, a = 1) {
    for (let j = 0; j < h; j++) for (let i = 0; i < w; i++) {
      if (x + i < 0 || y + j < 0 || x + i >= GW || y + j >= GH) continue;
      const c = rgb(fn(i, j)), k = ((y + j) * GW + x + i) * 4;
      this.d[k] = c[0]; this.d[k + 1] = c[1]; this.d[k + 2] = c[2]; this.d[k + 3] = Math.max(a, this.d[k + 3]);
    }
  }
  art(rows, x, y, palette) {
    rows.forEach((row, j) => [...row].forEach((ch, i) => { const c = palette[ch]; if (c) this.px(x + i, y + j, c); }));
  }
  erase(x, y) { if (x >= 0 && y >= 0 && x < GW && y < GH) this.d[(y * GW + x) * 4 + 3] = 0; }
  canvas() {
    const c = document.createElement('canvas'); c.width = GW; c.height = GH;
    const g = c.getContext('2d'), im = g.createImageData(GW, GH);
    for (let i = 0; i < GW * GH * 4; i += 4) {
      im.data[i] = this.d[i]; im.data[i + 1] = this.d[i + 1]; im.data[i + 2] = this.d[i + 2]; im.data[i + 3] = Math.round(this.d[i + 3] * 255);
    }
    g.putImageData(im, 0, 0);
    return c;
  }
}

// Every edge is 1 GUI pixel thick.
const EDGE = 1;

// How a bar moves after its value changed from `from` to `to` (0 to 1) t seconds ago. The fill eases
// there in 0.35 s, its end softening into a dither gradient while it moves (soft: how many pixels
// the gradient spans). A loss leaves a pale chip that holds 0.3 s, then shrinks and dissolves
// through the dither levels (chipLevel) by 0.75 s.
function barMotion(to, from = to, t = 1) {
  const eased = 1 - Math.pow(1 - Math.min(1, t / 0.35), 3);
  const fill = from + (to - from) * eased;
  const soft = 1 + 12 * (1 - eased) * Math.min(1, Math.abs(to - from) * 4);
  if (to >= from) return { fill, soft, chip: fill, chipLevel: 0 };
  const gone = Math.min(1, Math.max(0, (t - 0.3) / 0.45));
  return { fill, soft, chip: from + (to - from) * gone, chipLevel: 0.85 * (1 - gone) };
}

// ---------- a board ----------
class Board {
  // assets: { icons: Map of item id to icon, all: every item's icon, pix: pixel icons, stats: the player's stats }
  constructor(name, backdrop, assets) {
    this.name = name; this.bg = backdrop; this.assets = assets;
    this.levels = []; this.glass = []; this.cursorAt = null; this.crops = [];
    this.raise();
  }

  // Popups (a tooltip) go on a level of their own, over every icon and text below.
  raise() {
    const level = { L: new Layer(), T: new Layer(), images: [], texts: [] };
    this.levels.push(level);
    Object.assign(this, level);
  }

  // A part of an image; keyOut drops its flat background (the player's preview).
  cut(img, [x, y, w, h], keyOut = false) {
    const c = document.createElement('canvas'); c.width = w; c.height = h;
    const g = c.getContext('2d'); g.drawImage(img, x, y, w, h, 0, 0, w, h);
    if (keyOut) {
      const d = g.getImageData(0, 0, w, h), bg = d.data.slice(0, 3);
      for (let i = 0; i < d.data.length; i += 4) if (Math.abs(d.data[i] - bg[0]) + Math.abs(d.data[i + 1] - bg[1]) + Math.abs(d.data[i + 2] - bg[2]) < 6) d.data[i + 3] = 0;
      g.putImageData(d, 0, 0);
    }
    return c;
  }

  outline(x, y, w, h, sides = 'tlbr', a = 1) {
    const L = this.L;
    if (sides.includes('t')) L.rect(x, y, w, 1, C.k0, a);
    if (sides.includes('b')) L.rect(x, y + h - 1, w, 1, C.k0, a);
    if (sides.includes('l')) L.rect(x, y + 1, 1, h - 2, C.k0, a);
    if (sides.includes('r')) L.rect(x + w - 1, y + 1, 1, h - 2, C.k0, a);
  }

  // Where the light catches: the top and left edges, solid at the corner and thinning out along them.
  rim(x, y, w, h, color = C.rim) {
    this.L.dith(x, y, w, 1, color, (i) => 1 - 0.85 * i / w, 8);
    this.L.dith(x, y + 1, 1, h - 1, color, (i, j) => 1 - 0.85 * j / h, 8);
  }

  // style: frost (the world blurred behind, paper at 72%) or solid (popups, with nothing behind to
  // blur). The paper lifts to the next tone up near the top and sinks to the next tone down near the
  // bottom, dithered between those neighbors only, so its shading never reads as dark specks.
  panel(x, y, w, h, opt = {}) {
    const solid = opt.style === 'solid', top = Math.min(14, Math.floor(h / 2)), bottom = Math.min(12, Math.floor(h / 2));
    if (!solid) this.glass.push([x, y, w, h]);
    this.L.paint(x, y, w, h, (i, j) => {
      if (j < top && on(i, j, 0.4 * (1 - j / top), 8)) return C.p2;
      if (j >= h - bottom && on(i, j, 0.4 * (j - (h - bottom) + 1) / bottom, 8)) return C.p0;
      return C.p1;
    }, solid ? 1 : 0.72);
    this.edge(x, y, w, h, { sides: opt.sides });
    // Fading out goes through the dither levels (fewer cells drawn), never through alpha.
    if (opt.fade !== undefined) for (let j = y; j < y + h; j++) for (let i = x; i < x + w; i++) if (bayer(i - x, j - y, 4) >= opt.fade) this.L.erase(i, j);
  }

  // An edge of dots that follows the light, with no solid line: the glass shows between the dots.
  // Densest at the corner the light falls on (the top left; the bottom right for a sunk well, whose
  // far walls face the light), it thins out along the border and toward the inside, and the sides
  // facing away get fewer dots. opt: thick (EDGE by default), sides, sunk, color.
  edge(x, y, w, h, opt = {}) {
    const thick = opt.thick ?? EDGE, sides = opt.sides || 'tlbr', color = opt.color || C.rim, reach = w + h;
    const lit = opt.sunk ? 'br' : 'tl';
    for (let dj = 0; dj < h; dj++) for (let di = 0; di < w; di++) {
      const away = { t: dj, l: di, b: h - 1 - dj, r: w - 1 - di };
      const side = [...sides].reduce((near, s) => (away[s] < away[near] ? s : near));
      const ring = away[side];
      if (ring >= thick) continue;
      const fromLight = (opt.sunk ? w - 1 - di + h - 1 - dj : di + dj) / reach;
      const facing = lit.includes(side) ? 1 : opt.sunk ? 0.35 : 0.5;
      const level = facing * (0.18 + 0.82 * Math.pow(1 - fromLight, 1.6)) * (1 - 0.7 * ring / thick);
      if (on(di, dj, level, 8)) this.L.px(x + di, y + dj, color);
    }
  }

  // A sunk well, flat so what sits in it reads at a glance: one tone of its own (the panel's shading
  // never shows inside it), a darker line along the top and left where its wall is in shadow, a
  // lighter one along the bottom and right where it catches the light. opt: fill, lit (that line).
  well(x, y, w, h, opt = {}) {
    const fill = opt.fill || C.p0, dark = mix(fill, C.k0, 0.55), lit = opt.lit || mix(fill, C.rim, 0.55);
    this.L.paint(x, y, w, h, (i, j) => (i === 0 || j === 0 ? dark : i === w - 1 || j === h - 1 ? lit : fill), 0.85);
  }

  frame(x, y, w, h, color) {
    const L = this.L;
    L.rect(x, y, w, 1, color); L.rect(x, y + h - 1, w, 1, color); L.rect(x, y + 1, 1, h - 2, color); L.rect(x + w - 1, y + 1, 1, h - 2, color);
  }

  // Flat, with no dots, so items read at a glance: hover lifts the slot a tone and lights its lower
  // edge; the slot in hand is warmed inside a light frame; a missing ingredient is reddened inside a
  // red one.
  slot(x, y, size = 18, state = 'idle') {
    const fill = { hover: C.p2, hand: mix(C.p0, C.amber, 0.14), missing: mix(C.p0, C.red, 0.22) }[state] || C.p0;
    this.well(x, y, size, size, { fill, lit: state === 'hover' ? mix(C.ink, C.p2, 0.3) : undefined });
    if (state === 'hand') this.frame(x - 1, y - 1, size + 2, size + 2, C.ink);
    if (state === 'missing') this.frame(x, y, size, size, C.red);
  }

  // An item in a slot: the icon, and its count in the bottom-right corner when above 1.
  // id is an item id (log/birch) or a place in the list of every item.
  item(id, x, y, count = 1, opt = {}) {
    const size = opt.size || 18, iconPx = size > 18 ? 20 : 16, inset = (size - iconPx) / 2;
    const img = typeof id === 'number' ? this.assets.all[id] : this.assets.icons.get(id);
    if (!img) throw new Error('no icon ' + id);
    this.images.push({ img, sx: (x + inset) * S, sy: (y + inset) * S, sw: iconPx * S, sh: iconPx * S, smooth: iconPx !== 16, screenDoor: opt.drag });
    if (count > 1) {
      const s = String(count);
      this.text(s, (x + size) * S - 2 - tw(s, 'label'), (y + size) * S - 3 - capH('label'), 'label');
    }
  }

  // A pixel icon (definitions/icons) drawn at screen resolution, scale screen pixels per icon pixel.
  pix(icon, sx, sy, scale) {
    const c = document.createElement('canvas');
    c.width = icon.pixels[0].length; c.height = icon.pixels.length;
    const g = c.getContext('2d');
    icon.pixels.forEach((row, j) => [...row].forEach((ch, i) => { if (icon.palette[ch]) { g.fillStyle = icon.palette[ch]; g.fillRect(i, j, 1, 1); } }));
    this.images.push({ img: c, sx, sy, sw: c.width * scale, sh: c.height * scale, smooth: false });
  }

  image(img, sx, sy, sw, sh) { this.images.push({ img, sx, sy, sw, sh, smooth: false }); }

  text(str, sx, sy, font = 'body', color = C.ink, opt = {}) {
    let x = sx;
    if (opt.align === 'center') x = sx - tw(str, font) / 2;
    if (opt.align === 'right') x = sx - tw(str, font);
    this.texts.push({ str, sx: Math.round(x), sy: Math.round(sy), font, color, shadow: opt.shadow !== false, outline: !!opt.outline });
    return tw(str, font);
  }
  // Text centered vertically in a row of gh GUI pixels starting at gy.
  textIn(str, gx, gy, gh, font = 'body', color = C.ink, opt = {}) {
    return this.text(str, gx * S, gy * S + Math.round((gh * S - capH(font)) / 2), font, color, opt);
  }

  // A raised block of paper: one lighter tone in its top rows, one darker tone in its bottom rows, each
  // dithered toward the button's own tone, and the label on clean paper between them.
  button(x, y, w, h, label, state = 'idle') {
    const base = { idle: C.p2, hover: C.p3, pressed: C.p1, disabled: C.p1, confirm: C.redFill }[state];
    const lift = { idle: C.p3, hover: C.p4, confirm: mix(C.redFill, C.red, 0.4) }[state], sink = mix(base, C.k0, 0.45);
    const pressed = state === 'pressed';
    this.L.paint(x, y, w, h, (i, j) => {
      const down = j - 1, up = h - 2 - j;
      if (lift && down >= 0 && down < 3 && on(i, j, [0.7, 0.4, 0.15][down], 8)) return lift;
      if (pressed && down >= 0 && down < 2 && on(i, j, [0.7, 0.3][down], 8)) return sink;
      if (!pressed && up >= 0 && up < 2 && on(i, j, [0.6, 0.2][up], 8)) return sink;
      return base;
    });
    this.outline(x, y, w, h);
    if (lift) this.rim(x + 1, y + 1, w - 2, h - 2, state === 'hover' ? C.ink : state === 'confirm' ? C.red : C.rim);
    const color = { disabled: C.faint, confirm: C.redInk }[state] || C.ink;
    if (label) this.text(label, (x + w / 2) * S, y * S + Math.round((h * S - capH('body')) / 2) + (pressed ? S : 0), 'body', color, { align: 'center' });
  }

  tab(x, y, w, h, label, active, hover = false) {
    const base = active ? C.p3 : hover ? C.p2 : C.p0, lift = active ? C.p4 : hover ? C.p3 : null;
    this.L.paint(x, y, w, h, (i, j) => (lift && j === 1 ? lift : base));
    this.outline(x, y, w, h, active ? 'tlr' : 'tlbr');
    this.textIn(label, x + w / 2, y, h, 'label', active ? C.ink : C.faint, { align: 'center' });
  }

  field(x, y, w, h) { this.well(x, y, w, h); }

  choice(x, y, w, h, value) {
    this.field(x, y, w, h);
    const my = y + Math.floor((h - 5) / 2);
    this.L.art(TRI_L, x + 4, my, { X: C.ink }); this.L.art(TRI_R, x + w - 7, my, { X: C.ink });
    this.textIn(value, x + w / 2, y, h, 'body', C.ink, { align: 'center' });
  }

  slider(x, y, w, h, frac, value) {
    const L = this.L, bar = w - 24, my = y + Math.floor(h / 2), hx = x + Math.round(bar * frac);
    L.rect(x, my - 1, bar, 3, C.k0, 0.8);
    L.rect(x, my, hx - x, 1, C.ink);
    L.rect(hx, my, x + bar - hx, 1, C.p4);
    L.rect(hx - 2, my - 4, 5, 9, C.k0); L.rect(hx - 1, my - 3, 3, 7, C.ink);
    this.textIn(value, x + w, y, h, 'label', C.ink, { align: 'right' });
  }

  // A stat bar with no number: how full it is reads from the bar alone. Outlined in the stat's color,
  // filled with it and gray where it is empty, both rounded by light, the stat's icon outlined in the middle with room above and below (19 GUI pixels high for
  // an 11-pixel icon). value is 0 to 1; motion { from, t } draws the moment t seconds after it changed
  // from `from` (barMotion). The column the fill ends in is dithered to the exact fraction, so the bar
  // moves by less than a pixel.
  statBar(x, y, w, h, stat, value, motion = {}) {
    const L = this.L, color = stat.color, m = barMotion(value, motion.from, motion.t);
    const iw = w - 2, ih = h - 2, p = m.fill * iw, chipEnd = m.chip * iw, pale = mix(color, '#ffffff', 0.55);
    // Rounded by light: a lighter top row, a darker bottom row, and the rows next to them dithered
    // halfway toward those neighboring tones.
    const rounded = (base, i, j) => {
      if (j === 0) return mix(base, '#ffffff', 0.3);
      if (j === ih - 1) return mix(base, '#000000', 0.3);
      if (j === 1 && on(i, j, 0.5, 8)) return mix(base, '#ffffff', 0.15);
      if (j === ih - 2 && on(i, j, 0.5, 8)) return mix(base, '#000000', 0.15);
      return base;
    };
    this.frame(x, y, w, h, color);
    for (let i = 0; i < iw; i++) {
      const cover = Math.max(0, Math.min(1, (p - i - 0.5) / m.soft + 0.5));
      const edgeLit = m.soft < 1.5 && i === Math.floor(p - 1);
      for (let j = 0; j < ih; j++) {
        let c = rounded(C.empty, i, j);
        if (on(i, j, cover, 8)) c = edgeLit ? mix(color, '#ffffff', 0.6) : rounded(color, i, j);
        else if (i < chipEnd && on(i, j, m.chipLevel, 8)) c = pale;
        L.px(x + 1 + i, y + 1 + j, c);
      }
    }
    const icon = stat.icon, gx = x + Math.floor((w - icon.pixels[0].length) / 2), gy = y + Math.floor((h - icon.pixels.length) / 2);
    const solid = (i, j) => icon.palette[(icon.pixels[j] || '')[i]] !== undefined;
    icon.pixels.forEach((row, j) => [...row].forEach((_, i) => {
      for (const [a, c] of [[-1, 0], [1, 0], [0, -1], [0, 1]]) if (solid(i, j) && !solid(i + a, j + c)) L.px(gx + i + a, gy + j + c, C.k0);
    }));
    L.art(icon.pixels, gx, gy, icon.palette);
  }

  // A thin bar over a dark track: a solid fill whose last column is dithered to the exact fraction.
  progress(x, y, w, h, frac, color = C.ink) {
    const L = this.L, end = w * frac;
    L.rect(x - 1, y - 1, w + 2, h + 2, C.k0, 0.75);
    L.dith(x, y, w, h, color, (i) => Math.max(0, Math.min(1, end - i)), 8);
  }

  // The loading comet: a solid head with a tail that thins out into dots.
  comet(x, y, w, h, head, color = C.ink) {
    const L = this.L;
    L.rect(x - 1, y - 1, w + 2, h + 2, C.k0, 0.75);
    L.dith(x, y, w, h, color, (i) => { const d = head - i; return d < 0 || d > 40 ? 0 : 1 - d / 40; }, 8);
    L.rect(x + head - 1, y, 2, h, color);
  }

  divider(x, y, w) { this.L.dith(x, y, w, 1, C.rim, (i) => Math.min(1, i / 16, (w - i) / 16), 8); }

  key(x, y, label) {
    const w = Math.ceil(tw(label, 'label') / S) + 6, h = 9;
    this.L.paint(x, y, w, h, (i, j) => (j === 1 ? C.p4 : C.p3));
    this.outline(x, y, w, h);
    this.textIn(label, x + w / 2, y, h, 'label', C.ink, { align: 'center', shadow: false });
    return w;
  }

  keyHint(x, y, key, label) {
    const w = this.key(x, y, key);
    const t = this.textIn(label, x + w + 3, y, 9, 'body', C.faint);
    return w + 3 + Math.ceil(t / S) + 7;
  }

  head(name, x, y, layer = this.L) { layer.art(HEADS[name].pixels, x, y, HEADS[name].palette); }

  // Big title letters made of GUI pixels, ink at the top dithering down into amber.
  logo(str, x, y, k) {
    const m = mask(str, 'label'), met = metrics('label'), hh = met.cap * k;
    const draw = (ox, oy, colorAt) => {
      for (let my = 0; my < m.h; my++) for (let mx = 0; mx < m.w; mx++) {
        if (!m.data[(my * m.w + mx) * 4 + 3]) continue;
        for (let b = 0; b < k; b++) for (let a = 0; a < k; a++) {
          const px = x + ox + (mx - 2) * k + a, py = y + oy + (my - met.capTop) * k + b;
          this.L.px(px, py, colorAt(px, py));
        }
      }
    };
    draw(1, 1, () => C.k0);
    draw(0, 0, (px, py) => on(px, py, (py - y) / hh, 4) ? C.amber : C.ink);
  }

  cursor(x, y) { this.cursorAt = [x, y]; }
  crop(name, sx, sy, sw, sh) { this.crops.push({ name, sx, sy, sw, sh }); }

  compose() {
    const c = document.createElement('canvas'); c.width = W; c.height = H;
    const g = c.getContext('2d');
    g.imageSmoothingQuality = 'high';
    if (this.bg) g.drawImage(this.bg, 0, 0, W, H); else { g.fillStyle = C.p0; g.fillRect(0, 0, W, H); }
    for (const [x, y, w, h] of this.glass) {
      g.save(); g.beginPath(); g.rect(x * S, y * S, w * S, h * S); g.clip(); g.filter = 'blur(10px)'; g.drawImage(this.bg, 0, 0, W, H); g.restore();
    }
    for (const level of this.levels) this.composeLevel(g, level);
    if (this.cursorAt) {
      const k = document.createElement('canvas'); k.width = 10; k.height = 14;
      const kg = k.getContext('2d');
      CURSOR.forEach((row, j) => [...row].forEach((ch, i) => { if (ch !== '.') { kg.fillStyle = ch === 'K' ? C.k0 : C.ink; kg.fillRect(i, j, 1, 1); } }));
      g.imageSmoothingEnabled = false;
      g.drawImage(k, this.cursorAt[0] * S, this.cursorAt[1] * S, 30, 42);
    }
    return c;
  }

  composeLevel(g, level) {
    g.imageSmoothingEnabled = false;
    g.drawImage(level.L.canvas(), 0, 0, W, H);
    for (const im of level.images) {
      g.imageSmoothingEnabled = im.smooth;
      if (!im.screenDoor) { g.drawImage(im.img, im.sx, im.sy, im.sw, im.sh); continue; }
      // A dragged item shows through every other GUI pixel instead of going half transparent.
      const t = document.createElement('canvas'); t.width = im.sw; t.height = im.sh;
      const tg = t.getContext('2d'); tg.imageSmoothingEnabled = im.smooth; tg.drawImage(im.img, 0, 0, im.sw, im.sh);
      const d = tg.getImageData(0, 0, im.sw, im.sh);
      for (let y = 0; y < im.sh; y++) for (let x = 0; x < im.sw; x++) {
        if ((Math.floor((im.sx + x) / S) + Math.floor((im.sy + y) / S)) & 1) d.data[(y * im.sw + x) * 4 + 3] = 0;
      }
      tg.putImageData(d, 0, 0);
      g.drawImage(t, im.sx, im.sy);
    }
    g.imageSmoothingEnabled = false;
    g.drawImage(level.T.canvas(), 0, 0, W, H);
    for (const t of level.texts) {
      const F = FONTS[t.font], m = mask(t.str, t.font), met = metrics(t.font);
      const dx = t.sx - 2 * F.scale, dy = t.sy - met.capTop * F.scale, dw = m.w * F.scale, dh = m.h * F.scale;
      const off = Math.max(2, F.scale), dark = tinted(t.str, t.font, C.k0);
      // One screen pixel thick: a whole font pixel would fill the gaps inside the letters.
      if (t.outline) for (const [ox, oy] of [[-1, 0], [1, 0], [0, -1], [0, 1]]) g.drawImage(dark, dx + ox, dy + oy, dw, dh);
      if (t.shadow) g.drawImage(dark, dx + off, dy + off, dw, dh);
      g.drawImage(tinted(t.str, t.font, t.color), dx, dy, dw, dh);
    }
  }
}

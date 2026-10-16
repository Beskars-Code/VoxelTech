//! The `index.html` page that shows the maps: pick a view, a base map and
//! overlays, zoom, and hover for coordinates, height and biome.

use std::path::Path;

/// Everything the page needs, as JSON (built by `main`).
pub fn write_page(out: &Path, manifest: &str, data_scripts: &[String]) -> Result<(), String> {
    let tags: Vec<String> = data_scripts.iter().map(|file| format!("<script src=\"{file}\"></script>")).collect();
    let html = PAGE.replace("/*MANIFEST*/", manifest).replace("/*DATA_SCRIPTS*/", &tags.join("\n"));
    let path = out.join("index.html");
    std::fs::write(&path, html).map_err(|err| format!("{}: {err}", path.display()))
}

const PAGE: &str = r##"<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>worldview</title>
<style>
  body { margin: 0; display: flex; height: 100vh; font: 14px system-ui, sans-serif; background: #1d2027; color: #e4e6eb; }
  #side { width: 290px; padding: 14px; overflow-y: auto; background: #252932; flex-shrink: 0; }
  #side h1 { font-size: 18px; margin: 0 0 4px; }
  #side h2 { font-size: 13px; text-transform: uppercase; letter-spacing: .06em; color: #9aa3b2; margin: 18px 0 6px; }
  #side label { display: block; padding: 2px 0; cursor: pointer; }
  #meta, #hover { color: #b8c0cc; line-height: 1.5; }
  #hover { min-height: 90px; font-variant-numeric: tabular-nums; }
  #main { flex: 1; overflow: auto; padding: 14px; }
  .stack { position: relative; }
  .stack img { position: absolute; left: 0; top: 0; image-rendering: pixelated; }
  #cut { position: absolute; left: 0; height: 1px; background: rgba(255, 80, 80, .7); pointer-events: none; }
  #section { image-rendering: pixelated; display: block; margin-top: 8px; }
  button { background: #353b47; color: inherit; border: 1px solid #485061; padding: 3px 9px; margin-right: 4px; cursor: pointer; }
  button.on { background: #4f6db3; }
  .swatch { display: inline-block; width: 12px; height: 12px; margin-right: 6px; vertical-align: -1px; }
  input[type=range] { width: 100%; }
</style>
</head>
<body>
<div id="side">
  <h1>worldview</h1>
  <div id="meta"></div>
  <h2>View</h2><div id="views"></div>
  <h2>Map</h2><div id="bases"></div>
  <h2>Overlays</h2><div id="overlays"></div>
  <label>Overlay opacity <input id="opacity" type="range" min="10" max="100" value="85"></label>
  <h2>Zoom</h2><div id="zooms"></div>
  <h2>Under the cursor</h2><div id="hover">Move over the map.</div>
  <h2>Biomes</h2><div id="legend"></div>
  <h2>Landforms</h2><div id="landform_legend"></div>
</div>
<div id="main">
  <div class="stack" id="stack"></div>
  <h2 id="sectionTitle"></h2>
  <img id="section" alt="">
</div>
/*DATA_SCRIPTS*/
<script>
const M = /*MANIFEST*/;
const state = { view: 0, base: "terrain", overlays: new Set(), zoom: 1 };
const data = document.createElement("canvas").getContext("2d", { willReadFrequently: true });
const $ = (id) => document.getElementById(id);

$("meta").innerHTML = `${M.world}, seed ${M.seed}<br>sea level y=${M.seaLevel}, height ${M.height}<br>spawn x=${M.spawn[0]}, z=${M.spawn[1]}`;
$("legend").innerHTML = M.biomes.map((b) => `<div><span class="swatch" style="background:${b.color}"></span>${b.name}</div>`).join("");
$("landform_legend").innerHTML = M.landforms.map((l) => `<div><span class="swatch" style="background:${l.color}"></span>${l.name}</div>`).join("");
$("opacity").oninput = render;

function view() { return M.views[state.view]; }

function buttons(id, items, isOn, pick) {
  $(id).innerHTML = "";
  items.forEach((item, i) => {
    const b = document.createElement("button");
    b.textContent = item.title;
    b.className = isOn(item, i) ? "on" : "";
    b.onclick = () => { pick(item, i); build(); };
    $(id).appendChild(b);
  });
}

function build() {
  buttons("views", M.views, (_, i) => i === state.view, (_, i) => { state.view = i; loadData(); });
  buttons("zooms", [1, 2, 4, 8].map((z) => ({ title: z + "x", z })), (z) => z.z === state.zoom, (z) => { state.zoom = z.z; });
  const layers = view().layers;
  $("bases").innerHTML = layers.filter((l) => l.kind === "base").map((l) =>
    `<label><input type="radio" name="base" value="${l.key}" ${l.key === state.base ? "checked" : ""}> ${l.title}</label>`).join("");
  $("overlays").innerHTML = layers.filter((l) => l.kind === "overlay").map((l) =>
    `<label><input type="checkbox" value="${l.key}" ${state.overlays.has(l.key) ? "checked" : ""}> ${l.title}</label>`).join("");
  document.querySelectorAll("#bases input").forEach((i) => i.onchange = () => { state.base = i.value; render(); });
  document.querySelectorAll("#overlays input").forEach((i) => i.onchange = () => {
    i.checked ? state.overlays.add(i.value) : state.overlays.delete(i.value); render();
  });
  render();
}

function render() {
  const v = view(), size = v.pixels * state.zoom, opacity = $("opacity").value / 100;
  const shown = v.layers.filter((l) => l.key === state.base || state.overlays.has(l.key));
  $("stack").style.width = $("stack").style.height = size + "px";
  $("stack").innerHTML = shown.map((l) =>
    `<img src="${l.file}" width="${size}" height="${size}" style="opacity:${l.kind === "overlay" ? opacity : 1}">`).join("")
    + `<div id="cut" style="top:${Math.floor(v.pixels / 2) * state.zoom}px;width:${size}px"></div>`;
  $("sectionTitle").textContent = `Cross-section along the red line (west to east), 1 pixel = 1 block of height`;
  $("section").src = v.section;
  $("section").width = size;
  $("section").height = M.height * Math.max(1, state.zoom / 2);
}

function loadData() {
  const img = new Image();
  img.onload = () => { data.canvas.width = img.width; data.canvas.height = img.height; data.drawImage(img, 0, 0); };
  img.src = VIEW_DATA[view().key];
}

$("stack").onmousemove = (e) => {
  const v = view(), rect = $("stack").getBoundingClientRect();
  const px = Math.floor((e.clientX - rect.left) / state.zoom), py = Math.floor((e.clientY - rect.top) / state.zoom);
  if (px < 0 || py < 0 || px >= v.pixels || py >= v.pixels) return;
  const step = v.span / v.pixels;
  const x = Math.floor(v.center[0] - v.span / 2 + (px + 0.5) * step), z = Math.floor(v.center[1] - v.span / 2 + (py + 0.5) * step);
  const [r, g, b] = data.getImageData(px, py, 1, 1).data;
  const top = r * 256 + g, biome = M.biomes[b] || { name: "?" };
  const above = top - M.seaLevel;
  $("hover").innerHTML = `x=${x}, z=${z}<br>ground y=${top} (${above >= 0 ? above + " above" : -above + " below"} sea level)`
    + `<br>${biome.name}<br>${step.toFixed(1)} blocks per pixel`;
};

loadData();
build();
</script>
</body>
</html>
"##;

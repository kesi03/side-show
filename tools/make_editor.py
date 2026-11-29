"""Generate the SDK 16 Editor page for side-show from the patch bank."""
import base64
import json
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BANK = os.path.join(ROOT, "patches", "side-show-patches.json")
OUT = os.path.join(ROOT, "firmware", "side-show", "editor", "index.html")

with open(BANK, "r", encoding="utf-8") as f:
    bank = json.load(f)

banner = bank["image"]["base64"]
patches = [
    {"id": p["id"], "name": p["name"], "source": p.get("source", ""),
     "motor": p["motor"], "engine": p.get("engine", 0),
     "params": p.get("params", {}), "fx": p.get("fx", {}),
     "values": p.get("values", [])}
    for p in bank["patches"]
]
motors = [m["id"] for m in bank["motors"]]
instruments = {m["id"]: m["instruments"] for m in bank["motors"]}

TEMPLATE = r'''<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>SIDE-SHOW</title>
<style>
  :root { color-scheme: dark; }
  * { box-sizing: border-box; }
  body { margin: 0; padding: 18px; background: var(--vibe-bg, #0b0d12); color: var(--vibe-fg, #f3e9d2);
         font-family: var(--vibe-font, system-ui, sans-serif); font-size: 14px; }
  h1 { font-size: 22px; letter-spacing: .12em; margin: 0 0 10px; color: var(--vibe-accent, #e8a23c); }
  h2 { font-size: 13px; text-transform: uppercase; letter-spacing: .12em; margin: 0 0 8px;
       color: var(--vibe-accent, #e8a23c); }
  .banner { width: 100%; max-width: 960px; display: block; border: 1px solid var(--vibe-line, #2a2d35);
            border-radius: 8px; background: #101219; }
  .status { margin: 10px 0 16px; max-width: 960px; padding: 10px 12px; border-radius: 6px;
            background: #151920; border: 1px solid var(--vibe-line, #2a2d35);
            font-family: ui-monospace, monospace; font-size: 12px; color: #b8bcc6; }
  .grid { display: grid; gap: 12px; grid-template-columns: repeat(auto-fit, minmax(270px, 1fr)); max-width: 1200px; }
  .card { border: 1px solid var(--vibe-line, #2a2d35); border-radius: 8px; padding: 12px; background: #11151c; }
  .wide { grid-column: 1 / -1; }
  button, select { font: inherit; color: inherit; background: #1b1f27; border: 1px solid #343945;
                   border-radius: 5px; padding: 5px 8px; cursor: pointer; }
  button:hover, select:hover { border-color: var(--vibe-accent, #e8a23c); }
  button.on { background: #3a2b0f; border-color: var(--vibe-accent, #e8a23c); color: #ffd79a; }
  button.small { padding: 3px 6px; font-size: 12px; }
  .row { display: flex; gap: 6px; flex-wrap: wrap; align-items: center; margin-bottom: 8px; }
  .chgrid { display: grid; grid-template-columns: repeat(4, 1fr); gap: 8px; }
  .ch { border: 1px solid #242932; border-radius: 6px; padding: 8px; background: #151920; }
  .ch.sel { border-color: var(--vibe-accent, #e8a23c); }
  .ch b { display: block; margin-bottom: 6px; color: #ffd79a; }
  .ch .mode { display: flex; gap: 3px; margin-bottom: 6px; }
  .ch label { display: grid; grid-template-columns: 62px 1fr; gap: 6px; align-items: center; font-size: 12px; }
  input[type=range] { width: 100%; accent-color: var(--vibe-accent, #e8a23c); }
  .patchlist { max-height: 340px; overflow: auto; border: 1px solid #242932; border-radius: 6px; }
  .patch { display: grid; grid-template-columns: 46px 1fr 110px; gap: 8px; width: 100%; border: 0;
           border-bottom: 1px solid #22262e; border-radius: 0; text-align: left; background: transparent; }
  .patch .idx { color: #6f7786; font-family: ui-monospace, monospace; }
  .patch .src { color: #6f7786; font-size: 11px; }
  .patch .motor { color: #57b6a3; font-size: 12px; text-align: right; }
  .patchdetail { margin-top: 10px; padding: 10px; border: 1px solid #242932; border-radius: 6px;
                 background: #0e1117; font-family: ui-monospace, monospace; font-size: 11px;
                 line-height: 1.45; color: #c7cdd8; white-space: pre-wrap; }
  .patch:hover { background: #1b212b; }
  .fx { display: grid; grid-template-columns: repeat(2, 1fr); gap: 6px 14px; }
  .fx label { display: grid; grid-template-columns: 88px 1fr 44px; gap: 6px; align-items: center; font-size: 12px; }
  .inst { max-height: 180px; overflow: auto; font-family: ui-monospace, monospace; font-size: 12px;
          line-height: 1.5; color: #c7cdd8; }
  .muted { color: #6f7786; }
</style>
</head>
<body>
  <h1>SIDE-SHOW · EIGHT CHANNELS</h1>
  <img class="banner" src="data:image/png;base64,{{BANNER}}" alt="SIDE-SHOW banner">
  <div class="status" id="status">STATUS …</div>

  <div class="grid">
    <section class="card wide">
      <h2>Patch bank · {{PATCHCOUNT}} factory patches</h2>
      <div class="row">
        <select id="patchmotor"><option value="-1">ALL MOTORS</option></select>
        <input id="patchsearch" placeholder="search patch name" size="24">
        <button id="prevpatch">◀ PREV</button><button id="nextpatch">NEXT ▶</button>
        <span class="muted">Loading a patch also lists all of that motor's default instruments.</span>
      </div>
      <div class="patchlist" id="patchlist"></div>
      <div class="patchdetail" id="patchdetail">Select a patch to see its original parameters.</div>
    </section>

    <section class="card">
      <h2>Channels · select / record / loop</h2>
      <div class="chgrid" id="channels"></div>
      <div class="row" style="margin-top:10px">
        <button id="run">PLAY</button><button id="stop">STOP</button>
        <button id="alloff">ALL NOTES OFF</button><button id="save">SAVE STATE</button>
      </div>
    </section>

    <section class="card">
      <h2>Instruments</h2>
      <div class="row"><select id="instmotor"></select><button id="instrefresh">LIST</button></div>
      <div class="inst" id="instruments"></div>
    </section>

    <section class="card">
      <h2>Song blocks</h2>
      <div class="row" id="blocks"></div>
      <div class="row">
        <label>bars <input id="blockbars" type="number" min="1" max="16" value="4" style="width:60px"></label>
        <button id="setbars">SET BARS</button>
        <label>next <select id="blocknext"></select></label>
        <button id="setnext">SET NEXT</button>
        <button id="blockloop" class="on">LOOP BLOCK</button>
      </div>
    </section>

    <section class="card wide">
      <h2>Effect rack · shared 16-slot chain</h2>
      <div class="row"><select id="rack"></select></div>
      <div class="fx" id="fx"></div>
    </section>
  </div>

<script src="vibe-editor.js"></script>
<script>
(async () => {
  await vibe.ready;
  const PATCHES = {{PATCHES}};
  const MOTORS = {{MOTORS}};
  const INSTRUMENTS = {{INSTRUMENTS}};
  const BLOCKS = ["INTRO","VERSE","CHORUS","SOLO","MIDDLE","BRIDGE","OUTRO","BREAK","BUILD","AMBIENCE"];
  const RACKS = ["BYPASS","mda","OPL3","wah-wah","bar-rock","SF2","STACK"];
  const MODES = ["LIVE","RECORD","LOOP"];
  let selected = 0, currentPatch = 0, loopBlock = 1;

  const $ = (id) => document.getElementById(id);
  const send = (s) => vibe.send(s);
  const pid = (id) => { const p = vibe.byId(id); return p ? p.i : -1; };
  const setP = (id, v) => { const i = pid(id); if (i >= 0) vibe.set(i, v); };
  const val = (id) => { const i = pid(id); return i >= 0 ? vibe.values[i] : 0; };

  function say(s) { $('status').textContent = s; }

  function parseStatus(text) {
    if (!text.startsWith('STATUS|')) return;
    const f = text.split('|');
    const ch = f[5] ? parseInt(f[5].replace('CH',''), 10) : NaN;
    if (!isNaN(ch) && ch >= 1 && ch <= 8) selected = ch - 1;
    const patch = parseInt(f[3], 10);
    if (!isNaN(patch) && patch !== currentPatch) currentPatch = patch;
    say(text.replace(/\|/g, '  ·  '));
    selectChannelUI();
    highlightPatch();
    showPatch(currentPatch);
  }
  function parseInstruments(text) {
    if (!text.startsWith('INST|')) return;
    const lines = text.split('\n');
    const head = lines[0].split('|');
    const motor = parseInt(head[1], 10);
    $('instmotor').value = String(motor);
    const list = lines.slice(1).filter(Boolean);
    $('instruments').textContent = list.length ? list.join('  ·  ') : '(no default instruments)';
  }
  vibe.onData((bytes) => {
    let text = '';
    try { text = new TextDecoder().decode(bytes); }
    catch (e) { text = String.fromCharCode.apply(null, bytes); }
    parseStatus(text);
    parseInstruments(text);
  });

  for (let m = 0; m < MOTORS.length; m++) {
    const o = document.createElement('option'); o.value = String(m); o.textContent = MOTORS[m];
    $('patchmotor').append(o); $('instmotor').append(o.cloneNode(true));
    $('blocknext').append(o.cloneNode(true)); // replaced with blocks below
  }
  $('blocknext').innerHTML = '';
  for (let b = 0; b < BLOCKS.length; b++) {
    const o = document.createElement('option'); o.value = String(b); o.textContent = BLOCKS[b];
    $('blocknext').append(o);
    const btn = document.createElement('button'); btn.textContent = BLOCKS[b]; btn.dataset.block = String(b);
    btn.onclick = () => setP('block', b);
    $('blocks').append(btn);
  }
  for (let r = 0; r < RACKS.length; r++) {
    const o = document.createElement('option'); o.value = String(r); o.textContent = RACKS[r];
    $('rack').append(o);
  }

  function renderPatches() {
    const motor = parseInt($('patchmotor').value, 10);
    const q = $('patchsearch').value.trim().toLowerCase();
    const list = $('patchlist'); list.innerHTML = '';
    for (let i = 0; i < PATCHES.length; i++) {
      const p = PATCHES[i];
      if (motor >= 0 && p.motor !== MOTORS[motor]) continue;
      if (q && p.name.toLowerCase().indexOf(q) < 0) continue;
      const b = document.createElement('button'); b.className = 'patch'; b.dataset.patch = String(i);
      b.innerHTML = '<span class="idx">' + i + '</span><span>' + p.name +
                    '<br><span class="src">' + (p.source || '') + ' · #' + p.engine + '</span></span>' +
                    '<span class="motor">' + p.motor + '</span>';
      b.onclick = () => { currentPatch = i; send('PATCH ' + i + ' ' + selected);
                          highlightPatch(); showPatch(i); };
      list.append(b);
    }
    highlightPatch();
    showPatch(currentPatch);
  }
  function highlightPatch() {
    for (const el of $('patchlist').querySelectorAll('.patch'))
      el.classList.toggle('on', parseInt(el.dataset.patch, 10) === currentPatch);
  }
  function showPatch(i) {
    const p = PATCHES[i];
    if (!p) return;
    $('patchdetail').textContent =
      p.source + ' · ' + p.name + '\n' +
      'motor: ' + p.motor + '   engine: ' + p.engine + '\n' +
      'params: ' + JSON.stringify(p.params) + '\n' +
      'fx: ' + JSON.stringify(p.fx);
  }
  $('patchmotor').onchange = renderPatches;
  $('patchsearch').oninput = renderPatches;
  $('prevpatch').onclick = () => send('PATCHPREV');
  $('nextpatch').onclick = () => send('PATCHNEXT');
  renderPatches();

  function selectChannelUI() {
    for (const el of $('channels').querySelectorAll('.ch'))
      el.classList.toggle('sel', parseInt(el.dataset.ch, 10) === selected);
  }
  for (let c = 0; c < 8; c++) {
    const d = document.createElement('div'); d.className = 'ch'; d.dataset.ch = String(c);
    d.innerHTML = '<b>CH ' + (c+1) + '</b>' +
      '<div class="mode">' + MODES.map((m,i) => '<button class="small modebtn" data-mode="'+i+'">'+m+'</button>').join('') + '</div>' +
      '<label>L<input type="range" min="0" max="1000" class="lvl"></label>' +
      '<label>PAN<input type="range" min="-1000" max="1000" class="pan"></label>' +
      '<div class="row"><button class="small mute">M</button><button class="small solo">S</button><button class="small arm">ARM</button><button class="small clr">CLR LOOP</button></div>';
    d.onclick = (e) => { if (!e.target.closest('button') && !e.target.closest('input')) setP('mix_select', c+1); };
    const modeBtns = d.querySelectorAll('.modebtn');
    for (let i = 0; i < modeBtns.length; i++) {
      modeBtns[i].onclick = () => { setP('ch_'+c+'_mode', i); };
    }
    d.querySelector('.lvl').oninput = (e) => setP('mix_'+c+'_level', e.target.value / 1000);
    d.querySelector('.pan').oninput = (e) => setP('mix_'+c+'_pan', e.target.value / 1000);
    d.querySelector('.mute').onclick = (e) => { const p = pid('mix_'+c+'_mute'); vibe.set(p, val('mix_'+c+'_mute') ? 0 : 1); };
    d.querySelector('.solo').onclick = (e) => { const p = pid('mix_'+c+'_solo'); vibe.set(p, val('mix_'+c+'_solo') ? 0 : 1); };
    d.querySelector('.arm').onclick = (e) => { const p = pid('mix_'+c+'_arm'); vibe.set(p, val('mix_'+c+'_arm') ? 0 : 1); };
    d.querySelector('.clr').onclick = () => send('CLEAR ' + c);
    $('channels').append(d);
  }

  const fxParams = vibe.params.filter(p => p.id.startsWith('fx_') && p.max === 1000);
  for (const p of fxParams) {
    const l = document.createElement('label');
    const s = document.createElement('input'), v = document.createElement('span');
    s.type = 'range'; s.min = 0; s.max = 1000; s.dataset.param = p.id;
    l.append(p.name, s, v); $('fx').append(l);
    s.oninput = () => vibe.set(p.i, Number(s.value));
  }
  function refresh() {
    selectChannelUI();
    for (const c of [].slice.call($('channels').children)) {
      const n = c.dataset.ch;
      const mode = Math.round(val('ch_'+n+'_mode'));
      for (let i = 0; i < 3; i++) c.querySelectorAll('.modebtn')[i].classList.toggle('on', i === mode);
      c.querySelector('.lvl').value = Math.round(val('mix_'+n+'_level') * 1000);
      c.querySelector('.pan').value = Math.round(val('mix_'+n+'_pan') * 1000);
      c.querySelector('.mute').classList.toggle('on', val('mix_'+n+'_mute') > 0);
      c.querySelector('.solo').classList.toggle('on', val('mix_'+n+'_solo') > 0);
      c.querySelector('.arm').classList.toggle('on', val('mix_'+n+'_arm') > 0);
    }
    for (const el of $('fx').querySelectorAll('input')) {
      const i = pid(el.dataset.param);
      if (i >= 0) { el.value = vibe.values[i]; el.nextElementSibling.textContent = String(Math.round(vibe.values[i])); }
    }
    const rack = Math.round(val('fx_rack'));
    $('rack').value = String(rack);
    const block = Math.round(val('block'));
    for (const b of $('blocks').children) b.classList.toggle('on', Number(b.dataset.block) === block);
    $('blockbars').value = String(Math.round(val('block_bars')));
  }
  vibe.onValues(refresh);
  refresh();

  $('rack').onchange = (e) => setP('fx_rack', Number(e.target.value));
  $('setbars').onclick = () => send('BSET ' + Math.round(val('block')) + ' 0 ' + $('blockbars').value);
  $('setnext').onclick = () => send('BSET ' + Math.round(val('block')) + ' 1 ' + $('blocknext').value);
  $('blockloop').onclick = () => { loopBlock = loopBlock ? 0 : 1; $('blockloop').classList.toggle('on', loopBlock);
                                  send('BSET ' + Math.round(val('block')) + ' 2 ' + loopBlock); };
  $('run').onclick = () => send('RUN 1');
  $('stop').onclick = () => send('RUN 0');
  $('alloff').onclick = () => send('ALL_OFF');
  $('save').onclick = () => send('SAVE');
  $('instrefresh').onclick = () => send('INST ' + $('instmotor').value);
  $('instmotor').onchange = () => send('INST ' + $('instmotor').value);

  send('STATUS');
  send('INST ' + $('instmotor').value);
})();
</script>
</body>
</html>
'''

html = (TEMPLATE.replace("{{BANNER}}", banner)
        .replace("{{PATCHCOUNT}}", str(len(patches)))
        .replace("{{PATCHES}}", json.dumps(patches, separators=(",", ":")))
        .replace("{{MOTORS}}", json.dumps(motors, separators=(",", ":")))
        .replace("{{INSTRUMENTS}}", json.dumps(instruments, separators=(",", ":"))))
os.makedirs(os.path.dirname(OUT), exist_ok=True)
with open(OUT, "w", encoding="utf-8", newline="\n") as f:
    f.write(html)
print("wrote", OUT, len(html), "bytes")

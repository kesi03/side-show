import fs from 'fs';
const bytes = fs.readFileSync(process.argv[2] || 'sdk/build/side-show.wasm');
const mod = new WebAssembly.Module(bytes);
const inst = new WebAssembly.Instance(mod, { env: {
  vibe_host_log: () => {},
  vibe_host_request: () => {},
  vibe_host_store: (op, np, nl, dp, len) => op === 4 ? 0 : -1,
}});
const x = inst.exports;
const SR = 48000, BLOCK = 128;
x.vibe_wasm_init(SR);
let peak = 0, sum = 0, worst = 0;
const secs = +(process.argv[3] || 6);
const blocks = Math.ceil(secs * SR / BLOCK);
for (let b = 0; b < blocks; b++) {
  if (b === Math.floor(blocks * 0.2)) { x.vibe_wasm_event(2, 12, 1, 0.8, 0); x.vibe_wasm_event(5, 0, 0, 0, 0x90 | 60 << 8 | 100 << 16); }
  if (b === Math.floor(blocks * 0.7)) { x.vibe_wasm_event(2, 12, 0, 0, 0); x.vibe_wasm_event(5, 0, 0, 0, 0x80 | 60 << 8); }
  if (b % 40 === 0) x.vibe_wasm_event(4, b / 40 % 7, 0, 1, 0);
  if (b % 97 === 0) x.vibe_wasm_event(3, b / 97 % 24, 1, 0, 0);
  if (b % 97 === 3) x.vibe_wasm_event(3, b / 97 % 24, 0, 0, 0);
  const t0 = performance.now();
  x.vibe_wasm_audio(BLOCK, 0);
  const ms = performance.now() - t0; if (ms > worst) worst = ms; sum += ms;
  const io = new Float32Array(x.memory.buffer, x.vibe_wasm_io(), 768);
  for (let i = 0; i < BLOCK; i++) { peak = Math.max(peak, Math.abs(io[256 + i]), Math.abs(io[512 + i])); }
  if (b % 12 === 0) x.vibe_wasm_draw();
  if (b % Math.ceil(SR / BLOCK) === 0) console.log('sec', b * BLOCK / SR, 'mean ms', (sum / (b + 1)).toFixed(2), 'worst', worst.toFixed(2), 'peak', peak.toFixed(3));
}
console.log('DONE', secs, 'mean ms', (sum / blocks).toFixed(2), 'worst', worst.toFixed(2), 'peak', peak.toFixed(3));

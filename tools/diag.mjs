import fs from 'fs';
const file = process.argv[2] || 'sdk/build/side-show.wasm';
const bytes = fs.readFileSync(file);
const mod = new WebAssembly.Module(bytes);
const imports = { env: {
  vibe_host_log: () => {},
  vibe_host_request: () => {},
  vibe_host_store: (op, np, nl, dp, len) => {
    if (op === 4) return 0;
    return -1;
  },
}};
const inst = new WebAssembly.Instance(mod, imports);
const x = inst.exports;
console.log('version', x.vibe_sdk_version(), 'flows', x.vibe_wasm_flows ? x.vibe_wasm_flows() : 'n/a');
let t = performance.now();
x.vibe_wasm_init(48000);
console.log('init ms', (performance.now() - t).toFixed(1));
t = performance.now();
const io = x.vibe_wasm_io();
console.log('io', io);
x.vibe_wasm_audio(128, 0);
console.log('audio ms', (performance.now() - t).toFixed(1));
t = performance.now();
x.vibe_wasm_draw();
console.log('draw ms', (performance.now() - t).toFixed(1));

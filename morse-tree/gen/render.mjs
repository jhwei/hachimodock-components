import fs from 'node:fs';
import zlib from 'node:zlib';
const PC = process.env.HACHIMODOCK_PC;
if (!PC) throw new Error('Set HACHIMODOCK_PC to the pc/ directory of a HachimoDock source checkout');
const { createRuntime } = await import(PC + '/src/component-center/wasm-preview/runtime.mjs');
const { createWasmFrameRenderer } = await import(PC + '/src/component-center/wasm-preview/frame.mjs');
const { loadPreviewFonts } = await import(PC + '/scripts/wasm-preview-font.mjs');
const [wasmPath, saveJson, outDir, script] = process.argv.slice(2);
const tones = [], saves = [];
const draw = createWasmFrameRenderer(await loadPreviewFonts());
const fixedNow = Date.parse('2026-11-27T14:30:00+08:00');
const run = await createRuntime(fs.readFileSync(wasmPath), JSON.parse(saveJson || '{}'), { now: () => fixedNow });
const canvas = { width: 0, height: 0, img: null, getContext: () => ({ createImageData: (w, h) => ({ width: w, height: h, data: new Uint8ClampedArray(w * h * 4) }), putImageData(i) { canvas.img = i; } }) };
draw(canvas, run('init', []));
let lastTexts = [];
let maxText = 0, maxTexts = 0, maxOps = 0;
function frame(n = 1) { for (let i = 0; i < n; i++) { const r = run('frame', [33]); tones.push(...r.tones); lastTexts = r.texts; maxTexts = Math.max(maxTexts, r.texts.length); maxOps = Math.max(maxOps, r.pixels.length); draw(canvas, r); } }
const INPUTS = { 'knob.rotate_ccw': 1, 'knob.rotate_cw': 2, 'joystick.up': 3, 'joystick.down': 4, 'button.sw1.short_press': 5, 'button.sw2.short_press': 6 };
function frameMs(ms) { const r = run('frame', [Math.min(ms, 80)]); tones.push(...r.tones); saves.push(...r.saves); lastTexts = r.texts; draw(canvas, r); }
function dump(tag) { console.log(tag, lastTexts.map(t => t.value).join(' | ')); }
const KEYS = { up: 3, down: 4, left: 1, right: 2, a: 5, b: 6 };
function png(file) {
  const { width: w, height: h, data } = canvas.img; const raw = Buffer.alloc((w * 3 + 1) * h);
  for (let y = 0; y < h; y++) { raw[y * (w * 3 + 1)] = 0; for (let x = 0; x < w; x++) { const s = (y * w + x) * 4, d = y * (w * 3 + 1) + 1 + x * 3; raw[d] = data[s]; raw[d + 1] = data[s + 1]; raw[d + 2] = data[s + 2]; } }
  const crcT = Array.from({ length: 256 }, (_, n) => { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c >>> 0; });
  const crc = b => { let c = ~0; for (const x of b) c = crcT[(c ^ x) & 255] ^ (c >>> 8); return ~c >>> 0; };
  const chunk = (t, d) => { const l = Buffer.alloc(4); l.writeUInt32BE(d.length); const td = Buffer.concat([Buffer.from(t), d]); const c = Buffer.alloc(4); c.writeUInt32BE(crc(td)); return Buffer.concat([l, td, c]); };
  const ihdr = Buffer.alloc(13); ihdr.writeUInt32BE(w, 0); ihdr.writeUInt32BE(h, 4); ihdr[8] = 8; ihdr[9] = 2;
  fs.writeFileSync(file, Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', ihdr), chunk('IDAT', zlib.deflateSync(raw)), chunk('IEND', Buffer.alloc(0))]));
}
for (const step of script.split(',')) {
  const [cmd, arg] = step.split(':');
  if (cmd === 'f') frame(Number(arg));
  else if (cmd === 'k') { const r = run('event', [4, KEYS[arg], 0]); tones.push(...r.tones); frame(1); }
  else if (cmd === 'w') frame(Math.ceil(Number(arg) / 33));
  else if (cmd === 'trace') {
    let n = 0;
    for (const line of fs.readFileSync(arg, 'utf8').split('\n')) {
      n++; const [c, ...rest] = line.trim().split(' ');
      if (c === 'frame') frameMs(Number(rest[0]));
      else if (c === 'input') { const r = run('event', [4, INPUTS[rest[0]], 0]); tones.push(...r.tones); }
      else if (c === 'dump') dump('L' + n);
      else if (c === 'shot') png(`${outDir}/${rest[0]}.png`);
    }
  }
  else if (cmd === 'shot') { png(`${outDir}/${arg}.png`); console.log('shot', arg); }
}
console.log(JSON.stringify({ maxTexts, maxOps, tones: tones.length, toneList: tones, saves, lastTone: tones.at(-1) }));

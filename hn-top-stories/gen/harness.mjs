import fs from 'node:fs';
import zlib from 'node:zlib';
const PC = process.env.HACHIMODOCK_PC;
if (!PC) throw new Error('Set HACHIMODOCK_PC to the pc/ directory of a HachimoDock source checkout');
const { createRuntime } = await import(PC + '/src/component-center/wasm-preview/runtime.mjs');
const { createWasmFrameRenderer } = await import(PC + '/src/component-center/wasm-preview/frame.mjs');
const { loadPreviewFonts } = await import(PC + '/scripts/wasm-preview-font.mjs');
const [wasmPath, dataDir, outDir, script, mode = 'ok'] = process.argv.slice(2);
const draw = createWasmFrameRenderer(await loadPreviewFonts());
// --- mock component-network ---
let nextReq = 1, nextHandle = 100; const queue = [], bodies = new Map();
const enc = new TextEncoder();
const services = mode === 'none' ? undefined : {
  submit(bytes) {
    const r = JSON.parse(new TextDecoder().decode(bytes));
    if (r.origin !== 'https://hacker-news.firebaseio.com' || r.method !== 'GET') return -2;
    const id = nextReq++; let status = 200, body;
    if (mode === 'fail') status = 503, body = new Uint8Array();
    else if (r.path.startsWith('/v0/topstories.json')) body = fs.readFileSync(dataDir + '/top.json');
    else { const m = r.path.match(/^\/v0\/item\/(\d+)\.json$/); body = m && fs.existsSync(`${dataDir}/items/${m[1]}.json`) ? fs.readFileSync(`${dataDir}/items/${m[1]}.json`) : enc.encode('null'); }
    const h = nextHandle++; bodies.set(h, body);
    queue.push({ type: 'http', handle: h, request: id, status, bytes: body.length, topic: '' });
    return id;
  },
  poll(cap) { const e = queue.shift(); return e ? enc.encode(JSON.stringify(e)) : null; },
  read(h, off, cap) { const b = bodies.get(h); return b ? b.subarray(off, off + cap) : -3; },
  release(h) { bodies.delete(h); return 0; },
};
const fixedNow = Date.parse('2026-11-27T14:30:00+08:00');
const run = await createRuntime(fs.readFileSync(wasmPath), {}, { services, now: () => fixedNow });
const canvas = { width: 0, height: 0, img: null, getContext: () => ({ createImageData: (w, h) => ({ width: w, height: h, data: new Uint8ClampedArray(w * h * 4) }), putImageData(i) { canvas.img = i; } }) };
draw(canvas, run('init', []));
let maxText = 0, maxTexts = 0, maxOps = 0;
function frame(n = 1) { for (let i = 0; i < n; i++) { const r = run('frame', [33]); maxTexts = Math.max(maxTexts, r.texts.length); maxOps = Math.max(maxOps, r.pixels.length); draw(canvas, r); } }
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
  else if (cmd === 'k') { run('event', [4, KEYS[arg], 0]); frame(1); }
  else if (cmd === 'shot') { png(`${outDir}/${arg}.png`); console.log('shot', arg); }
}
console.log(JSON.stringify({ maxTexts, maxOps, pendingQueue: queue.length }));

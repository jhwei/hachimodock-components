const PC = process.env.HACHIMODOCK_PC;
if (!PC) throw new Error('Set HACHIMODOCK_PC to the pc/ directory of a HachimoDock source checkout');
const { loadPreviewFonts } = await import(PC + '/scripts/wasm-preview-font.mjs');
const [f16] = await loadPreviewFonts();
const lookup = new Map();
for (const [start, length, first, sparse] of f16.mappings) {
  if (sparse) sparse.forEach((o, i) => lookup.set(start + o, first + i)); else for (let i = 0; i < length; i++) lookup.set(start + i, first + i);
}
const adv = cp => { const id = lookup.get(cp); if (!id) return null; const g = f16.glyphs[id]; return ((g[1] + 8) >> 4) || g[2]; };
const a = []; for (let c = 32; c < 127; c++) a.push(adv(c) ?? 10);
console.log(JSON.stringify(a));
console.log('CJK 中', adv(0x4e2d), '，', adv(0xff0c), '· ', adv(0xb7), '— ', adv(0x2014), '’', adv(0x2019), '“', adv(0x201c), 'é', adv(0xe9), 'glyphs', lookup.size);

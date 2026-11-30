// Generates game.trace. Random letters (practice, listen, challenge) depend on key
// timing, so each one is read off the screen by replaying the trace so far in the
// same preview runtime, then the matching inputs are written. Usage:
//   node gen/make_trace.mjs <app.wasm> > game.trace
import fs from 'node:fs';
const PC = process.env.HACHIMODOCK_PC;
if (!PC) throw new Error('Set HACHIMODOCK_PC to the pc/ directory of a HachimoDock source checkout');
const { createRuntime } = await import(PC + '/src/component-center/wasm-preview/runtime.mjs');
const wasm = fs.readFileSync(process.argv[2]);

const CODES = { E: '.', T: '-', I: '..', A: '.-', N: '-.', M: '--', S: '...', U: '..-', R: '.-.', W: '.--',
  D: '-..', K: '-.-', G: '--.', O: '---', H: '....', V: '...-', F: '..-.', L: '.-..', P: '.--.', J: '.---',
  B: '-...', X: '-..-', C: '-.-.', Y: '-.--', Z: '--..', Q: '--.-' };
const INPUTS = { 'knob.rotate_ccw': 1, 'knob.rotate_cw': 2, 'joystick.up': 3, 'joystick.down': 4,
  'button.sw1.short_press': 5, 'button.sw2.short_press': 6 };
const SEED = { 5: 8 };
const lines = ['seed-save 5 8'];

// Same semantics as the checker: frame elapsed is capped at 80 ms.
async function screen() {
  const run = await createRuntime(wasm, SEED, { now: () => 0 });
  run('init', []);
  let texts = [];
  for (const l of lines) {
    const [c, a] = l.split(' ');
    if (c === 'frame') texts = run('frame', [Math.min(Number(a), 80)]).texts.map(t => t.value);
    else if (c === 'input') run('event', [4, INPUTS[a], 0]);
  }
  return texts;
}
// The prompt letter is the single A-Z text right after a label such as 请发 / 答案.
async function letterAfter(label) {
  const t = await screen();
  const i = t.indexOf(label);
  if (i < 0 || !/^[A-Z]$/.test(t[i + 1] ?? '')) throw new Error(`no letter after ${label}: ${t.join('|')}`);
  return t[i + 1];
}

const f = (ms = 33) => lines.push(`frame ${ms}`);
const wait = ms => { for (let t = 0; t < ms; t += 80) f(80); };
const input = (ev, ms = 33) => { lines.push(`input ${ev}`); f(ms); };
const obs = () => lines.push('observe');
const expect = s => lines.push(s);
const key = code => { for (const ch of code) input(ch === '.' ? 'knob.rotate_ccw' : 'knob.rotate_cw'); };

// ---- menu ----
f(0); expect('text 莫斯电码树');
obs(); input('joystick.down'); expect('appeared 照着题目发电码');
obs(); input('joystick.up'); expect('appeared 随便发，屏幕实时翻译');
obs(); input('knob.rotate_cw'); expect('appeared 照着题目发电码');
obs(); input('knob.rotate_ccw'); expect('appeared 随便发，屏幕实时翻译');

// ---- free sending ----
obs(); input('button.sw1.short_press'); expect('appeared SW1 清空');
obs(); input('knob.rotate_ccw'); expect('pixel-changed 90 340 fd88'); expect('appeared 停一下＝结束字母');
obs(); input('knob.rotate_cw'); expect('pixel-changed 140 340 fd88');
obs(); input('joystick.down'); expect('appeared A_'); expect('appeared 空格');
obs(); input('joystick.down'); expect('appeared A _');
obs(); input('joystick.up'); expect('appeared A_');
obs(); input('joystick.up'); expect('appeared _');
input('knob.rotate_cw'); obs(); wait(1600); expect('appeared T_');
obs(); input('button.sw2.short_press'); expect('appeared 随便发，屏幕实时翻译');

// ---- practice: one wrong answer, then master E and T to unlock level 2 ----
obs(); input('joystick.down'); expect('appeared 照着题目发电码');
obs(); input('button.sw1.short_press'); expect('appeared 连对 0/3');
let target = await letterAfter('请发');
obs(); key(target === 'E' ? '-' : '.'); expect('appeared 不对，看正确路径');
const streak = { E: 0, T: 0 };
for (;;) {
  wait(2400);
  target = await letterAfter('请发');
  key(CODES[target]);
  streak[target]++;
  const last = streak.E >= 3 && streak.T >= 3;
  const mastered = streak[target] === 3;
  if (mastered || last) obs();
  input('joystick.down');
  if (last) { expect('slot-changed 0 2'); expect('appeared 解锁新的一层字母！'); break; }
  if (mastered) expect(`slot-changed 1 ${1 << (target.charCodeAt(0) - 65)}`);
}
wait(2000);
obs(); input('button.sw2.short_press'); expect('appeared 照着题目发电码');

// ---- listen: key during playback stops it, correct answer demos the path ----
input('joystick.down');
obs(); input('button.sw1.short_press'); expect('appeared 听……');
// Probe the question: a 5-dit code is wrong for every letter and reveals the answer.
{
  const mark = lines.length;
  key('.....'); wait(400);
  target = await letterAfter('答案');
  lines.length = mark;
}
obs(); key(CODES[target][0]); expect('appeared 把听到的发回来');
key(CODES[target].slice(1));
obs(); input('joystick.down'); expect('slot-changed 3 1'); expect('appeared 连对 1  最高 1');
// The path demo after a correct answer lights the first node (E left, T right).
obs(); wait(640); expect(`pixel-changed ${CODES[target][0] === '.' ? 150 : 470} 122 fd88`);
wait(4000);
obs(); input('joystick.up'); expect('appeared 听……');
obs(); input('button.sw2.short_press'); expect('appeared 听声音，把电码发回来');

// ---- challenge ----
input('joystick.down');
obs(); input('button.sw1.short_press'); expect('appeared 按 SW1 开始');
obs(); input('button.sw1.short_press'); expect('appeared 剩余 60 秒  得分 0');
{
  // Header, then the 26 tree labels ending at Q, then the current letter (nothing typed yet).
  const t = await screen();
  target = t[t.indexOf('Q') + 1];
  if (!/^[A-Z]$/.test(target)) throw new Error('no challenge letter: ' + t.join('|'));
}
key(CODES[target].slice(0, -1));
obs(); input(CODES[target].slice(-1) === '.' ? 'knob.rotate_ccw' : 'knob.rotate_cw');
input('joystick.down'); expect('appeared 剩余 60 秒  得分 1');
wait(640);
obs(); input('button.sw1.short_press'); expect('unchanged');
obs(); wait(60800); expect('slot-changed 2 1'); expect('appeared 时间到  得分 1');
obs(); input('button.sw1.short_press'); expect('appeared 剩余 60 秒  得分 0');

// ---- settings ----
input('button.sw2.short_press');
input('joystick.down');
obs(); input('button.sw1.short_press'); expect('appeared 电码速度');
obs(); input('knob.rotate_cw'); expect('slot-changed 5 9'); expect('appeared 中');
obs(); input('joystick.down'); input('knob.rotate_ccw'); expect('slot-changed 5 13'); expect('appeared 关');
// ---- reset progress: two-step confirm; timeout and other keys cancel ----
obs(); input('joystick.down'); expect('appeared SW1 重置');
obs(); input('button.sw1.short_press'); expect('appeared 再按一次 SW1 确认重置');
wait(3200);
obs(); input('button.sw1.short_press'); expect('appeared 再按一次 SW1 确认重置');
input('knob.rotate_cw');
obs(); input('button.sw1.short_press'); expect('appeared 再按一次 SW1 确认重置');
obs(); input('button.sw1.short_press');
expect('slot-changed 0 1'); expect('slot-changed 1 0'); expect('slot-changed 2 0'); expect('slot-changed 3 0');
expect('appeared 已重置，从第 1 关重新开始');
obs(); input('button.sw2.short_press'); expect('appeared 电码速度和声音'); expect('appeared 第 1 关  已掌握 0/26');

process.stdout.write(lines.join('\n') + '\n');

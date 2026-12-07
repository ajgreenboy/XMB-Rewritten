// Captures the XMB with TV overscan on (native-xmb/audit/OVERSCAN.md): seeds display/overscan in a scratch data dir, runs the
// exe at a fixed window size and grabs one frame. With overscan on, the grab is the whole window, black border included.
//
//   bun work/overscan-grab.ts --exe <exe> --percent 5 --out C:/dev/out/overscan-shots/p5.png [--size 1920x1080] [--tokens wait,RIGHT,...]
import { mkdirSync, mkdtempSync, readFileSync, existsSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';

const a = process.argv.slice(2);
const opt = (n: string, d = '') => { const i = a.indexOf('--' + n); return i < 0 ? d : (a[i + 1] ?? ''); };
const exe = opt('exe'); const out = opt('out');
if (!exe || !out) { console.error('usage: --exe <exe> --out <png> [--percent N] [--size WxH] [--tokens a,b]'); process.exit(2); }
const percent = Number(opt('percent', '0'));
const size = opt('size', '1920x1080');
const tokens = opt('tokens', 'wait,wait,wait').split(',').filter(Boolean);
mkdirSync(join(out, '..'), { recursive: true });
const dir = mkdtempSync(join('C:/dev/out', 'overscan-run-'));
mkdirSync(join(dir, 'data'), { recursive: true }); mkdirSync(join(dir, 'tmp'), { recursive: true });
writeFileSync(join(dir, 'data', 'preferences.json'), JSON.stringify({ version: 2, active: '', values: { 'display/overscan': percent } }));
const log = join(dir, 'x.log');
const env: Record<string, string> = {
  ...process.env as Record<string, string>,
  TEMP: join(dir, 'tmp'), TMP: join(dir, 'tmp'), XMB_SINGLE_INSTANCE: '0', XMB_STEAM_ARTWORK: '0', XMB_STEAM_ACTIVITY: '0',
  XMB_POWER_DRY_RUN: '1', XMB_AUDIO_DRY_RUN: '1', XMB_LOG: log, XMB_STEAM_ROOT: join(dir, 'no-steam'),
};
mkdirSync(env.XMB_STEAM_ROOT, { recursive: true });
const args = ['--dev-flash', 'C:/dev/rpcs3/bin/dev_flash', '--data-dir', join(dir, 'data'), '--vsh-modules', 'C:/dev/xmb/fw493/vsh_module',
  '--render-clock', '30', '--background-clock', '2026-10-25T12:32:00', '--ui-clock', '2026-10-25T12:32:00', '--focus-time', '2000',
  '--script', [`size=${size}`, ...tokens, `grab=${out}`, 'quit'].join(',')];
const proc = Bun.spawn([exe, ...args], { stdout: 'ignore', stderr: 'pipe', env });
const err = new Response(proc.stderr).text();
const t = setTimeout(() => proc.kill(), 120000);
const code = await proc.exited; clearTimeout(t); await err;
const text = existsSync(log) ? readFileSync(log, 'utf8') : '';
for (const l of text.split('\n')) if (/script: grab|native frames/i.test(l)) console.log(l.trim());
console.log(`exit ${code}  dir ${dir}`);

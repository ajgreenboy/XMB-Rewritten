// htpc-remote.ts: run the capture harnesses on the living-room PC from the development PC.
//
// The kiosk XMB owns the TV session, so anything that opens a window has to run inside that interactive session.
// This tool pushes the harness and its fixtures over SSH, runs a PowerShell body as a one-shot scheduled task in the
// logged-in user's session (the kiosk task is stopped first and started again afterwards), waits for it, and prints
// what it wrote. Nothing about the machine is stored in the repo: the connection comes from the environment.
//
//   HTPC_SSH       user@host for ssh/scp (key login, no password prompts)
//   HTPC_KEY       private key file
//   HTPC_INSTALL   the XMB install folder on the HTPC (re-ps3-native.exe lives there)
//   HTPC_TASK      the kiosk scheduled task name (default re-ps3-native-kiosk)
//   HTPC_RUN_USER  the interactive Windows user that owns the TV session (the task runs as this user)
//   HTPC_WORK      scratch folder on the HTPC (default C:\Users\Public\htpc-parity)
//
//   bun work/htpc-remote.ts push                        copy the harness, references, bun and fixtures (about 200 MB)
//   bun work/htpc-remote.ts parity [parity.ts args]     capture + score on the HTPC; the scorecard lands in out/htpc/
//   bun work/htpc-remote.ts layers [ab-layers.ts args]  the per-layer and named-state gates on the HTPC
//   bun work/htpc-remote.ts exec <file.ps1>             run a PowerShell file in the TV session (kiosk stopped meanwhile)
//   bun work/htpc-remote.ts pull <remote-path> [local]  fetch a file or folder from the HTPC into out/htpc/
//   bun work/htpc-remote.ts clean                       delete everything push created and the scheduled task
//
// Frames from a 4K display at 200% scaling are box-filtered to 1080p (PARITY_DOWNSCALE_2X=1, set for parity/layers).
import { existsSync, mkdirSync, readFileSync, rmSync, writeFileSync, cpSync } from 'node:fs';
import { join, resolve, basename } from 'node:path';

const repo = resolve(import.meta.dir, '..');
const need = (name: string) => { const v = process.env[name]; if (!v) { console.error(`htpc-remote: set ${name} (see the header of work/htpc-remote.ts)`); process.exit(2); } return v; };
const ssh = () => need('HTPC_SSH');
const key = () => need('HTPC_KEY');
const install = () => need('HTPC_INSTALL');
const runUser = () => need('HTPC_RUN_USER');
const task = () => process.env.HTPC_TASK || 're-ps3-native-kiosk';
const work = () => process.env.HTPC_WORK || 'C:\\Users\\Public\\htpc-parity';
const outLocal = join(repo, 'out', 'htpc');
const sshOpts = () => ['-i', key(), '-o', 'IdentitiesOnly=yes', '-o', 'BatchMode=yes', '-o', 'ConnectTimeout=10'];

function run(cmd: string[], opts: { quiet?: boolean } = {}) {
  const p = Bun.spawnSync(cmd, { stdout: 'pipe', stderr: 'pipe' });
  const out = p.stdout.toString(), err = p.stderr.toString().split('\n').filter(l => !/post-quantum|store now|may need to be upgraded|openssh\.com\/pq/.test(l)).join('\n').trim();
  if (!opts.quiet && err) console.error(err);
  return { code: p.exitCode, out };
}
const remote = (command: string) => run(['ssh', ...sshOpts(), ssh(), command]);
const upload = (local: string, remotePath: string) => run(['scp', '-q', ...sshOpts(), local, `${ssh()}:${remotePath.replaceAll('\\', '/')}`]);
const download = (remotePath: string, local: string, recursive = false) =>
  run(['scp', '-q', ...(recursive ? ['-r'] : []), ...sshOpts(), `${ssh()}:${remotePath.replaceAll('\\', '/')}`, local]);
const sleep = (ms: number) => new Promise(r => setTimeout(r, ms));

// Runs a PowerShell body in the TV session. The body can use $inst (install folder), $w (scratch folder) and write
// whatever it likes to $o (an output folder); the whole folder is returned to out/htpc/<name>.
async function inSession(name: string, body: string, timeoutMs = 3_000_000) {
  const o = `${work()}\\out-${name}`;
  const script = [
    `$inst='${install()}'; $w='${work()}'; $o='${o}'`,
    `New-Item -ItemType Directory $o -Force | Out-Null; Remove-Item "$o\\done" -EA 0`,
    `Stop-ScheduledTask ${task()} -EA 0`,
    `Get-CimInstance Win32_Process | ? { $_.ExecutablePath -and $_.ExecutablePath.StartsWith($inst+'\\',[StringComparison]::OrdinalIgnoreCase) } | % { Stop-Process -Id $_.ProcessId -Force }`,
    `Start-Sleep 3`,
    `try {`, body, `} catch { "error: $_" | Out-File "$o\\error.txt" } finally {`,
    `"done" | Out-File "$o\\done"; Start-Sleep 2; Start-ScheduledTask ${task()} }`,
  ].join('\n');
  mkdirSync(outLocal, { recursive: true });
  const local = join(outLocal, `job-${name}.ps1`);
  writeFileSync(local, script);
  upload(local, `${work()}\\job.ps1`);
  const create = `schtasks /create /tn xmbjob /tr "powershell -NoProfile -ExecutionPolicy Bypass -File ${work()}\\job.ps1" /sc once /st 00:00 /ru ${runUser()} /it /f`;
  remote(`schtasks /delete /tn xmbjob /f >nul 2>&1 & ${create} >nul & schtasks /run /tn xmbjob`);
  const start = Date.now();
  while (Date.now() - start < timeoutMs) {
    await sleep(8000);
    const r = remote(`if exist "${o}\\done" (echo finished) else (echo waiting)`);
    if (r.out.includes('finished')) break;
  }
  const dest = join(outLocal, name);
  rmSync(dest, { recursive: true, force: true });
  mkdirSync(dest, { recursive: true });
  download(`${o}\\*`, dest, true);
  return dest;
}

async function push() {
  const stage = join(repo, 'out', 'htpc-pack');
  rmSync(stage, { recursive: true, force: true });
  const p = join(stage, 'p');
  mkdirSync(join(p, 'out'), { recursive: true });
  cpSync(join(repo, 'work'), join(p, 'work'), { recursive: true });
  for (const name of ['parity-references', 'native-reference']) {
    const src = join(repo, 'out', name);
    if (existsSync(src)) cpSync(src, join(p, 'out', name), { recursive: true, dereference: true });
  }
  const optional: [string, string][] = [
    [process.env.HTPC_FID_STEAM || 'C:/dev/out/fid-steam', 'fid-steam'],
  ];
  for (const [src, dst] of optional) if (existsSync(src)) cpSync(src, join(p, dst), { recursive: true });
  const bunExe = process.execPath;
  cpSync(bunExe, join(p, 'bun.exe'));
  const zip = join(stage, 'pack.zip');
  run(['powershell', '-NoProfile', '-Command', `Compress-Archive -Path '${p}\\*' -DestinationPath '${zip}' -Force`]);
  // Fixtures whose recipes name absolute dev-PC paths: decrypted VSH modules and the v2 media seeds.
  const extra = join(stage, 'q');
  mkdirSync(join(extra, 'xmb', 'fw493'), { recursive: true });
  mkdirSync(join(extra, 'out'), { recursive: true });
  const fw = process.env.HTPC_VSH_MODULES || 'C:/dev/xmb/fw493/vsh_module';
  const v2 = process.env.HTPC_V2_FIXTURES || 'C:/dev/out/v2';
  if (existsSync(fw)) cpSync(fw, join(extra, 'xmb', 'fw493', 'vsh_module'), { recursive: true });
  if (existsSync(v2)) cpSync(v2, join(extra, 'out', 'v2'), { recursive: true });
  const zip2 = join(stage, 'extra.zip');
  run(['powershell', '-NoProfile', '-Command', `Compress-Archive -Path '${extra}\\*' -DestinationPath '${zip2}' -Force`]);
  console.log('uploading...');
  upload(zip, 'C:/Users/Public/pack.zip');
  upload(zip2, 'C:/Users/Public/extra.zip');
  const ps = [
    `$w='${work()}'; if(Test-Path $w){Remove-Item $w -Recurse -Force}`,
    `Expand-Archive C:\\Users\\Public\\pack.zip $w`,
    `Expand-Archive C:\\Users\\Public\\extra.zip C:\\Users\\Public\\extra -Force`,
    `New-Item -ItemType Directory C:\\dev\\xmb,C:\\dev\\out -Force | Out-Null`,
    `if(Test-Path C:\\Users\\Public\\extra\\xmb\\fw493){Copy-Item C:\\Users\\Public\\extra\\xmb\\fw493 C:\\dev\\xmb\\ -Recurse -Force}`,
    `if(Test-Path C:\\Users\\Public\\extra\\out\\v2){Copy-Item C:\\Users\\Public\\extra\\out\\v2 C:\\dev\\out\\ -Recurse -Force}`,
    `if(-not (Test-Path C:\\dev\\xmb\\out)){New-Item -ItemType Directory C:\\dev\\xmb\\out | Out-Null}`,
    `if(-not (Test-Path C:\\dev\\xmb\\out\\native-reference)){cmd /c mklink /J C:\\dev\\xmb\\out\\native-reference "$w\\out\\native-reference" | Out-Null}`,
    `Remove-Item C:\\Users\\Public\\pack.zip,C:\\Users\\Public\\extra.zip,C:\\Users\\Public\\extra -Recurse -Force`,
    `"pushed: $((Get-ChildItem $w).Name -join ', ')"`,
  ].join('\n');
  const f = join(stage, 'push.ps1');
  writeFileSync(f, ps);
  upload(f, 'C:/Users/Public/push.ps1');
  console.log(remote('powershell -NoProfile -ExecutionPolicy Bypass -File C:\\Users\\Public\\push.ps1 & del C:\\Users\\Public\\push.ps1').out.trim());
  rmSync(stage, { recursive: true, force: true });
}

async function harness(name: string, script: string, args: string[], outName: string) {
  const arr = args.map(a => `'${a.replaceAll("'", "''")}'`).join(',');
  const body = [
    `Set-Location $w; $env:PARITY_DOWNSCALE_2X='1'`,
    `$a=@('${script}',${arr}${arr ? ',' : ''}'--exe',"$inst\\re-ps3-native.exe",'--flash',"$inst\\data\\dev_flash",'--steam-root',"$w\\fid-steam\\root")`,
    `if('${name}' -eq 'parity'){ $a += @('--out',"$o\\run") }`,
    `& "$w\\bun.exe" @a *> "$o\\output.txt"`,
    `"exit $LASTEXITCODE" | Out-File "$o\\exit.txt"`,
  ].join('\n');
  const dest = await inSession(outName, body);
  const out = join(dest, 'output.txt');
  if (existsSync(out)) {
    const raw = readFileSync(out);
    const text = raw[0] === 0xff && raw[1] === 0xfe ? new TextDecoder('utf-16le').decode(raw) : raw.toString('utf8');
    writeFileSync(join(dest, 'output.utf8.txt'), text);
    console.log(text.split('\n').filter(l => /^(states:|whole set|PASS:|FAIL:|parity scorecard|  Tier|captured|reference coverage)/.test(l)).join('\n'));
  }
  console.log(`results: ${dest}`);
}

const [cmd, ...rest] = process.argv.slice(2);
if (cmd === 'push') await push();
else if (cmd === 'parity') await harness('parity', 'work/parity.ts', ['--capture', '--score', '--background', 'day', ...rest], 'parity');
else if (cmd === 'layers') await harness('layers', 'work/ab-layers.ts', rest.length ? rest : ['--all'], 'layers');
else if (cmd === 'exec') {
  const file = rest[0]; if (!file || !existsSync(file)) { console.error('exec needs a .ps1 file'); process.exit(2); }
  const dest = await inSession(basename(file, '.ps1'), readFileSync(file, 'utf8'));
  console.log(`results: ${dest}`);
} else if (cmd === 'pull') {
  mkdirSync(outLocal, { recursive: true });
  const dest = rest[1] || outLocal;
  console.log(download(rest[0], dest, true).out || `pulled to ${dest}`);
} else if (cmd === 'clean') {
  const ps = `cmd /c rmdir C:\\dev\\xmb\\out\\native-reference 2>$null; foreach($p in 'C:\\dev\\xmb','C:\\dev\\out','${work()}','C:\\Users\\Public\\job.ps1'){ if(Test-Path $p){Remove-Item $p -Recurse -Force -EA 0} }; if((Test-Path C:\\dev) -and -not (Get-ChildItem C:\\dev -Force)){Remove-Item C:\\dev -Force}; schtasks /delete /tn xmbjob /f | Out-Null; 'cleaned'`;
  const f = join(repo, 'out', 'htpc-clean.ps1'); mkdirSync(join(repo, 'out'), { recursive: true }); writeFileSync(f, ps);
  upload(f, 'C:/Users/Public/clean.ps1');
  console.log(remote('powershell -NoProfile -ExecutionPolicy Bypass -File C:\\Users\\Public\\clean.ps1 & del C:\\Users\\Public\\clean.ps1').out.trim());
  rmSync(f, { force: true });
} else {
  console.error('usage: bun work/htpc-remote.ts push | parity [args] | layers [args] | exec <file.ps1> | pull <remote> [local] | clean');
  process.exit(2);
}

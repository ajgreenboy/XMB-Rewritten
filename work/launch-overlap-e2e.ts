// Overlapped Steam launch end to end (native-xmb/audit/GAME-LAUNCH-OVERLAP.md), without Steam. The XMB launches a stand-in through
// the fake Steam seam (XMB_STEAM_FAKE) with the real game boot playing; the stand-ins record, on the XMB's clock (ms since the Unix
// epoch), when they started, when their window showed, and what was on top over the centre of the monitor (the click-through launch
// cover counts). The oracles are the XMB's "launch-timing:" / "launch-cover:" / "gameboot:" / "steam-stall:" lines and those logs.
// Takes the XMB's monitor for about 20 s per case: hold the gate lock (mkdir C:\dev\out\gate.lock) while it runs.
//
//   bun work/launch-overlap-e2e.ts --exe <re-ps3-native.exe> --fade-standin <xmb-launch-fade-standin.exe> --stall-standin <xmb-steam-stall-standin.exe>
//       [--out C:/dev/out/launch-overlap-e2e] [--cases late,early,repeat,after,stall,activate]
import { copyFileSync, existsSync, mkdirSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { spawn, spawnSync } from "node:child_process";
import { join } from "node:path";

const args = process.argv.slice(2);
const opt = (name: string, dflt = "") => { const i = args.indexOf(`--${name}`); return i >= 0 && args[i + 1] ? args[i + 1] : dflt; };
const exe = opt("exe"), fadeStandin = opt("fade-standin"), stallStandin = opt("stall-standin");
const out = opt("out", "C:/dev/out/launch-overlap-e2e");
const flash = opt("flash", "C:/dev/rpcs3/bin/dev_flash");
const cases = opt("cases", "late,early,repeat,after,stall,activate").split(",");
for (const [what, f] of [["--exe", exe], ["--fade-standin", fadeStandin], ["--stall-standin", stallStandin]]) if (!f || !existsSync(f)) { console.error(`pass ${what} <existing file>`); process.exit(2); }

const problems: string[] = [];
const expect = (ok: boolean, what: string, detail = "") => { console.log(`${ok ? "ok  " : "FAIL"} ${what}${detail ? "  " + detail : ""}`); if (!ok) problems.push(what); };
const put = (path: string, content: string) => { mkdirSync(join(path, ".."), { recursive: true }); writeFileSync(path, content); };
const fwd = (s: string) => s.split("\\").join("/");

const APP_ID = "424243", STEAM_EXE = "overlap-steam.exe", GAME_EXE = "overlap-game.exe";
const COVER = "XMB launch cover";
rmSync(out, { recursive: true, force: true });
mkdirSync(out, { recursive: true });

function fixture(name: string, gameSource: string) {
  const root = join(out, name, "steam"), data = join(out, name, "data");
  mkdirSync(data, { recursive: true });
  put(join(root, "steam.exe"), "stand-in\n");   // never run: XMB_STEAM_FAKE=1 replaces it
  put(join(root, "steamapps", `appmanifest_${APP_ID}.acf`),
    `"AppState"\n{\n\t"appid"\t\t"${APP_ID}"\n\t"Universe"\t\t"1"\n\t"name"\t\t"Overlap Stand-in"\n\t"StateFlags"\t\t"4"\n\t"installdir"\t\t"OverlapGame"\n\t"SizeOnDisk"\t\t"1000"\n}\n`);
  const install = join(root, "steamapps", "common", "OverlapGame");
  mkdirSync(install, { recursive: true });
  copyFileSync(stallStandin, join(install, STEAM_EXE));
  copyFileSync(gameSource, join(install, GAME_EXE));
  return { root, data, install };
}

type Probe = { at: number; top: string; pixel: number[]; fg: number };
function standinLog(text: string) {
  const num = (re: RegExp) => { const m = re.exec(text); return m ? Number(m[1]) : NaN; };
  const probes: Probe[] = [...text.matchAll(/probe at=(\d+) top="([^"]*)" toppid=\d+ pixel=(-?\d+),(-?\d+),(-?\d+) foreground=(\d)/g)]
    .map((m) => ({ at: Number(m[1]), top: m[2], pixel: [Number(m[3]), Number(m[4]), Number(m[5])], fg: Number(m[6]) }));
  const started = [...text.matchAll(/started pid=\d+ at=(\d+)/g)].map((m) => Number(m[1]));
  return { probes, started, shown: num(/shown at=(\d+)/), pids: [...text.matchAll(/started pid=(\d+)/g)].map((m) => m[1]) };
}

async function run(tag: string, o: { gameSource?: string; fakeExe: string; fakeArgs: (install: string, log: string) => string; script: string[]; env?: Record<string, string> }) {
  const { root, data, install } = fixture(tag, o.gameSource ?? fadeStandin);
  const slog = join(out, `${tag}-standin.log`), xlog = join(out, `${tag}-xmb.log`);
  const argv = ["--dev-flash", flash, "--data-dir", data, "--no-intro", "--steam-root", root, "--script", o.script.join(",")];
  const childEnv: Record<string, string | undefined> = {
    ...process.env,
    XMB_SINGLE_INSTANCE: "0", XMB_STEAM_ROOT: root, XMB_STEAM_REGISTRY: "0", XMB_STEAM_HIDE: "0", XMB_STEAM_ARTWORK: "0",
    XMB_STEAM_FAKE: "1", XMB_STEAM_FAKE_EXE: o.fakeExe, XMB_STEAM_FAKE_ARGS: o.fakeArgs(fwd(install), fwd(slog)),
    XMB_STEAM_STALL_FAKE_STEAM: STEAM_EXE, XMB_STEAM_STALL_MS: "3000",
    XMB_NO_SETUP_ROWS: "1", XMB_NO_GAMEBOOT: "0", XMB_LAUNCH_COVER: "1", STEAM_WEB_API_KEY: "", XMB_LOG: xlog, ...(o.env ?? {}),
  };
  delete childEnv.QT_QPA_PLATFORM; delete childEnv.QT_PLUGIN_PATH;
  const proc = spawn(exe, argv, { env: childEnv as NodeJS.ProcessEnv, stdio: "ignore" });
  const killer = setTimeout(() => proc.kill(), 90000);
  await new Promise<number>((res) => proc.on("exit", (c) => res(c ?? -1)));
  clearTimeout(killer);
  const sl = existsSync(slog) ? readFileSync(slog, "utf8") : "";
  const s = standinLog(sl);
  for (const pid of s.pids) spawnSync("taskkill", ["/PID", pid, "/F"], { stdio: "ignore" });   // only processes this case started
  const log = existsSync(xlog) ? readFileSync(xlog, "utf8") : "";
  writeFileSync(join(out, `${tag}-lines.log`), (log.match(/[^\n]*(launch-timing|launch-cover|gameboot|steam-stall|launch: )[^\n]*/g) || []).join("\n") + "\n");
  const at = (re: RegExp) => { const m = re.exec(log); return m ? Number(m[1]) : NaN; };
  // The last (most complete) launch-timing line; offsets are ms from the press, `pressAt` is its epoch.
  const lines = [...log.matchAll(/launch-timing: mode=(\S+) press=(\S+) launchCommand=(\S+) animationEnd=(\S+) coverOpaque=(\S+) windowSeen=(\S+) launchLeadMs=(\d+) at=(\d+)/g)];
  const first = lines[0], last = lines[lines.length - 1];
  const n = (v: string | undefined) => (v === undefined || v === "-" ? NaN : Number(v));
  const pressAt = first ? Number(first[8]) - n(first[2]) : NaN;
  const t = { mode: last?.[1] ?? "", press: n(last?.[2]), cmd: n(last?.[3]), animEnd: n(last?.[4]), opaque: n(last?.[5]), window: n(last?.[6]), lead: n(last?.[7]), pressAt, lines: lines.length };
  const count = (re: RegExp) => (log.match(re) || []).length;
  return { log, s, at, t, count, text: log };
}
const COVER_BEGIN = (log: string) => (/launch-cover: begin [^\n]*/.exec(log) || [""])[0];
const fadeArgs = (showAfter: number) => (install: string, slog: string) => `--show-after-ms ${showAfter} --windowed 1280x720 --max-seconds 25 --log ${slog}`;
const enter = ["ENTER"];

if (cases.includes("late")) {
  // The title's window shows 4.5 s after it starts: well after the 2.8 s animation. The command must precede the animation's end,
  // the cover must be opaque before the window shows.
  const r = await run("late", { fakeExe: GAME_EXE, fakeArgs: fadeArgs(4500), script: ["full", "pause=5000", ...enter, "pause=12000", "quit"] });
  console.log("-- overlap, late window");
  const { t, s } = r;
  expect(t.mode === "overlap", "the order is overlap", t.mode);
  expect(t.cmd >= 0 && t.cmd < 1000, "the launch command ran at the press", `${t.cmd} ms after the press`);
  expect(t.animEnd >= 2700 && t.animEnd <= 3300, "the animation ended at ~2.8 s", `${t.animEnd} ms`);
  expect(t.cmd < t.animEnd && t.lead >= 1800, "the launch command precedes the animation end", `lead ${t.lead} ms`);
  expect(r.count(/launch: steam /g) === 1 && s.started.length === 1, "exactly one launch", `launch lines ${r.count(/launch: steam /g)}, stand-in starts ${s.started.length}`);
  expect(s.started[0] < t.pressAt + t.animEnd, "the stand-in process started before the animation ended", `${t.pressAt + t.animEnd - s.started[0]} ms before`);
  expect(/armed=1/.test(COVER_BEGIN(r.log)), "the cover was armed at the launch", COVER_BEGIN(r.log).slice(0, 120));
  expect(!Number.isNaN(t.opaque) && t.opaque >= t.animEnd - 20 && t.opaque <= t.animEnd + 400, "the cover went opaque with the animation end", `${t.opaque} vs ${t.animEnd}`);
  expect(s.shown > t.pressAt + t.opaque, "... before the stand-in's window showed", `${s.shown - (t.pressAt + t.opaque)} ms before`);
  const after = s.probes.filter((p) => p.at > t.pressAt + t.opaque + 150 && p.at < s.shown + 400);
  expect(after.length > 5 && after.every((p) => p.top === COVER), "the cover is on top from opaque through the window's first moments", [...new Set(after.map((p) => p.top))].join("|"));
  expect(!Number.isNaN(t.window), "the title window was seen by the cover (windowSeen timing)", `${t.window} ms`);
  expect(/launch-cover: fade-out reason=window-stable/.test(r.log), "the cover faded off when the window settled");
}
if (cases.includes("early")) {
  // The window shows 1.0 s after the start, during the animation: the armed cover reveals itself when it sees it.
  const r = await run("early", { fakeExe: GAME_EXE, fakeArgs: fadeArgs(1000), script: ["full", "pause=5000", ...enter, "pause=12000", "quit"] });
  console.log("-- overlap, window during the animation");
  const { t, s } = r;
  expect(/launch-cover: opaque=1 \(a title window showed before the animation ended\)/.test(r.log), "an early window reveals the armed cover");
  expect(t.opaque < t.animEnd, "the cover was opaque before the animation ended", `${t.opaque} < ${t.animEnd}`);
  const lag = t.pressAt + t.opaque - s.shown;
  expect(lag <= 250, "the cover was opaque within ~250 ms of that window showing (50 ms sampling + two compositor frames)", `${lag} ms`);
  const held = s.probes.filter((p) => p.at > s.shown + 300 && p.at < s.shown + 1500);
  expect(held.length > 5 && held.every((p) => p.top === COVER), "from then on the cover is on top", [...new Set(held.map((p) => p.top))].join("|"));
  expect(r.count(/launch: steam /g) === 1 && s.started.length === 1, "exactly one launch");
}
if (cases.includes("repeat")) {
  // Open three times inside 300 ms (a held Enter repeats), then a press at ~1.1 s: it skips the animation; nothing launches twice.
  const r = await run("repeat", { fakeExe: GAME_EXE, fakeArgs: fadeArgs(4500), script: ["full", "pause=5000", "ENTER", "pause=100", "ENTER", "pause=100", "ENTER", "pause=900", "ENTER", "pause=12000", "quit"] });
  console.log("-- overlap, repeated Open and a skip");
  const { t, s } = r;
  expect(r.count(/launch: steam /g) === 1 && s.started.length === 1, "exactly one launch for four presses", `launch lines ${r.count(/launch: steam /g)}, stand-in starts ${s.started.length}`);
  expect(r.count(/gameboot: anim_gameboot started/g) === 1, "one animation", `${r.count(/gameboot: anim_gameboot started/g)}`);
  expect(/gameboot: skipped at [0-9.]+ s; the title was launched at the start/.test(r.log), "the press after 0.4 s skipped the animation without launching");
  expect(t.animEnd >= 400 && t.animEnd < 2000, "the animation ended early (skip)", `${t.animEnd} ms`);
  expect(t.cmd < t.animEnd, "the command still preceded the end", `${t.cmd} < ${t.animEnd}`);
  expect(!Number.isNaN(t.opaque) && t.opaque >= t.animEnd - 20 && t.opaque <= t.animEnd + 400, "the cover went opaque at the skip", `${t.opaque} vs ${t.animEnd}`);
  void s;
}
if (cases.includes("after")) {
  // XMB_LAUNCH_AFTER_BOOT_ANIM=1: the old sequential order.
  const r = await run("after", { fakeExe: GAME_EXE, fakeArgs: fadeArgs(1500), script: ["full", "pause=5000", ...enter, "pause=12000", "quit"], env: { XMB_LAUNCH_AFTER_BOOT_ANIM: "1" } });
  console.log("-- XMB_LAUNCH_AFTER_BOOT_ANIM=1");
  const { t, s } = r;
  expect(t.mode === "after-animation", "the order is after-animation", t.mode);
  expect(t.cmd >= t.animEnd, "the launch command follows the animation end", `${t.cmd} >= ${t.animEnd}`);
  expect(t.opaque <= t.cmd, "the cover was opaque first", `${t.opaque} <= ${t.cmd}`);
  expect(t.lead === 0, "no lead", `${t.lead}`);
  expect(/alreadyBlack=1/.test(COVER_BEGIN(r.log)) && /armed=0/.test(COVER_BEGIN(r.log)), "the cover came up black and not armed (the old path)", COVER_BEGIN(r.log).slice(0, 120));
  expect(s.started.length === 1 && s.started[0] >= t.pressAt + t.animEnd, "the stand-in started only after the animation", `${s.started[0] - (t.pressAt + t.animEnd)} ms after`);
  expect(r.count(/launch: steam /g) === 1, "exactly one launch");
}
if (cases.includes("stall")) {
  // Steam's dialog comes up and waits; the stall timer runs from the launch command (3 s), not from the animation end.
  const r = await run("stall", {
    gameSource: stallStandin, fakeExe: STEAM_EXE,
    fakeArgs: (install, slog) => `--title Steam-CloudSync --probe --close-after-ms 10000 --max-seconds 40 --then-run ${install}/${GAME_EXE} --log ${slog}`,
    script: ["full", "pause=5000", ...enter, "pause=24000", "quit"],
  });
  console.log("-- overlap, Steam stalls on a dialog");
  const { t } = r;
  const sent = r.at(/steam-stall: command sent [^\n]* at=(\d+)/), stalledAt = r.at(/steam-stall: stall detected [^\n]* at=(\d+)/);
  expect(t.mode === "overlap", "the order is overlap", t.mode);
  expect(!Number.isNaN(sent) && sent < t.pressAt + t.animEnd, "the Steam command was sent before the animation ended", `${t.pressAt + t.animEnd - sent} ms before`);
  expect(stalledAt - sent >= 2900 && stalledAt - sent < 6000, "the stall was detected ~3 s after the command (measured from the command)", `${stalledAt - sent} ms`);
  expect(/launch-cover: dismissed \(Steam is waiting for a response\)/.test(r.log), "the cover is dropped for Steam's dialog");
  expect(/steam-stall: Steam window raised count=[1-9]\d* foreground=1/.test(r.log), "Steam's window is raised with the foreground");
  expect(/steam-stall: released/.test(r.log), "the XMB is released afterwards");
  expect(/steam-stall: game process seen after=\d+ ms/.test(r.log), "the game process is seen");
  expect(r.count(/launch: steam /g) === 1, "exactly one launch");
}

if (cases.includes("activate")) {
  // The title window is created WITHOUT activation and never asks for the foreground (a game that starts unfocused); the XMB (or
  // whatever holds the foreground) must hand it the foreground, and say so in the log.
  const r = await run("activate", { fakeExe: GAME_EXE, fakeArgs: (install, slog) => `--show-after-ms 3500 --no-focus --windowed 1280x720 --max-seconds 25 --log ${slog}`,
    script: ["full", "pause=5000", ...enter, "pause=14000", "quit"] });
  console.log("-- activate the game window");
  const { s } = r;
  const attempts = [...r.log.matchAll(/launch-timing: activate game window attempt=(\d+) hwnd=0x[0-9a-f]+ pid=(\d+) foregroundBefore=(\d+) "([^"]*)" foregroundAfter=(\d+) "([^"]*)" ok=(\d) at=(\d+)/g)];
  expect(attempts.length >= 1, "the activation is logged with the foreground before and after", attempts[0] ? `before ${attempts[0][3]} "${attempts[0][4]}" after ${attempts[0][5]} "${attempts[0][6]}" ok=${attempts[0][7]}` : "no attempt line");
  expect(attempts.length >= 1 && attempts[0][3] !== attempts[0][2], "the game did not hold the foreground before the first attempt");
  expect(attempts.some((m) => m[7] === "1"), "an attempt succeeded", `${attempts.length} attempt(s)`);
  expect(/launch-timing: activate game window done \(the game window holds the foreground\)/.test(r.log), "the retries stop once the game holds the foreground");
  const fgAt = s.probes.find((p) => p.fg === 1 && p.at > s.shown)?.at ?? NaN;
  expect(!Number.isNaN(fgAt), "the stand-in window became the foreground window", `${fgAt - s.shown} ms after it showed`);
  const lastProbes = s.probes.slice(-20);
  expect(lastProbes.length > 5 && lastProbes.every((p) => p.fg === 1), "... and kept it");
  expect(r.count(/launch: steam /g) === 1, "exactly one launch");
}

console.log(problems.length ? `\n${problems.length} FAILED` : "\nall passed");
process.exit(problems.length ? 1 : 0);

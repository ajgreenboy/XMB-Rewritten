// Steam launch stall end to end (native-xmb/audit/STEAM-LAUNCH-STALL.md), without Steam. The XMB launches a stand-in through the
// fake Steam seam; a second stand-in plays Steam's client: it puts up a dialog-like window of ANOTHER process and waits, the
// way Steam waits on its Cloud dialog. The XMB's black launch cover and fullscreen window cover it; the stall handling must drop
// the cover, bring that window forward, and give the XMB its place back once the dialog is answered. The stand-in records
// (every 100 ms, on the same clock as the XMB's "steam-stall:" lines) what is on top over the centre of the monitor.
// Takes the XMB's monitor for about 30 s per case: hold the gate lock (mkdir C:\dev\out\gate.lock) while it runs.
//
//   bun work/steam-stall-e2e.ts --exe <re-ps3-native.exe> --standin <xmb-steam-stall-standin.exe> [--out C:/dev/out/steam-stall-e2e]
//       [--cases stall,normal,nowindow]
import { copyFileSync, existsSync, mkdirSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { spawn, spawnSync } from "node:child_process";
import { join } from "node:path";

const args = process.argv.slice(2);
const opt = (name: string, dflt = "") => { const i = args.indexOf(`--${name}`); return i >= 0 && args[i + 1] ? args[i + 1] : dflt; };
const exe = opt("exe"), standin = opt("standin");
const out = opt("out", "C:/dev/out/steam-stall-e2e");
const flash = opt("flash", "C:/dev/rpcs3/bin/dev_flash");
const cases = opt("cases", "stall,normal,nowindow").split(",");
if (!exe || !existsSync(exe)) { console.error("pass --exe <re-ps3-native.exe>"); process.exit(2); }
if (!standin || !existsSync(standin)) { console.error("pass --standin <xmb-steam-stall-standin.exe>"); process.exit(2); }

const problems: string[] = [];
const expect = (ok: boolean, what: string, detail = "") => { console.log(`${ok ? "ok  " : "FAIL"} ${what}${detail ? "  " + detail : ""}`); if (!ok) problems.push(what); };
const put = (path: string, content: string) => { mkdirSync(join(path, ".."), { recursive: true }); writeFileSync(path, content); };

const APP_ID = "424243";
const STEAM_EXE = "stall-steam.exe", GAME_EXE = "stall-game.exe";   // unique image names
rmSync(out, { recursive: true, force: true });
mkdirSync(out, { recursive: true });

function fixture(name: string) {
  const root = join(out, name, "steam"), data = join(out, name, "data");
  mkdirSync(data, { recursive: true });
  put(join(root, "steam.exe"), "stand-in\n");   // never run: XMB_STEAM_FAKE=1 replaces it
  put(join(root, "steamapps", `appmanifest_${APP_ID}.acf`),
    `"AppState"\n{\n\t"appid"\t\t"${APP_ID}"\n\t"Universe"\t\t"1"\n\t"name"\t\t"Stall Stand-in"\n\t"StateFlags"\t\t"4"\n\t"installdir"\t\t"StallGame"\n\t"SizeOnDisk"\t\t"1000"\n}\n`);
  const install = join(root, "steamapps", "common", "StallGame");
  mkdirSync(install, { recursive: true });
  copyFileSync(standin, join(install, STEAM_EXE));
  copyFileSync(standin, join(install, GAME_EXE));
  return { root, data, install };
}

async function run(tag: string, fakeExe: string, fakeArgs: (install: string, log: string) => string, env: Record<string, string> = {}) {
  const { root, data, install } = fixture(tag);
  const slog = join(out, `${tag}-standin.log`), xlog = join(out, `${tag}-xmb.log`);
  const argv = ["--dev-flash", flash, "--data-dir", data, "--no-intro", "--steam-root", root, "--script", ["full", "pause=5000", "ENTER", "pause=24000", "quit"].join(",")];
  const childEnv: Record<string, string | undefined> = {
    ...process.env,
    XMB_SINGLE_INSTANCE: "0", XMB_STEAM_ROOT: root, XMB_STEAM_REGISTRY: "0", XMB_STEAM_HIDE: "0", XMB_STEAM_ARTWORK: "0",
    XMB_STEAM_FAKE: "1", XMB_STEAM_FAKE_EXE: fakeExe, XMB_STEAM_FAKE_ARGS: fakeArgs(install.split("\\").join("/"), slog.split("\\").join("/")),
    XMB_STEAM_STALL_FAKE_STEAM: STEAM_EXE, XMB_STEAM_STALL_MS: "3000",
    XMB_NO_SETUP_ROWS: "1", XMB_NO_GAMEBOOT: "1", XMB_LAUNCH_COVER: "1", STEAM_WEB_API_KEY: "", XMB_LOG: xlog, ...env,
  };
  delete childEnv.QT_QPA_PLATFORM; delete childEnv.QT_PLUGIN_PATH;
  const proc = spawn(exe, argv, { env: childEnv as NodeJS.ProcessEnv, stdio: "ignore" });
  const killer = setTimeout(() => proc.kill(), 90000);
  await new Promise<number>((res) => proc.on("exit", (c) => res(c ?? -1)));
  clearTimeout(killer);
  for (const n of [STEAM_EXE, GAME_EXE]) spawnSync("taskkill", ["/IM", n, "/F"], { stdio: "ignore" });
  const log = existsSync(xlog) ? readFileSync(xlog, "utf8") : "";
  const sl = existsSync(slog) ? readFileSync(slog, "utf8") : "";
  const at = (re: RegExp) => { const m = re.exec(log); return m ? Number(m[1]) : NaN; };
  const probes = [...sl.matchAll(/probe at=(\d+) top="([^"]*)" me=(\d) foreground=(\d)/g)].map((m) => ({ at: Number(m[1]), top: m[2], me: m[3] === "1", fg: m[4] === "1" }));
  writeFileSync(join(out, `${tag}-stall.log`), (log.match(/[^\n]*(steam-stall|launch-cover|launch: steam)[^\n]*/g) || []).join("\n") + "\n");
  return { log, sl, at, probes };
}

if (cases.includes("stall")) {
  // Steam's dialog comes up and waits 10 s for the owner (here: closes itself), then the title starts.
  const r = await run("stall", STEAM_EXE, (install, slog) => `--title Steam-CloudSync --probe --close-after-ms 10000 --max-seconds 40 --then-run ${install}/${GAME_EXE} --log ${slog}`);
  console.log("-- stall");
  expect(/steam-stall: command sent app=424243 stallAfterMs=3000/.test(r.log), "the launch is logged with the stall threshold");
  const stalledAt = r.at(/steam-stall: stall detected [^\n]* at=(\d+)/);
  expect(!Number.isNaN(stalledAt), "a stall is detected when Steam does not start the title");
  const sent = r.at(/steam-stall: command sent [^\n]* at=(\d+)/);
  expect(stalledAt - sent >= 2900 && stalledAt - sent < 6000, "... about the threshold after the command", `${stalledAt - sent} ms`);
  expect(/launch-cover: dismissed \(Steam is waiting for a response\)/.test(r.log), "the black launch cover is dropped");
  const raisedAt = r.at(/steam-stall: Steam window raised count=[1-9]\d* foreground=1 [^\n]* at=(\d+)/);
  expect(!Number.isNaN(raisedAt), "Steam's window (another process) is found and raised with the foreground");
  const before = r.probes.filter((p) => p.at > sent + 500 && p.at < stalledAt - 100);
  expect(before.length > 3 && before.every((p) => !p.me), "before the stall the dialog is covered", [...new Set(before.map((p) => p.top))].join("|"));
  const held = r.probes.filter((p) => p.at > raisedAt + 400 && p.at < raisedAt + 4000);
  expect(held.length > 10 && held.every((p) => p.me && p.fg), "after the raise the dialog is on top and holds the foreground", `${held.filter((p) => p.me).length}/${held.length}`);
  expect(/steam-stall: released \(Steam's window was answered or closed\)/.test(r.log) || /steam-stall: released \(the title started\)/.test(r.log), "the XMB is released when the dialog is answered");
  expect(/steam-stall: game process seen after=\d+ ms/.test(r.log), "the title's own process is seen afterwards (timing line)");
  expect(/steam-stall: Steam registry app id seen|steam-stall: game process seen/.test(r.log) && /steam-stall: stall detected[\s\S]*steam-stall: game process seen/.test(r.log), "the timing lines come in order");
}
if (cases.includes("normal")) {
  // The title starts at once: nothing may fire.
  const r = await run("normal", GAME_EXE, (_i, slog) => `--title Stall-Game --max-seconds 12 --log ${slog}`);
  console.log("-- normal start");
  expect(/steam-stall: command sent/.test(r.log), "the launch is logged");
  expect(/steam-stall: game process seen after=\d+ ms/.test(r.log), "the game process is seen");
  expect(!/steam-stall: stall detected/.test(r.log) && !/launch-cover: dismissed/.test(r.log) && !/steam-stall: Steam window raised/.test(r.log), "no stall, no dismissed cover, no raise");
}
if (cases.includes("nowindow")) {
  // Steam's client is alive but has no window to bring forward: the cover is dropped and the owner is told.
  const r = await run("nowindow", STEAM_EXE, (_i, slog) => `--no-dialog --max-seconds 30 --log ${slog}`);
  console.log("-- no Steam window");
  expect(/steam-stall: stall detected/.test(r.log), "the stall is detected");
  expect(/steam-stall: no Steam window found to bring forward/.test(r.log), "the owner is told when no Steam window can be found");
  expect(!/steam-stall: Steam window raised/.test(r.log), "nothing is raised");
}

console.log(problems.length ? `\n${problems.length} FAILED` : "\nall passed");
process.exit(problems.length ? 1 : 0);

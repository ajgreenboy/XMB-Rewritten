// steam-fixture.ts - a fixed, synthetic Steam installation for the render gate's Game-column states.
// Without it a state that does not name its own XMB_STEAM_ROOT reads this PC's real Steam library (installed rows,
// collections, the signed-in account), so the frame drifts whenever a game is installed, removed or recategorised.
// Everything is generated into the capture's own directory, byte for byte the same every time, so no binary fixture is
// committed and nothing of the host's Steam is read (the app is given the directory through XMB_STEAM_ROOT, which also
// keeps it off the real registry and the user's own userdata folder).
//
// Shape (the same one native-xmb/tests/steam_owned_tests.cpp writes):
//   config/loginusers.vdf                                       one account, SteamID64 = 76561197960265728 + ACCOUNT_ID
//   steamapps/appmanifest_<id>.acf + steamapps/common/<dir>/    the installed titles (StateFlags 4)
//   userdata/<ACCOUNT_ID>/config/cloudstorage/cloud-storage-namespace-1.json   the collections, including Steam's Hidden one
// The installed appids are a subset of the owned-games fixture the Game-root states already use
// (XMB_STEAM_OWNED_FILE), so "Not Installed" is that list minus these rows.
import { mkdirSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';

const ACCOUNT_ID = 1000;
const STEAM_ID64 = String(76561197960265728n + BigInt(ACCOUNT_ID));

export const SYNTHETIC_STEAM_INSTALLED = [
  { appid: 206610, name: '3SwitcheD', dir: '3SwitcheD' },
  { appid: 226840, name: 'Age of Wonders III', dir: 'Age of Wonders III' },
  { appid: 251570, name: '7 Days to Die', dir: '7 Days to Die' },
  { appid: 1172470, name: 'Apex Legends', dir: 'Apex Legends' },
];

// Collections as the client's cloud-storage file carries them: [key, { key, value: <JSON string>, is_deleted }].
export const SYNTHETIC_STEAM_COLLECTIONS = [
  { id: 'gate-favorites', name: 'Favorites', added: [206610, 251570] },
  { id: 'gate-couch', name: 'Couch', added: [226840, 1172470, 251570] },
  { id: 'gate-puzzle', name: 'Puzzle', added: [278360] },
  // Steam's own Hidden collection (cloud-storage key `user-collections.hidden`, so id `hidden`, which is what
  // steamIsHiddenCollection reads): one installed game (also in Favorites and Couch, so both lose it) and one owned game that is
  // not installed. They stay out of the Game column, All Titles, Not Installed and the other folders; only the Hidden folder lists
  // them. Both ids are in the owned-games fixture, so the gate's hidden-count arithmetic runs with hiddenOwned 2, hiddenInstalled 1.
  { id: 'hidden', name: 'Hidden', added: [251570, 427410] },
];

export function writeSyntheticSteamRoot(root: string): string {
  mkdirSync(join(root, 'config'), { recursive: true });
  writeFileSync(join(root, 'config', 'loginusers.vdf'),
    `"users"\n{\n\t"${STEAM_ID64}"\n\t{\n\t\t"AccountName"\t\t"gate_fixture"\n\t\t"PersonaName"\t\t"Gate Fixture"\n`
    + `\t\t"RememberPassword"\t\t"1"\n\t\t"MostRecent"\t\t"1"\n\t\t"timestamp"\t\t"1790000000"\n\t}\n}\n`);
  const apps = join(root, 'steamapps');
  mkdirSync(join(apps, 'common'), { recursive: true });
  for (const g of SYNTHETIC_STEAM_INSTALLED) {
    mkdirSync(join(apps, 'common', g.dir), { recursive: true });
    writeFileSync(join(apps, 'common', g.dir, 'game.bin'), 'x');
    writeFileSync(join(apps, `appmanifest_${g.appid}.acf`),
      `"AppState"\n{\n\t"appid"\t\t"${g.appid}"\n\t"name"\t\t"${g.name}"\n\t"StateFlags"\t\t"4"\n\t"installdir"\t\t"${g.dir}"\n`
      + `\t"SizeOnDisk"\t\t"1073741824"\n\t"LastUpdated"\t\t"1790000000"\n\t"buildid"\t\t"1"\n}\n`);
  }
  const cloud = join(root, 'userdata', String(ACCOUNT_ID), 'config', 'cloudstorage');
  mkdirSync(cloud, { recursive: true });
  const entries = SYNTHETIC_STEAM_COLLECTIONS.map(c => [`user-collections.${c.id}`, {
    key: `user-collections.${c.id}`,
    timestamp: 1790000000,
    value: JSON.stringify({ id: c.id, name: c.name, added: c.added, removed: [] }),
    is_deleted: false,
  }]);
  writeFileSync(join(cloud, 'cloud-storage-namespace-1.json'), JSON.stringify(entries));
  return root;
}

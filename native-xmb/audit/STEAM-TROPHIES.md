# Steam achievements as trophies, 2026-11-30

PSN > Trophy Collection used to list only RPCS3 trophy sets (`dev_hdd0/home/*/trophy`). It now also lists the
signed-in Steam account's games, merged with the RPCS3 sets by latest unlock. No Web API key is needed and no
account data leaves the PC.

## Data

All read-only, from the local Steam installation (`steam_achievements.cpp`):

| file | holds |
|---|---|
| `appcache/stats/UserGameStatsSchema_<appid>.bin` | game name; every achievement: API name, localized name and description, hidden flag, icon file names |
| `appcache/stats/UserGameStats_<accountid>_<appid>.bin` | per stat: `data` (unlock bit field) and `AchievementTimes` (unlock time per bit) |
| `userdata/<accountid>/config/librarycache/<appid>.json` | fallback global percentages (`flAchieved`) for the achievements Steam's library page previews |

Both `.bin` files are Valve binary KeyValues. The library cache alone is not enough: it lists the earned/total
counts but only about a dozen of the locked achievements (on the test PC 32 of 35 games with progress were
incomplete there).

A game is listed when the account has a stats file and the schema has at least one achievement. Another account's
stats files on the same PC are never read.

## Grades (owner's decision, 2026-11-30)

Steam has no grades, so they come from the share of all Steam players who earned the achievement:

| global unlock rate | grade |
|---|---|
| under 5% | Gold |
| 5% to under 20% | Silver |
| 20% and over, or unknown | Bronze |

A Platinum is added, listed first, only when every achievement in the game is earned. Its unlock time is the latest
unlock. The completion percentage uses the PS3 point weights already used for RPCS3 sets (Bronze 15, Silver 30,
Gold 90, Platinum 0).

## Network

`steam_achievement_fetch.cpp` asks two public, keyless Valve endpoints by app id alone:

- `ISteamUserStats/GetGlobalAchievementPercentagesForApp/v2/?gameid=<appid>`, cached as
  `<data>/cache/steam/achievements/<appid>.json` and refreshed after 7 days;
- achievement icons from `shared.steamstatic.com/community_assets/images/apps/<appid>/<file>`, cached beside it.

Opening Trophy Collection queues the percentages for every listed game; opening a game queues its percentages and
icons (locked ones grey, hidden locked ones not at all). When they land the open page is rebuilt in place with the
selection kept. `XMB_STEAM_ACHIEVEMENT_FETCH=0` turns the network use off; `XMB_STEAM_ACHIEVEMENTS=0` or
`XMB_STEAM_ACTIVITY=0` turns the whole feature off (captures set the latter).

## Unlock notifications

Every 20 s the shell lists the account's stats files (names and times only). A changed file is re-read on a worker
and each newly earned achievement raises the firmware's trophy notification with its grade's texture and
`snd_trophy`, plus a Platinum when it completes the game. The first pass for an account only records the baseline.
A burst shows at most five. The existing Trophy Notifications setting still suppresses them.

Steam writes the stats file when the game syncs its stats, which is usually at the unlock but can be later, so the
pop-up can trail the in-game unlock by up to the sync delay plus 20 s.

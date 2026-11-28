#pragma once

// The ordering rule behind the Sort panel's seven modes for Steam game rows (Shell::sortGameEntries), pulled out so it can
// be tested without a Shell. Pure: it compares two precomputed keys and knows nothing about rows, Steam files or the GUI.

#include <QString>
#include <QtGlobal>

namespace xmb {

// What one row is ordered by. A metric of 0 or less means "unknown" (never played, no manifest, not a Steam title) and
// sorts after every known value in the metric modes, whichever direction the mode runs.
struct SteamSortKey {
    QString title;
    qint64 lastUpdated = 0;       // the installed manifest's LastUpdated
    qint64 lastPlayed = 0;        // Steam's play record
    qint64 playtimeMinutes = 0;   // the larger of the play record and the owned list
    qint64 sizeOnDisk = 0;        // the installed manifest's SizeOnDisk
};

// mode: 0 = created asc (lastUpdated asc), 1 = created desc (lastUpdated desc), 2 = updated asc (lastPlayed asc),
//       3 = updated desc (lastPlayed desc), 4 = playtime desc, 5 = size on disk desc, 6 = title A-Z.
// Any other mode orders by title only. Equal metrics fall back to the title, locale-aware, so the order is total.
bool steamSortLess(int mode, const SteamSortKey& a, const SteamSortKey& b);

} // namespace xmb

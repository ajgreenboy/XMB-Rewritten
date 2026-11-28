#include "steam_sort.h"

namespace xmb {
namespace {

qint64 metric(int mode, const SteamSortKey& key) {
    switch (mode) {
    case 0:
    case 1: return key.lastUpdated;
    case 2:
    case 3: return key.lastPlayed;
    case 4: return key.playtimeMinutes;
    case 5: return key.sizeOnDisk;
    default: return 0;
    }
}

} // namespace

bool steamSortLess(int mode, const SteamSortKey& a, const SteamSortKey& b) {
    if (mode == 6) return a.title.localeAwareCompare(b.title) < 0;
    const qint64 ma = metric(mode, a);
    const qint64 mb = metric(mode, b);
    const bool aKnown = ma > 0;
    const bool bKnown = mb > 0;
    if (aKnown != bKnown) return aKnown;
    if (aKnown && ma != mb) {
        const bool ascending = mode == 0 || mode == 2;
        return ascending ? ma < mb : ma > mb;
    }
    return a.title.localeAwareCompare(b.title) < 0;
}

} // namespace xmb

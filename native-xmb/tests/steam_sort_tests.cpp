// Tests for steam_sort.h: the Sort panel's seven orderings of Steam game rows. Each mode is run through a stable sort
// over the same fixture rows and the resulting order is compared, including the rows with unknown metrics (which always
// go last in the metric modes) and ties (which fall back to the title).

#include "steam_sort.h"

#include <QCoreApplication>
#include <QStringList>
#include <algorithm>
#include <cstdio>

using namespace xmb;

namespace {

int failures = 0;
int checks = 0;
void check(bool ok, const char* what) {
    ++checks;
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}
void checkOrder(int mode, const QStringList& want, const char* what) {
    // title, lastUpdated, lastPlayed, playtime, size
    QVector<SteamSortKey> rows{
        {"Delta", 300, 0, 0, 0},          // installed, never played
        {"Alpha", 100, 5000, 600, 900},
        {"Charlie", 200, 9000, 60, 100},
        {"Bravo", 200, 9000, 60, 100},    // ties Charlie on every metric: the title decides
        {"Echo", 0, 7000, 0, 0},          // owned, not installed, played
        {"Foxtrot", 0, 0, 0, 0},          // nothing known
    };
    std::stable_sort(rows.begin(), rows.end(), [mode](const SteamSortKey& a, const SteamSortKey& b) { return steamSortLess(mode, a, b); });
    QStringList got;
    for (const auto& row : rows) got << row.title;
    ++checks;
    if (got != want) {
        std::fprintf(stderr, "FAIL: %s\n  want: %s\n  got:  %s\n", what, qPrintable(want.join(' ')), qPrintable(got.join(' ')));
        ++failures;
    }
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    checkOrder(0, {"Alpha", "Bravo", "Charlie", "Delta", "Echo", "Foxtrot"}, "mode 0: oldest update first, unknown last");
    checkOrder(1, {"Delta", "Bravo", "Charlie", "Alpha", "Echo", "Foxtrot"}, "mode 1: newest update first, unknown last");
    checkOrder(2, {"Alpha", "Echo", "Bravo", "Charlie", "Delta", "Foxtrot"}, "mode 2: least recently played first, never played last");
    checkOrder(3, {"Bravo", "Charlie", "Echo", "Alpha", "Delta", "Foxtrot"}, "mode 3: most recently played first, never played last");
    checkOrder(4, {"Alpha", "Bravo", "Charlie", "Delta", "Echo", "Foxtrot"}, "mode 4: most play time first, none last in title order");
    checkOrder(5, {"Alpha", "Bravo", "Charlie", "Delta", "Echo", "Foxtrot"}, "mode 5: largest first, unknown last in title order");
    checkOrder(6, {"Alpha", "Bravo", "Charlie", "Delta", "Echo", "Foxtrot"}, "mode 6: title A-Z");
    checkOrder(99, {"Alpha", "Bravo", "Charlie", "Delta", "Echo", "Foxtrot"}, "an unknown mode orders by title");

    SteamSortKey a{"a", 0, 0, 0, 0}, b{"b", 0, 0, 0, 0};
    check(steamSortLess(3, a, b) && !steamSortLess(3, b, a), "two unknowns order by title");
    check(!steamSortLess(3, a, a) && !steamSortLess(6, a, a), "a row is never less than itself (a strict weak order)");
    SteamSortKey known{"zzz", 0, 1, 0, 0};
    check(steamSortLess(3, known, a) && !steamSortLess(3, a, known) && steamSortLess(2, known, a), "a known value beats an unknown one in both directions");
    SteamSortKey negative{"neg", 0, -5, 0, 0};
    check(!steamSortLess(3, negative, a) && steamSortLess(3, a, negative), "a negative metric counts as unknown");

    std::printf("steam sort tests: %d check(s), %d failure(s)\n", checks, failures);
    return failures ? 1 : 0;
}

#include "trophy_data.h"
#include "assets.h"
#include "shell.h"
#include "steam_achievements.h"
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtEndian>
#include <cstdio>

namespace {

int gFailures = 0;

void check(bool cond, const char* name) {
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", name);
        ++gFailures;
    }
}

bool writeBytes(const QString& path, const QByteArray& bytes) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
}

// Binary KeyValues writer for the Steam tests: open/close blocks, strings and int32s.
struct Kv {
    QByteArray b;
    Kv& open(const char* key) { b.append('\0').append(key).append('\0'); return *this; }
    Kv& close() { b.append('\x08'); return *this; }
    Kv& str(const char* key, const QString& v) { b.append('\x01').append(key).append('\0').append(v.toUtf8()).append('\0'); return *this; }
    Kv& i32(const char* key, qint32 v) {
        b.append('\x02').append(key).append('\0');
        char raw[4]; qToLittleEndian<qint32>(v, raw); b.append(raw, 4); return *this;
    }
};

QByteArray steamSchema(bool withGerman) {
    Kv k;
    k.open("480").str("gamename", QStringLiteral("Spacewar")).open("stats");
    k.open("1").str("type", QStringLiteral("INT")).str("name", QStringLiteral("stat_1")).close();
    k.open("2").str("type", QStringLiteral("ACHIEVEMENTS")).open("bits");
    const char* ids[] = {"ACH_WIN", "ACH_TRAVEL", "ACH_SECRET"};
    for (int i = 0; i < 3; ++i) {
        k.open(QByteArray::number(i).constData()).str("name", QString::fromLatin1(ids[i])).open("display");
        k.open("name").str("english", QStringLiteral("Name %1").arg(i));
        if (withGerman) k.str("german", QStringLiteral("Titel %1").arg(i));
        k.str("token", QStringLiteral("TOKEN")).close();
        k.open("desc").str("english", QStringLiteral("Desc %1").arg(i)).close();
        k.i32("hidden", i == 2 ? 1 : 0).str("icon", QStringLiteral("c%1.jpg").arg(i)).str("icon_gray", QStringLiteral("g%1.jpg").arg(i));
        k.close().close();   // display, bit
    }
    k.close().close();      // bits, stat 2
    k.close().close();      // stats, app
    return k.b;
}

QByteArray steamUserStats(quint32 bits) {
    Kv k;
    k.open("cache").i32("crc", 1).i32("PendingChanges", 0);
    k.open("1").i32("data", 7).close();
    k.open("2").i32("data", qint32(bits)).open("AchievementTimes");
    for (int i = 0; i < 3; ++i) if (bits & (1u << i)) k.i32(QByteArray::number(i).constData(), 1700000000 + i * 100);
    k.close().close().close();
    return k.b;
}

void steamAchievementTests(const QString& base) {
    using namespace xmb;
    // The owner's grade rule.
    check(steamAchievementGrade(-1) == QLatin1Char('B'), "steam-grade-unknown-bronze");
    check(steamAchievementGrade(0.1) == QLatin1Char('G') && steamAchievementGrade(4.99) == QLatin1Char('G'), "steam-grade-gold");
    check(steamAchievementGrade(5.0) == QLatin1Char('S') && steamAchievementGrade(19.99) == QLatin1Char('S'), "steam-grade-silver");
    check(steamAchievementGrade(20.0) == QLatin1Char('B') && steamAchievementGrade(100) == QLatin1Char('B'), "steam-grade-bronze");

    check(steamAccountIdFromSteamId64(QStringLiteral("76561197960265729")) == QLatin1String("1"), "steam-account-id");
    check(steamAccountIdFromSteamId64(QStringLiteral("123")).isEmpty(), "steam-account-id-rejects-small");
    check(steamAccountIdFromSteamId64(QStringLiteral("abc")).isEmpty(), "steam-account-id-rejects-text");
    check(steamAchievementIconUrl(QStringLiteral("480"), QStringLiteral("../x.jpg")).isEmpty(), "steam-icon-url-rejects-traversal");
    check(steamAchievementIconUrl(QStringLiteral("48a"), QStringLiteral("x.jpg")).isEmpty(), "steam-icon-url-rejects-app");
    check(steamAchievementIconUrl(QStringLiteral("480"), QStringLiteral("x.jpg")).endsWith(QLatin1String("/apps/480/x.jpg")), "steam-icon-url");

    // The binary reader refuses damaged input as a whole.
    KvNode root;
    check(parseBinaryKeyValues(steamSchema(false), root) && root.children.size() == 1, "steam-kv-parses");
    check(!parseBinaryKeyValues(steamSchema(false).left(40), root), "steam-kv-truncated-refused");
    check(!parseBinaryKeyValues(QByteArray("\x05key\0", 5), root), "steam-kv-unknown-type-refused");

    SteamAchievementSet parsed;
    check(parseSteamAchievementSchema(steamSchema(true), QStringLiteral("german"), parsed), "steam-schema-parses");
    check(parsed.gameName == QLatin1String("Spacewar") && parsed.achievements.size() == 3, "steam-schema-three-achievements");
    check(parsed.achievements.value(0).name == QLatin1String("Titel 0"), "steam-schema-localized");
    check(parsed.achievements.value(1).description == QLatin1String("Desc 1"), "steam-schema-english-fallback");
    check(parsed.achievements.value(2).hidden && !parsed.achievements.value(0).hidden, "steam-schema-hidden");

    // A synthetic Steam installation: schema, the account's stats (two of three earned) and percentages.
    const QString steamRoot = base + QStringLiteral("/steam");
    const QString cacheDir = base + QStringLiteral("/achcache");
    const QString steamId = QStringLiteral("76561197960265729");
    check(writeBytes(steamRoot + QStringLiteral("/appcache/stats/UserGameStatsSchema_480.bin"), steamSchema(false)), "steam-write-schema");
    check(writeBytes(steamRoot + QStringLiteral("/appcache/stats/UserGameStats_1_480.bin"), steamUserStats(0b011)), "steam-write-stats");
    check(writeBytes(steamRoot + QStringLiteral("/appcache/stats/UserGameStatsSchema_999.bin"), steamSchema(false)), "steam-write-other-schema");
    check(writeBytes(cacheDir + QStringLiteral("/480.json"),
                     QByteArray(R"({"achievementpercentages":{"achievements":[{"name":"ACH_WIN","percent":"3.0"},{"name":"ACH_TRAVEL","percent":12.5}]}})")),
          "steam-write-rarity");
    check(writeBytes(steamRoot + QStringLiteral("/userdata/1/config/librarycache/480.json"),
                     QByteArray(R"([["achievements",{"version":2,"data":{"vecUnachieved":[{"strID":"ACH_SECRET","flAchieved":50.0},{"strID":"ACH_WIN","flAchieved":90.0}]}}]])")),
          "steam-write-librarycache");

    check(hasSteamAchievementSets(steamRoot, steamId), "steam-sets-detected");
    check(!hasSteamAchievementSets(steamRoot, QStringLiteral("76561197960265730")), "steam-other-account-has-none");
    const auto set = readSteamAchievementSet(steamRoot, steamId, QStringLiteral("480"), cacheDir, QStringLiteral("english"));
    check(set.achievements.size() == 3 && set.unlockedCount == 2, "steam-set-two-earned");
    check(set.achievements.value(0).grade == QLatin1Char('G') && set.achievements.value(0).globalPercent == 3.0, "steam-set-fetched-wins");
    check(set.achievements.value(1).grade == QLatin1Char('S'), "steam-set-silver");
    check(set.achievements.value(2).grade == QLatin1Char('B') && set.achievements.value(2).globalPercent == 50.0, "steam-set-librarycache-fallback");
    check(set.gold == 1 && set.silver == 1 && set.bronze == 0 && !set.platinum, "steam-set-counts");
    check(set.latestUnlockUnixSecs == 1700000100 && set.achievements.value(0).unlockedUnixSecs == 1700000000, "steam-set-times");
    check(scanSteamAchievementSets(steamRoot, steamId, cacheDir, QStringLiteral("english")).size() == 1, "steam-scan-only-own-stats");

    const SteamTrophySource source{steamRoot, steamId, cacheDir, QStringLiteral("english")};
    const auto collection = trophyCollectionRowsAt(base + QStringLiteral("/nohdd"), source);
    check(collection.size() == 1 && collection.value(0).value == QLatin1String("steam/480"), "steam-collection-row");
    check(collection.value(0).title == QLatin1String("Spacewar") && collection.value(0).detail.contains(QLatin1String("2/3")), "steam-collection-detail");
    check(trophyCollectionRowsAt(base + QStringLiteral("/nohdd")).isEmpty(), "steam-collection-needs-source");

    QString title;
    auto rows = trophySetRowsAt(base + QStringLiteral("/nohdd"), QStringLiteral("steam/480"), QStringLiteral("Hidden Trophy"), &title, source);
    check(title == QLatin1String("Spacewar") && rows.size() == 3, "steam-set-rows");
    check(rows.value(0).detail.startsWith(QLatin1String("Gold")) && rows.value(0).value.contains(QLatin1String("Earned by 3.0%")), "steam-row-gold-rarity");
    check(rows.value(2).title == QLatin1String("Hidden Trophy"), "steam-row-hidden-masked");
    check(trophySetRowsAt(base, QStringLiteral("steam/../1"), QStringLiteral("H"), nullptr, source).isEmpty(), "steam-key-refused");

    // Earning the last one completes the game: a Platinum appears first.
    check(writeBytes(steamRoot + QStringLiteral("/appcache/stats/UserGameStats_1_480.bin"), steamUserStats(0b111)), "steam-write-complete");
    rows = trophySetRowsAt(base + QStringLiteral("/nohdd"), QStringLiteral("steam/480"), QStringLiteral("Hidden Trophy"), nullptr, source);
    check(rows.size() == 4 && rows.value(0).detail.startsWith(QLatin1String("Platinum")), "steam-platinum-when-complete");
    check(rows.value(3).title == QLatin1String("Name 2"), "steam-hidden-shown-once-earned");
}

QByteArray buildSyntheticSfo(const QString& title, const QString& titleId, const QString& cat, const QString& ver) {
    const QByteArray k("CATEGORY\0TITLE\0TITLE_ID\0VERSION\0", 32);
    const QByteArray vCat = cat.toUtf8() + '\0';
    const QByteArray vTitle = title.toUtf8() + '\0';
    const QByteArray vId = titleId.toUtf8() + '\0';
    const QByteArray vVer = ver.toUtf8() + '\0';

    const quint32 count = 4;
    const quint32 keysOff = 20 + count * 16;
    const quint32 dataOff = (keysOff + quint32(k.size()) + 3u) & ~3u;
    QByteArray out(qsizetype(dataOff), '\0');
    out.replace(0, 4, QByteArray("\0PSF", 4));
    qToLittleEndian<quint32>(0x00000101u, out.data() + 4);
    qToLittleEndian<quint32>(keysOff, out.data() + 8);
    qToLittleEndian<quint32>(dataOff, out.data() + 12);
    qToLittleEndian<quint32>(count, out.data() + 16);
    out.replace(qsizetype(keysOff), k.size(), k);

    struct Spec { quint16 keyRel; QByteArray val; };
    const Spec specs[] = {
        {0, vCat},
        {9, vTitle},
        {15, vId},
        {24, vVer},
    };
    quint32 rel = 0;
    for (quint32 i = 0; i < count; ++i) {
        const qsizetype e = 20 + qsizetype(i) * 16;
        qToLittleEndian<quint16>(specs[i].keyRel, out.data() + e);
        qToLittleEndian<quint16>(0x0204, out.data() + e + 2);
        qToLittleEndian<quint32>(quint32(specs[i].val.size()), out.data() + e + 4);
        qToLittleEndian<quint32>(quint32(specs[i].val.size()), out.data() + e + 8);
        qToLittleEndian<quint32>(rel, out.data() + e + 12);
        out.append(specs[i].val);
        rel += quint32(specs[i].val.size());
    }
    return out;
}

QByteArray buildSyntheticTropUsr(const QVector<QPair<int, quint64>>& unlockedIdsWithUnixSecs) {
    constexpr quint64 kDeltaSecs = 62135596800ULL;
    const quint32 count = quint32(unlockedIdsWithUnixSecs.size());
    const qsizetype headerSize = 0x30;
    const qsizetype tableHeaderSize = 0x20;
    const quint32 entryPayloadSize = 0x50; // TROPUSREntry6 is 0x60 total: 0x10 header + 0x50 body
    const quint32 stride = 0x60;
    const quint64 tableOffset = quint64(headerSize + tableHeaderSize);

    QByteArray out(qsizetype(tableOffset) + qsizetype(count) * qsizetype(stride), '\0');
    qToBigEndian<quint32>(0x818F54ADu, out.data());
    qToBigEndian<quint32>(1u, out.data() + 8); // tables_count = 1

    // TableHeader (type 6)
    qToBigEndian<quint32>(6u, out.data() + headerSize);
    qToBigEndian<quint32>(entryPayloadSize, out.data() + headerSize + 4);
    qToBigEndian<quint32>(1u, out.data() + headerSize + 8);
    qToBigEndian<quint32>(count, out.data() + headerSize + 12);
    qToBigEndian<quint64>(tableOffset, out.data() + headerSize + 16);

    for (quint32 i = 0; i < count; ++i) {
        const qsizetype rec = qsizetype(tableOffset + quint64(i) * stride);
        const int id = unlockedIdsWithUnixSecs[int(i)].first;
        const quint64 unixSecs = unlockedIdsWithUnixSecs[int(i)].second;
        const bool unlocked = unixSecs > 0;
        const quint64 tick = unlocked ? (unixSecs + kDeltaSecs) * 1000000ULL : 0ULL;
        qToBigEndian<quint32>(6u, out.data() + rec);
        qToBigEndian<quint32>(entryPayloadSize, out.data() + rec + 4);
        qToBigEndian<quint32>(i, out.data() + rec + 8);
        qToBigEndian<quint32>(quint32(id), out.data() + rec + 0x10);
        qToBigEndian<quint32>(unlocked ? 1u : 0u, out.data() + rec + 0x14);
        qToBigEndian<quint64>(tick, out.data() + rec + 0x20);
        qToBigEndian<quint64>(tick, out.data() + rec + 0x28);
    }
    return out;
}

} // namespace

int main() {
    QTemporaryDir temp;
    check(temp.isValid(), "temp-dir-valid");

    const QString flashRoot = temp.path() + QStringLiteral("/dev_flash");
    const QString hddRoot = temp.path() + QStringLiteral("/dev_hdd0");
    QDir().mkpath(flashRoot);
    QDir().mkpath(hddRoot);

    xmb::Assets assets(flashRoot);
    assets.setHddRoot(hddRoot);

    check(!xmb::hasTrophySets(hddRoot), "empty-hdd-has-no-trophies");
    check(!xmb::hasGameDataEntries(hddRoot), "empty-hdd-has-no-gamedata");

    // 1. Synthetic RPCS3 trophy set with binary 16-byte SFM prefix + hidden & unlocked entries.
    const QString setDir = hddRoot + QStringLiteral("/home/00000001/trophy/NPWR00001_00");
    const QByteArray sfmPrefix("TRPC\0\0\0\x01\0\0\0\0\0\0\0\0", 16);
    const QByteArray confXml =
        "<trophyconf version=\"1.1\">\n"
        "  <title-name>Test Trophy Title</title-name>\n"
        "  <title-detail>Synthetic RPCS3 set</title-detail>\n"
        "  <trophy id=\"0\" hidden=\"no\" ttype=\"P\"><name>All Clear</name><detail>Get everything.</detail></trophy>\n"
        "  <trophy id=\"1\" hidden=\"no\" ttype=\"G\"><name>Boss Down</name><detail>Defeat the boss.</detail></trophy>\n"
        "  <trophy id=\"2\" hidden=\"yes\" ttype=\"S\"><name>Secret</name><detail>Find the secret room.</detail></trophy>\n"
        "  <trophy id=\"3\" hidden=\"no\" ttype=\"B\"><name>First Step</name><detail>Start the adventure.</detail></trophy>\n"
        "</trophyconf>\n";
    check(writeBytes(setDir + QStringLiteral("/TROPCONF.SFM"), sfmPrefix + confXml), "write-tropconf");
    check(writeBytes(setDir + QStringLiteral("/TROPUSR.DAT"),
                     buildSyntheticTropUsr({{0, 0}, {1, 1700000000ULL}, {2, 0}, {3, 1699990000ULL}})),
          "write-tropusr");

    check(xmb::hasTrophySets(hddRoot), "detected-trophy-set");
    const auto sets = xmb::scanTrophySets(hddRoot);
    check(sets.size() == 1, "scanned-one-set");
    check(sets[0].titleName == QStringLiteral("Test Trophy Title"), "parsed-title-name");
    check(sets[0].trophies.size() == 4, "parsed-4-trophies");
    check(sets[0].unlockedCount == 2 && sets[0].gold == 1 && sets[0].bronze == 1, "tally-unlocked");
    // Points: G(90) + S(30) + B(15) = 135 total; earned G(90) + B(15) = 105 -> 77%
    check(sets[0].completionPercent() == 77, "completion-percent-77");

    QString colTitle;
    const auto colRows = xmb::trophyCollectionRows(assets, &colTitle);
    check(colRows.size() == 1 && colRows[0].action == xmb::Action::TrophySet, "collection-row-action");
    check(colRows[0].detail.contains(QStringLiteral("77%")) && colRows[0].detail.contains(QStringLiteral("2/4")), "collection-row-detail");

    QString setTitle;
    const auto itemRows = xmb::trophySetRows(assets, QStringLiteral("00000001/NPWR00001_00"), &setTitle);
    check(setTitle == QStringLiteral("Test Trophy Title") && itemRows.size() == 4, "set-rows-count");
    check(itemRows[1].detail.contains(QStringLiteral("Gold")) && itemRows[1].detail.contains(QStringLiteral("Earned")), "gold-unlocked-detail");
    check(itemRows[2].title == QStringLiteral("Hidden Trophy") && itemRows[2].detail.contains(QStringLiteral("Hidden")), "hidden-trophy-masked");

    // Worker-safe forms (no Assets) agree with the Assets wrappers, and a key that tries to leave home/ is refused.
    check(xmb::trophyCollectionRowsAt(hddRoot).size() == colRows.size(), "collection-rows-at-matches");
    QString atTitle;
    const auto atRows = xmb::trophySetRowsAt(hddRoot, QStringLiteral("00000001/NPWR00001_00"), QStringLiteral("Hidden Trophy"), &atTitle);
    check(atRows.size() == itemRows.size() && atTitle == setTitle, "set-rows-at-matches");
    check(xmb::trophySetRowsAt(hddRoot, QStringLiteral("00000001/../../game"), QStringLiteral("H")).isEmpty(), "set-key-traversal-refused");
    check(xmb::trophySetRowsAt(hddRoot, QStringLiteral("..\\x/NPWR00001_00"), QStringLiteral("H")).isEmpty(), "set-key-backslash-refused");
    check(xmb::trophySetRowsAt(hddRoot, QStringLiteral("00000001"), QStringLiteral("H")).isEmpty(), "set-key-missing-comm-refused");

    // 2. Synthetic Game Data Utility folder (CATEGORY=GD) + WAV preview audio.
    const QString gdDir = hddRoot + QStringLiteral("/game/BLUS30001DATA");
    check(writeBytes(gdDir + QStringLiteral("/PARAM.SFO"),
                     buildSyntheticSfo(QStringLiteral("Sample Game Patch"), QStringLiteral("BLUS30001"), QStringLiteral("GD"), QStringLiteral("01.02"))),
          "write-gd-sfo");
    check(writeBytes(gdDir + QStringLiteral("/PIC1.PNG"), QByteArray("stub")), "write-gd-pic1");
    check(writeBytes(gdDir + QStringLiteral("/SND0.WAV"), QByteArray("RIFFtest")), "write-gd-snd0");
    check(xmb::hasGameDataEntries(hddRoot), "detected-game-data");

    QString gdTitle;
    const auto gdRows = xmb::gameDataRows(assets, &gdTitle);
    check(gdRows.size() == 1, "gamedata-one-row");
    check(gdRows[0].title == QStringLiteral("Sample Game Patch"), "gamedata-title");
    check(gdRows[0].detail.contains(QStringLiteral("01.02")), "gamedata-version-in-detail");
    check(!gdRows[0].backgroundPath.isEmpty() && gdRows[0].backgroundPath.endsWith(QStringLiteral("PIC1.PNG")), "gamedata-pic1");
    check(!gdRows[0].previewAudioPath.isEmpty() && gdRows[0].previewAudioPath.endsWith(QStringLiteral("SND0.WAV")), "gamedata-snd0");
    check(xmb::gameDataRowsAt(hddRoot).size() == gdRows.size(), "gamedata-rows-at-matches");

    // 3. Steam achievements as trophies (steam_achievements.h), from synthetic binary KeyValues files.
    steamAchievementTests(temp.path());

    std::printf("trophy-tests: %s (%d failures)\n", gFailures ? "FAIL" : "PASS", gFailures);
    return gFailures ? 1 : 0;
}

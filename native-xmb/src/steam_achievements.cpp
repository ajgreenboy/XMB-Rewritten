#include "steam_achievements.h"

#if defined(XMB_USE_RUST_EDGE) || defined(XMB_HAVE_RUST_STEAM_VDF)
#include "steam_vdf_abi.h"
#endif

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>
#include <QtEndian>
#include <algorithm>
#include <cstring>

namespace xmb {
namespace {

constexpr qint64 kMaxStatsFileBytes = 8 * 1024 * 1024;
constexpr qint64 kMaxLibraryCacheBytes = 8 * 1024 * 1024;
constexpr int kMaxKvDepth = 32;
constexpr int kMaxKvNodes = 200000;
constexpr int kMaxAchievements = 2048;
constexpr quint64 kSteamId64Base = 76561197960265728ULL;

bool validAppId(const QString& appId) {
    if (appId.isEmpty() || appId.size() > 10) return false;
    for (const QChar c : appId) if (!c.isDigit()) return false;
    return true;
}

bool steamDisabled() {
    return qEnvironmentVariable("XMB_STEAM_ACTIVITY") == QLatin1String("0") ||
           qEnvironmentVariable("XMB_STEAM_ACHIEVEMENTS") == QLatin1String("0");
}

QByteArray readBounded(const QString& path, qint64 maximum) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > maximum) return {};
    return file.readAll();
}

struct KvReader {
    const QByteArray& bytes;
    qsizetype at = 0;
    int nodes = 0;
    QString error;

    bool cstring(QString& out) {
        const qsizetype end = bytes.indexOf('\0', at);
        if (end < 0) { error = QStringLiteral("unterminated string at %1").arg(at); return false; }
        out = QString::fromUtf8(bytes.constData() + at, end - at);
        at = end + 1;
        return true;
    }
    bool need(qsizetype n) {
        if (at + n > bytes.size()) { error = QStringLiteral("value overruns the file at %1").arg(at); return false; }
        return true;
    }
    bool block(QVector<KvNode>& into, int depth, bool topLevel) {
        if (depth > kMaxKvDepth) { error = QStringLiteral("nesting deeper than %1").arg(kMaxKvDepth); return false; }
        while (at < bytes.size()) {
            const quint8 type = quint8(bytes[at++]);
            if (type == 0x08 || type == 0x0b) return true;
            if (++nodes > kMaxKvNodes) { error = QStringLiteral("more than %1 entries").arg(kMaxKvNodes); return false; }
            KvNode node;
            if (!cstring(node.key)) return false;
            switch (type) {
            case 0x00: node.type = KvNode::Type::Block; if (!block(node.children, depth + 1, false)) return false; break;
            case 0x01: node.type = KvNode::Type::String; if (!cstring(node.text)) return false; break;
            case 0x02: node.type = KvNode::Type::Int32; if (!need(4)) return false;
                node.number = qFromLittleEndian<qint32>(bytes.constData() + at); at += 4; break;
            case 0x03: node.type = KvNode::Type::Float32; if (!need(4)) return false;
                { const quint32 raw = qFromLittleEndian<quint32>(bytes.constData() + at); float f; std::memcpy(&f, &raw, 4); node.real = f; }
                at += 4; break;
            case 0x07: node.type = KvNode::Type::UInt64; if (!need(8)) return false;
                node.number = qint64(qFromLittleEndian<quint64>(bytes.constData() + at)); at += 8; break;
            case 0x0a: node.type = KvNode::Type::Int64; if (!need(8)) return false;
                node.number = qFromLittleEndian<qint64>(bytes.constData() + at); at += 8; break;
            default: error = QStringLiteral("unknown value type %1 at %2").arg(type).arg(at - 1); return false;
            }
            into.push_back(std::move(node));
        }
        // Running off the end is only acceptable for the top level (some writers omit the final 0x08).
        if (!topLevel) { error = QStringLiteral("unterminated block"); return false; }
        return true;
    }
};

// display.name / display.desc: either a block of languages or (older schemas) a plain string.
QString localized(const KvNode* node, const QString& language) {
    if (!node) return {};
    if (node->type != KvNode::Type::Block) return node->str();
    if (const KvNode* hit = node->child(language); hit && !hit->str().isEmpty()) return hit->str();
    if (const KvNode* english = node->child(u"english"); english && !english->str().isEmpty()) return english->str();
    for (const KvNode& c : node->children)
        if (c.key.compare(QLatin1String("token"), Qt::CaseInsensitive) != 0 && !c.str().isEmpty()) return c.str();
    return {};
}

bool isAchievementStat(const KvNode& stat) {
    const KvNode* type = stat.child(u"type");
    if (type) {
        if (type->type == KvNode::Type::String) {
            const QString t = type->text.trimmed();
            if (t.compare(QLatin1String("ACHIEVEMENTS"), Qt::CaseInsensitive) == 0 || t == QLatin1String("4")) return true;
        } else if (type->integer() == 4) {
            return true;
        }
    }
    return stat.child(u"bits") != nullptr;
}

void collectLibraryCachePercent(const QJsonValue& value, QHash<QString, double>& out) {
    if (value.isArray()) {
        for (const QJsonValue& v : value.toArray()) collectLibraryCachePercent(v, out);
    } else if (value.isObject()) {
        const QJsonObject o = value.toObject();
        const QString id = o.value(QLatin1String("strID")).toString();
        const QJsonValue pct = o.value(QLatin1String("flAchieved"));
        if (!id.isEmpty() && pct.isDouble()) out.insert(id, pct.toDouble());
        for (auto it = o.begin(); it != o.end(); ++it)
            if (it->isArray() || it->isObject()) collectLibraryCachePercent(*it, out);
    }
}

QString statsDir(const QString& steamRoot) { return QDir(steamRoot).filePath(QStringLiteral("appcache/stats")); }

} // namespace

const KvNode* KvNode::child(QStringView name) const {
    for (const KvNode& c : children)
        if (QStringView(c.key).compare(name, Qt::CaseInsensitive) == 0) return &c;
    return nullptr;
}

QString KvNode::str() const {
    switch (type) {
    case Type::String: return text;
    case Type::Int32: case Type::UInt64: case Type::Int64: return QString::number(number);
    case Type::Float32: return QString::number(real);
    case Type::Block: return {};
    }
    return {};
}

qint64 KvNode::integer() const {
    switch (type) {
    case Type::Int32: case Type::UInt64: case Type::Int64: return number;
    case Type::Float32: return qint64(real);
    case Type::String: { bool ok = false; const qint64 v = text.trimmed().toLongLong(&ok); return ok ? v : 0; }
    case Type::Block: return 0;
    }
    return 0;
}

#if defined(XMB_USE_RUST_EDGE) || defined(XMB_HAVE_RUST_STEAM_VDF)
namespace {
struct BkvBufferGuard {
    uint8_t* ptr = nullptr;
    size_t len = 0;
    ~BkvBufferGuard() {
        if (ptr) svdf_free_buffer(ptr, len);
    }
};

QString bkvLastError() {
    const size_t len = svdf_last_error(nullptr, 0);
    if (len == 0) return QStringLiteral("Rust binary KeyValues parser failed");
    QByteArray utf8(static_cast<qsizetype>(std::min<size_t>(len, 4096)), Qt::Uninitialized);
    const size_t copied = svdf_last_error(reinterpret_cast<uint8_t*>(utf8.data()), static_cast<size_t>(utf8.size()));
    utf8.truncate(static_cast<qsizetype>(copied));
    return QString::fromUtf8(utf8);
}

bool unpackBkvNode(const uint8_t* data, size_t size, size_t& pos, KvNode& out, int depth) {
    if (depth > 64 || pos >= size) return false;
    const uint8_t kind = data[pos++];
    if (pos + 4 > size) return false;
    const uint32_t keyLen = qFromLittleEndian<uint32_t>(data + pos);
    pos += 4;
    if (keyLen > size - pos) return false;
    out.key = QString::fromUtf8(reinterpret_cast<const char*>(data + pos), static_cast<qsizetype>(keyLen));
    pos += keyLen;
    switch (kind) {
    case 0: {
        out.type = KvNode::Type::Block;
        if (pos + 4 > size) return false;
        const uint32_t childCount = qFromLittleEndian<uint32_t>(data + pos);
        pos += 4;
        out.children.reserve(static_cast<qsizetype>(std::min<uint32_t>(childCount, 32768)));
        for (uint32_t i = 0; i < childCount; ++i) {
            KvNode child;
            if (!unpackBkvNode(data, size, pos, child, depth + 1)) return false;
            out.children.push_back(std::move(child));
        }
        return true;
    }
    case 1: {
        out.type = KvNode::Type::String;
        if (pos + 4 > size) return false;
        const uint32_t valLen = qFromLittleEndian<uint32_t>(data + pos);
        pos += 4;
        if (valLen > size - pos) return false;
        out.text = QString::fromUtf8(reinterpret_cast<const char*>(data + pos), static_cast<qsizetype>(valLen));
        pos += valLen;
        return true;
    }
    case 2:
        out.type = KvNode::Type::Int32;
        if (pos + 4 > size) return false;
        out.number = qFromLittleEndian<qint32>(data + pos);
        pos += 4;
        return true;
    case 3: {
        out.type = KvNode::Type::Float32;
        if (pos + 4 > size) return false;
        const quint32 raw = qFromLittleEndian<quint32>(data + pos);
        pos += 4;
        float f = 0;
        std::memcpy(&f, &raw, 4);
        out.real = f;
        return true;
    }
    case 4:
        out.type = KvNode::Type::UInt64;
        if (pos + 8 > size) return false;
        out.number = qint64(qFromLittleEndian<quint64>(data + pos));
        pos += 8;
        return true;
    case 5:
        out.type = KvNode::Type::Int64;
        if (pos + 8 > size) return false;
        out.number = qFromLittleEndian<qint64>(data + pos);
        pos += 8;
        return true;
    default:
        return false;
    }
}
} // namespace

bool parseBinaryKeyValuesRust(const QByteArray& bytes, KvNode& root, QString* error) {
    root = {};
    BkvBufferGuard guard;
    const auto* ptr = bytes.isEmpty() ? nullptr : reinterpret_cast<const uint8_t*>(bytes.constData());
    const int rc = svdf_parse_binary(ptr, static_cast<size_t>(bytes.size()), &guard.ptr, &guard.len);
    if (rc != 0) {
        if (error) *error = bkvLastError();
        return false;
    }
    if (!guard.ptr || guard.len < 4) {
        if (error) *error = QStringLiteral("corrupt Rust binary KeyValues buffer");
        return false;
    }
    size_t pos = 0;
    const uint32_t count = qFromLittleEndian<uint32_t>(guard.ptr);
    pos += 4;
    root.children.reserve(static_cast<qsizetype>(std::min<uint32_t>(count, 32768)));
    for (uint32_t i = 0; i < count; ++i) {
        KvNode child;
        if (!unpackBkvNode(guard.ptr, guard.len, pos, child, 0)) {
            root = {};
            if (error) *error = QStringLiteral("corrupt Rust binary KeyValues payload");
            return false;
        }
        root.children.push_back(std::move(child));
    }
    if (pos != guard.len) {
        root = {};
        if (error) *error = QStringLiteral("trailing bytes in Rust binary KeyValues buffer");
        return false;
    }
    return true;
}
#endif

bool parseBinaryKeyValuesCpp(const QByteArray& bytes, KvNode& root, QString* error) {
    root = {};
    KvReader reader{bytes};
    const bool ok = !bytes.isEmpty() && reader.block(root.children, 0, true);
    if (!ok) {
        root = {};
        if (error) *error = bytes.isEmpty() ? QStringLiteral("empty") : reader.error;
    }
    return ok;
}

bool parseBinaryKeyValues(const QByteArray& bytes, KvNode& root, QString* error) {
#ifdef XMB_USE_RUST_EDGE
    return parseBinaryKeyValuesRust(bytes, root, error);
#else
    return parseBinaryKeyValuesCpp(bytes, root, error);
#endif
}

QChar steamAchievementGrade(double globalPercent) {
    if (globalPercent < 0) return QLatin1Char('B');
    if (globalPercent < 5.0) return QLatin1Char('G');
    if (globalPercent < 20.0) return QLatin1Char('S');
    return QLatin1Char('B');
}

QString steamLanguageForSystem() {
    const QLocale locale = QLocale::system();
    switch (locale.language()) {
    case QLocale::German: return QStringLiteral("german");
    case QLocale::French: return QStringLiteral("french");
    case QLocale::Italian: return QStringLiteral("italian");
    case QLocale::Spanish:
        return locale.territory() == QLocale::Spain ? QStringLiteral("spanish") : QStringLiteral("latam");
    case QLocale::Portuguese:
        return locale.territory() == QLocale::Brazil ? QStringLiteral("brazilian") : QStringLiteral("portuguese");
    case QLocale::Russian: return QStringLiteral("russian");
    case QLocale::Japanese: return QStringLiteral("japanese");
    case QLocale::Korean: return QStringLiteral("koreana");
    case QLocale::Polish: return QStringLiteral("polish");
    case QLocale::Turkish: return QStringLiteral("turkish");
    case QLocale::Dutch: return QStringLiteral("dutch");
    case QLocale::Chinese:
        return locale.script() == QLocale::TraditionalChineseScript ? QStringLiteral("tchinese") : QStringLiteral("schinese");
    default: return QStringLiteral("english");
    }
}

QString steamAccountIdFromSteamId64(const QString& steamId64) {
    bool ok = false;
    const quint64 id = steamId64.trimmed().toULongLong(&ok);
    if (!ok || id <= kSteamId64Base || id - kSteamId64Base > 0xFFFFFFFFULL) return {};
    return QString::number(id - kSteamId64Base);
}

QString steamAchievementIconUrl(const QString& appId, const QString& file) {
    static const QRegularExpression safe(QStringLiteral("^[A-Za-z0-9_.-]{1,128}$"));
    if (!validAppId(appId) || !safe.match(file).hasMatch() || file.contains(QLatin1String(".."))) return {};
    return QStringLiteral("https://shared.steamstatic.com/community_assets/images/apps/%1/%2").arg(appId, file);
}

bool parseSteamAchievementSchema(const QByteArray& bytes, const QString& language, SteamAchievementSet& out) {
    KvNode root;
    if (!parseBinaryKeyValues(bytes, root) || root.children.isEmpty()) return false;
    const KvNode& app = root.children.first();
    if (app.type != KvNode::Type::Block) return false;
    if (out.appId.isEmpty()) out.appId = app.key;
    if (const KvNode* name = app.child(u"gamename")) out.gameName = name->str().trimmed();
    const KvNode* stats = app.child(u"stats");
    if (!stats) return true;

    QVector<SteamAchievement> list;
    for (const KvNode& stat : stats->children) {
        if (stat.type != KvNode::Type::Block || !isAchievementStat(stat)) continue;
        bool statOk = false;
        const int statId = stat.key.toInt(&statOk);
        if (!statOk) continue;
        const KvNode* bits = stat.child(u"bits");
        if (!bits) continue;
        for (const KvNode& bitNode : bits->children) {
            if (bitNode.type != KvNode::Type::Block || list.size() >= kMaxAchievements) continue;
            bool bitOk = false;
            const int bit = bitNode.key.toInt(&bitOk);
            if (!bitOk || bit < 0 || bit > 31) continue;
            SteamAchievement a;
            a.statId = statId;
            a.bit = bit;
            if (const KvNode* n = bitNode.child(u"name")) a.apiName = n->str();
            if (const KvNode* display = bitNode.child(u"display")) {
                a.name = localized(display->child(u"name"), language).trimmed();
                a.description = localized(display->child(u"desc"), language).trimmed();
                if (const KvNode* h = display->child(u"hidden")) a.hidden = h->integer() != 0;
                if (const KvNode* i = display->child(u"icon")) a.icon = i->str().trimmed();
                if (const KvNode* g = display->child(u"icon_gray")) a.iconGray = g->str().trimmed();
            }
            if (a.apiName.isEmpty()) a.apiName = QStringLiteral("stat%1_bit%2").arg(statId).arg(bit);
            list.push_back(std::move(a));
        }
    }
    std::stable_sort(list.begin(), list.end(), [](const SteamAchievement& a, const SteamAchievement& b) {
        return a.statId != b.statId ? a.statId < b.statId : a.bit < b.bit;
    });
    out.achievements = std::move(list);
    return true;
}

bool applySteamUserStats(const QByteArray& bytes, SteamAchievementSet& set) {
    KvNode root;
    if (!parseBinaryKeyValues(bytes, root) || root.children.isEmpty()) return false;
    const KvNode& cache = root.children.first();
    if (cache.type != KvNode::Type::Block) return false;
    for (SteamAchievement& a : set.achievements) {
        const KvNode* stat = cache.child(QString::number(a.statId));
        if (!stat) { a.unlocked = false; a.unlockedUnixSecs = 0; continue; }
        const KvNode* data = stat->child(u"data");
        const quint32 field = data ? quint32(data->integer()) : 0u;
        a.unlocked = (field >> a.bit) & 1u;
        a.unlockedUnixSecs = 0;
        if (a.unlocked) {
            if (const KvNode* times = stat->child(u"AchievementTimes"))
                if (const KvNode* t = times->child(QString::number(a.bit))) {
                    const qint64 secs = t->integer();
                    if (secs > 86400 && secs < 4102444800LL) a.unlockedUnixSecs = secs;
                }
        }
    }
    return true;
}

QHash<QString, double> parseGlobalAchievementPercentages(const QByteArray& json) {
    QHash<QString, double> out;
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    const QJsonArray list = doc.object().value(QLatin1String("achievementpercentages")).toObject()
                                .value(QLatin1String("achievements")).toArray();
    for (const QJsonValue& v : list) {
        const QJsonObject o = v.toObject();
        const QString name = o.value(QLatin1String("name")).toString();
        const QJsonValue p = o.value(QLatin1String("percent"));
        bool ok = p.isDouble();
        const double pct = ok ? p.toDouble() : p.toString().toDouble(&ok);
        if (!name.isEmpty() && ok && pct >= 0 && pct <= 100) out.insert(name, pct);
    }
    return out;
}

QHash<QString, double> parseLibraryCacheAchievementPercentages(const QByteArray& json) {
    QHash<QString, double> out;
    const QJsonArray sections = QJsonDocument::fromJson(json).array();
    for (const QJsonValue& section : sections) {
        const QJsonArray pair = section.toArray();
        if (pair.size() < 2) continue;
        const QString name = pair.at(0).toString();
        const QJsonValue data = pair.at(1).toObject().value(QLatin1String("data"));
        if (name == QLatin1String("achievements")) {
            collectLibraryCachePercent(data, out);
        } else if (name == QLatin1String("achievementmap") && data.isString()) {
            collectLibraryCachePercent(QJsonDocument::fromJson(data.toString().toUtf8()).array(), out);
        }
    }
    for (auto it = out.begin(); it != out.end();) {
        if (it.value() < 0 || it.value() > 100) it = out.erase(it); else ++it;
    }
    return out;
}

void finishSteamAchievementSet(SteamAchievementSet& set, const QHash<QString, double>& percentages) {
    set.unlockedCount = 0;
    set.latestUnlockUnixSecs = 0;
    set.gold = set.silver = set.bronze = 0;
    for (SteamAchievement& a : set.achievements) {
        if (const auto it = percentages.constFind(a.apiName); it != percentages.cend()) a.globalPercent = it.value();
        a.grade = steamAchievementGrade(a.globalPercent);
        if (!a.unlocked) continue;
        ++set.unlockedCount;
        set.latestUnlockUnixSecs = std::max(set.latestUnlockUnixSecs, a.unlockedUnixSecs);
        switch (a.grade.toLatin1()) {
        case 'G': ++set.gold; break;
        case 'S': ++set.silver; break;
        default: ++set.bronze; break;
        }
    }
    set.platinum = set.complete();
}

QString steamAchievementRarityPath(const QString& cacheDir, const QString& appId) {
    if (cacheDir.isEmpty() || !validAppId(appId)) return {};
    return QDir(cacheDir).filePath(appId + QStringLiteral(".json"));
}

QString steamAchievementIconPath(const QString& cacheDir, const QString& appId, const QString& file) {
    if (cacheDir.isEmpty() || steamAchievementIconUrl(appId, file).isEmpty()) return {};
    return QDir(QDir(cacheDir).filePath(appId)).filePath(file);
}

SteamAchievementSet readSteamAchievementSet(const QString& steamRoot, const QString& steamId64, const QString& appId,
                                            const QString& cacheDir, const QString& language) {
    SteamAchievementSet set;
    const QString account = steamAccountIdFromSteamId64(steamId64);
    if (steamRoot.isEmpty() || account.isEmpty() || !validAppId(appId) || steamDisabled()) return set;
    const QDir stats(statsDir(steamRoot));
    const QByteArray schema = readBounded(stats.filePath(QStringLiteral("UserGameStatsSchema_%1.bin").arg(appId)), kMaxStatsFileBytes);
    const QByteArray user = readBounded(stats.filePath(QStringLiteral("UserGameStats_%1_%2.bin").arg(account, appId)), kMaxStatsFileBytes);
    set.appId = appId;
    if (schema.isEmpty() || user.isEmpty() || !parseSteamAchievementSchema(schema, language, set) ||
        set.achievements.isEmpty() || !applySteamUserStats(user, set))
        return {};

    QHash<QString, double> pct = parseLibraryCacheAchievementPercentages(readBounded(
        QDir(steamRoot).filePath(QStringLiteral("userdata/%1/config/librarycache/%2.json").arg(account, appId)), kMaxLibraryCacheBytes));
    const QString rarity = steamAchievementRarityPath(cacheDir, appId);
    if (!rarity.isEmpty()) {
        const auto fetched = parseGlobalAchievementPercentages(readBounded(rarity, kMaxLibraryCacheBytes));
        for (auto it = fetched.cbegin(); it != fetched.cend(); ++it) pct.insert(it.key(), it.value());   // fetched wins
    }
    finishSteamAchievementSet(set, pct);
    return set;
}

QHash<QString, qint64> steamUserStatsFiles(const QString& steamRoot, const QString& steamId64) {
    QHash<QString, qint64> out;
    const QString account = steamAccountIdFromSteamId64(steamId64);
    if (steamRoot.isEmpty() || account.isEmpty() || steamDisabled()) return out;
    const QDir stats(statsDir(steamRoot));
    const QString prefix = QStringLiteral("UserGameStats_%1_").arg(account);
    const auto files = stats.entryInfoList({prefix + QStringLiteral("*.bin")}, QDir::Files);
    for (const QFileInfo& info : files) {
        if (out.size() >= 4096) break;
        const QString appId = info.completeBaseName().mid(prefix.size());
        if (validAppId(appId)) out.insert(appId, info.lastModified().toMSecsSinceEpoch());
    }
    return out;
}

QVector<SteamAchievementSet> scanSteamAchievementSets(const QString& steamRoot, const QString& steamId64,
                                                      const QString& cacheDir, const QString& language, int limit) {
    QVector<SteamAchievementSet> sets;
    const auto files = steamUserStatsFiles(steamRoot, steamId64);
    for (auto it = files.cbegin(); it != files.cend(); ++it) {
        SteamAchievementSet set = readSteamAchievementSet(steamRoot, steamId64, it.key(), cacheDir, language);
        if (!set.achievements.isEmpty()) sets.push_back(std::move(set));
    }
    std::stable_sort(sets.begin(), sets.end(), [](const SteamAchievementSet& a, const SteamAchievementSet& b) {
        if (a.latestUnlockUnixSecs != b.latestUnlockUnixSecs) return a.latestUnlockUnixSecs > b.latestUnlockUnixSecs;
        const int byName = a.gameName.localeAwareCompare(b.gameName);
        return byName != 0 ? byName < 0 : a.appId < b.appId;
    });
    if (limit >= 0 && sets.size() > limit) sets.resize(limit);
    return sets;
}

bool hasSteamAchievementSets(const QString& steamRoot, const QString& steamId64) {
    const auto files = steamUserStatsFiles(steamRoot, steamId64);
    const QDir stats(statsDir(steamRoot));
    for (auto it = files.cbegin(); it != files.cend(); ++it)
        if (QFileInfo(stats.filePath(QStringLiteral("UserGameStatsSchema_%1.bin").arg(it.key()))).isFile()) return true;
    return false;
}

} // namespace xmb

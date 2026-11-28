#include "steam_title_state.h"

#include <QCoreApplication>
#include <algorithm>
#include <cmath>

namespace xmb {
namespace {

QString tr(const char* text) {
    return QCoreApplication::translate("SteamTitleState", text);
}

constexpr qulonglong FlagUpdateRequired = 2;   // "Update Required"
constexpr qulonglong FlagUpdateOptional = 16;  // "Update Optional"

bool allDigits(const QString& text) {
    if (text.isEmpty() || text.size() > 18) return false;   // 18 digits always fit a qulonglong
    return std::all_of(text.cbegin(), text.cend(), [](QChar c) { return c >= QLatin1Char('0') && c <= QLatin1Char('9'); });
}

QString percentText(double fraction) {
    return QStringLiteral("%1%").arg(int(std::lround(std::clamp(fraction, 0.0, 1.0) * 100.0)));
}

SteamTitleView make(SteamTitleState state, SteamTitlePrimary primary, const QString& detail,
                    SteamUnavailableReason reason = SteamUnavailableReason::None) {
    SteamTitleView view;
    view.state = state;
    view.primary = primary;
    view.detail = detail;
    view.reason = reason;
    return view;
}

} // namespace

bool steamBuildIsOutdated(const QString& installedBuildId, const QString& betaKey, const QString& latestBuildId) {
    const QString beta = betaKey.trimmed();
    if (!beta.isEmpty() && beta.compare(QLatin1String("public"), Qt::CaseInsensitive) != 0) return false;
    const QString installed = installedBuildId.trimmed();
    const QString latest = latestBuildId.trimmed();
    if (!allDigits(installed) || !allDigits(latest)) return false;
    return latest.toULongLong() > installed.toULongLong();
}

bool steamUpdateAvailable(const SteamTitleFacts& facts) {
    if (!facts.installed) return false;
    if ((facts.stateFlags & (FlagUpdateRequired | FlagUpdateOptional)) != 0) return true;
    return steamBuildIsOutdated(facts.installedBuildId, facts.betaKey, facts.latestBuildId);
}

QString steamUnavailableText(SteamUnavailableReason reason, const QString& driveName) {
    switch (reason) {
    case SteamUnavailableReason::SteamMissing: return tr("Steam is not installed on this PC");
    case SteamUnavailableReason::SignedOut: return tr("Needs Steam to be signed in");
    case SteamUnavailableReason::Offline: return tr("Steam is offline");
    case SteamUnavailableReason::DiskSpace:
        return driveName.trimmed().isEmpty() ? tr("Not enough disk space")
                                             : tr("Not enough disk space on %1").arg(driveName.trimmed());
    case SteamUnavailableReason::NotConfirmed: return tr("Steam did not confirm this title started");
    case SteamUnavailableReason::AccountMismatch: return tr("Steam is signed in as a different account");
    case SteamUnavailableReason::ManifestError: return tr("Steam's install record for this title could not be read");
    case SteamUnavailableReason::None: break;
    }
    return {};
}

SteamTitleView steamTitleState(const SteamTitleFacts& facts) {
    if (facts.stopping) return make(SteamTitleState::Stopping, SteamTitlePrimary::None, tr("Closing..."));
    if (facts.running) return make(SteamTitleState::Running, SteamTitlePrimary::ReturnToGame, tr("Running"));
    if (facts.launching) return make(SteamTitleState::Launching, SteamTitlePrimary::None, tr("Starting..."));
    if (facts.unavailable != SteamUnavailableReason::None)
        return make(SteamTitleState::Unavailable, SteamTitlePrimary::ShowReason,
                    steamUnavailableText(facts.unavailable, facts.driveName), facts.unavailable);

    if (facts.queue != SteamQueueState::None) {
        const bool known = facts.queueFraction >= 0.0;
        if (facts.installed) {
            // A queued or running update of an installed title.
            QString text = tr("Updating");
            if (facts.queue == SteamQueueState::Paused) text = tr("Update paused");
            else if (facts.queue == SteamQueueState::Queued) text = tr("Update queued");
            else if (known) text += QLatin1Char(' ') + percentText(facts.queueFraction);
            return make(SteamTitleState::Updating, SteamTitlePrimary::OpenDownloads, text);
        }
        if (facts.queue == SteamQueueState::Active) {
            QString text = tr("Installing");
            if (known) text += QLatin1Char(' ') + percentText(facts.queueFraction);
            return make(SteamTitleState::Installing, SteamTitlePrimary::OpenDownloads, text);
        }
        return make(SteamTitleState::Queued, SteamTitlePrimary::OpenDownloads,
                    facts.queue == SteamQueueState::Paused ? tr("Paused") : tr("Queued"));
    }

    if (facts.installed) {
        if (steamUpdateAvailable(facts)) return make(SteamTitleState::UpdateAvailable, SteamTitlePrimary::Update, tr("Update required"));
        return make(SteamTitleState::Installed, SteamTitlePrimary::Launch, {});
    }
    if (facts.owned) return make(SteamTitleState::NotInstalled, SteamTitlePrimary::Install, tr("Not installed"));
    return make(SteamTitleState::NotOwned, SteamTitlePrimary::OpenStorePage, {});
}

QString steamTitleRowDetail(const SteamTitleView& view, const QString& collectionLabel) {
    const QString label = collectionLabel.trimmed();
    switch (view.state) {
    case SteamTitleState::Installed: return label;
    case SteamTitleState::NotInstalled:
    case SteamTitleState::UpdateAvailable:
        return label.isEmpty() ? view.detail : label + QStringLiteral(" - ") + view.detail;
    default: return view.detail;
    }
}

} // namespace xmb

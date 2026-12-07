#pragma once
#include <QString>
#include <QVector>

namespace xmb {
struct WifiNetwork {
    QString ssid;
    int signalQuality = 0;
    bool secured = false;
    QString auth;
    bool connected = false;
};

// A row on the Wi-Fi page can be joined from the pad only when this build can build its profile: a secured
// network that is not already connected and whose default authentication is WPA2-PSK (see connect() below).
inline bool canJoinFromPad(const WifiNetwork& network) {
    return network.secured && !network.connected && network.auth == QLatin1String("WPA2-PSK");
}
// Why a typed passphrase cannot be used, empty when it can. WPA2-PSK takes 8 to 63 characters.
inline QString passphraseProblem(const QString& passphrase) {
    if(passphrase.size() < 8) return QStringLiteral("The passphrase must be at least 8 characters.");
    if(passphrase.size() > 63) return QStringLiteral("The passphrase can be at most 63 characters.");
    if(passphrase.contains(QChar::Null)) return QStringLiteral("The passphrase contains an invalid character.");
    return {};
}

QVector<WifiNetwork> listNetworks(QString* error = nullptr);
// Starts an asynchronous WPA2-PSK connection; success means Windows accepted the request, not that it connected.
// Windows retains the per-user WLAN profile and protects its key; this app does not persist the passphrase.
bool connect(const QString& ssid, const QString& passphrase, QString* error = nullptr);
}

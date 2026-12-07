// Network > Wi-Fi Networks (PHASES-HTPC D10): list the host's wireless networks and join a WPA2-PSK one from the
// pad (passphrase on the XMB keyboard). Open, hidden and enterprise networks are listed but not joinable here.
#include "shell.h"
#include "wifi_client.h"
#include <QtConcurrent>
#include <QFutureWatcher>

namespace xmb {
void Shell::initWifi() {
    for(auto& column:categories_) {
        if(column.id!=QLatin1String("network"))continue;
        Entry row;
        row.id=QStringLiteral("wifi");row.title=tr("Wi-Fi Networks");
        row.action=Action::WifiApp;
        row.container=QStringLiteral("explore_category_network");
        row.texture=QStringLiteral("item_tex_plain_folder");row.source=QStringLiteral("native");
        column.entries.push_back(std::move(row));
    }
}
// Cross on a joinable network asks for its passphrase on the XMB keyboard (masked); setWifiPassphrase() finishes the join.
void Shell::setWifiPassphrase(const QString& passphrase) {
    const QString ssid=wifiPendingSsid_;
    wifiPendingSsid_.clear();
    if(ssid.isEmpty())return;
    const QString problem=passphraseProblem(passphrase);
    if(!problem.isEmpty()) {
        showMessage(ssid,problem,MessageKind::Page);
        emit changed();
        return;
    }
    // The passphrase is passed to Windows, which keeps the profile; it is neither logged nor stored here.
    auto* watcher=new QFutureWatcher<QString>(this);
    connect(watcher,&QFutureWatcher<QString>::finished,this,[this,watcher,ssid]{
        const QString error=watcher->result();
        watcher->deleteLater();
        if(error.isEmpty())notify(ssid,tr("Connecting to the network..."));
        else showMessage(ssid,error,MessageKind::Page);
        emit changed();
    });
    watcher->setFuture(QtConcurrent::run([ssid,passphrase]{
        QString error;
        return xmb::connect(ssid,passphrase,&error)?QString():(error.isEmpty()?QStringLiteral("Could not join the network."):error);
    }));
}
void Shell::activateWifi(const Entry& entry) {
    if(entry.action==Action::WifiConnect) {
        wifiPendingSsid_=entry.value;
        emit requestJellyfinFieldEdit(QStringLiteral("wifi:passphrase"),tr("Wi-Fi Passphrase"),QString(),true);
        return;
    }
    auto* watcher=new QFutureWatcher<QPair<QVector<WifiNetwork>,QString>>(this);
    connect(watcher,&QFutureWatcher<QPair<QVector<WifiNetwork>,QString>>::finished,this,[this,watcher]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(!result.second.isEmpty()) {
            showMessage(tr("Wi-Fi Networks"),result.second,MessageKind::Page);
        } else if(result.first.isEmpty()) {
            showMessage(tr("Wi-Fi Networks"),tr("No wireless networks were found."),MessageKind::Page);
        } else {
            if(pages_.size()>=32)return;
            Page page;page.title=tr("Wi-Fi Networks");
            for(const auto& net:result.first) {
                Entry row;
                row.id=QStringLiteral("wifi:")+net.ssid;row.title=net.ssid;
                row.action=canJoinFromPad(net)?Action::WifiConnect:Action::Information;
                row.value=net.ssid;
                row.detail=net.connected?tr("Connected")
                    :QStringLiteral("%1% (%2)").arg(net.signalQuality).arg(net.auth);
                page.entries.push_back(std::move(row));
            }
            pages_.push_back(std::move(page));
        }
        emit changed();
    });
    watcher->setFuture(QtConcurrent::run([]{
        QString error;const auto nets=xmb::listNetworks(&error);
        return qMakePair(nets,error);
    }));
    emit changed();
}
}  // namespace xmb

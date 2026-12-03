#include "shell.h"
#include "assets.h"
#include "pending_installers.h"
#include "installer_panel.h"
#include "archive_extract.h"
#include "hydra_catalogue_cache.h"
#include "rawg_artwork.h"
#include "diagnostics.h"
#include <QBuffer>
#include <QDateTime>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QElapsedTimer>
#include <QPointer>
#include <QProcess>
#include <QTimer>
#include <QRegularExpression>
#include <QSaveFile>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace xmb {

QVector<QPair<QString,QString>> gameLibraryRoots();
QString pendingDestinationName(const QString& title) {
    QString name=title; name.replace(QRegularExpression(QStringLiteral(R"([<>:"/\\|?*])")),QStringLiteral("_"));
    name=name.trimmed(); while(name.endsWith(QLatin1Char('.')))name.chop(1);
    return name.isEmpty()?QStringLiteral("Pending Game"):name.left(120);
}
Entry pendingRow(const QString& id,const QString& title,Action action,const QString& value={}) {
    Entry row; row.id=id; row.title=title; row.action=action; row.value=value;
    row.texture=QStringLiteral("game_tex_default_ps3"); row.container=QStringLiteral("explore_plugin_full"); return row;
}
bool parseHelperProtocol(const QByteArray& bytes,QString& status,QString& message,QVector<qint64>& processIds,QString& creationTime,QStringList& creationTimes) {
    if(bytes.size()>64*1024)return false;
    const auto lines=bytes.split('\n'); QByteArray line;
    for(auto it=lines.crbegin();it!=lines.crend();++it)if(!it->trimmed().isEmpty()){line=it->trimmed();break;}
    const auto doc=QJsonDocument::fromJson(line); if(!doc.isObject())return false;
    const auto object=doc.object(); status=object.value(QStringLiteral("status")).toString(); message=object.value(QStringLiteral("message")).toString().left(1024);
    static const QSet<QString> allowed{QStringLiteral("exited"),QStringLiteral("nonzero"),QStringLiteral("no-window"),QStringLiteral("process-still-running"),QStringLiteral("timeout"),QStringLiteral("helper-failed")};
    if((!allowed.contains(status) && status!=QStringLiteral("manual-review")) || !object.value(QStringLiteral("processIds")).isArray() || !object.value(QStringLiteral("processIdentities")).isArray())return false;
    for(const auto value:object.value(QStringLiteral("processIds")).toArray())if(value.isDouble() && value.toDouble()>0)processIds.append(qint64(value.toDouble()));
    for(const auto value:object.value(QStringLiteral("processIdentities")).toArray()) {
        const auto identity=value.toObject();
        const QJsonValue pidValue=identity.value(QStringLiteral("pid"));
        const QJsonValue timeValue=identity.value(QStringLiteral("creationTime"));
        if(!pidValue.isDouble()) continue;
        // creationTime is a FILETIME (100ns ticks), which exceeds double's exact
        // integer range; read the lossless decimal string the helper emits. A
        // JSON number would drop the low bits and never match processIdentityAlive.
        const QString time=timeValue.isString()?timeValue.toString():QString();
        if(time.isEmpty()) continue;
        const qint64 pid=qint64(pidValue.toDouble());
        const int index=processIds.indexOf(pid);
        if(index>=0){while(creationTimes.size()<=index)creationTimes.append(QString()); creationTimes[index]=time; if(index==0)creationTime=time;}
    }
    if(processIds.size()!=creationTimes.size() && status!=QStringLiteral("manual-review"))return false;
    return true;
}
bool processIdentityAlive(qint64 pid,const QString& creationTime) {
#ifdef Q_OS_WIN
    if(pid<=0)return false;
    HANDLE handle=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,DWORD(pid)); if(!handle)return false;
    FILETIME created{},exited{},kernel{},user{}; const bool ok=GetProcessTimes(handle,&created,&exited,&kernel,&user)!=FALSE; CloseHandle(handle);
    if(!ok || creationTime.isEmpty())return false;
    ULARGE_INTEGER value{}; value.LowPart=created.dwLowDateTime; value.HighPart=created.dwHighDateTime;
    return QString::number(qint64(value.QuadPart))==creationTime;
#else
    Q_UNUSED(pid); Q_UNUSED(creationTime); return false;
#endif
}
QString processCreationTime(qint64 pid) {
#ifdef Q_OS_WIN
    HANDLE handle=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,DWORD(pid)); if(!handle)return {};
    FILETIME created{},exited{},kernel{},user{}; const bool ok=GetProcessTimes(handle,&created,&exited,&kernel,&user)!=FALSE; CloseHandle(handle);
    if(!ok)return {};
    ULARGE_INTEGER value{}; value.LowPart=created.dwLowDateTime; value.HighPart=created.dwHighDateTime; return QString::number(qint64(value.QuadPart));
#else
    Q_UNUSED(pid); return {};
#endif
}

// The visible installer run (the Installing panel). Everything the panel shows comes from this record, and every field is
// either observed (process state, log, folder size) or unset.
struct Shell::InstallerRun {
    QString id,title,installer,destination,libraryRoot,logPath;
    QPointer<QProcess> process;
    qint64 pid=0; quint64 startTime=0;
    QElapsedTimer clock;
    qint64 elapsedAtExitMs=0;
    QTimer timer;
    installerpanel::InnoLogTracker tracker;
    qint64 logOffset=0; bool logAvailable=false;
    installerpanel::CloseEscalation escalation;
    bool askPending=false,confirmShown=false;
    QString confirmText;
    qint64 bytes=-1; bool bytesLower=false; bool scanning=false; qint64 lastScanMs=-1000000;
    bool exited=false,crashed=false; int exitCode=0;
    installerpanel::Outcome outcome=installerpanel::Outcome::Succeeded;
    QString resultText,closeNote;
};
bool Shell::installerRunning() const { return installerRun_ && !installerRun_->exited; }

void Shell::openPendingInstallers() {
    const QString registryPath=QDir(dataDirectory_).filePath(QStringLiteral("pending-installers.json"));
    QVector<PendingInstaller> entries; QString error;
    if(!PendingInstallerRegistry::load(registryPath,entries,error)) {
        const QString quarantine=registryPath+QStringLiteral(".corrupt-")+QUuid::createUuid().toString(QUuid::Id128);
        if(QFile::rename(registryPath,quarantine)) { entries.clear(); error.clear(); }
        else { showMessage(tr("Pending Installers"),error,MessageKind::Page); emit changed(); return; }
    }
    bool registryChanged=false;
    for(auto& entry:entries) if(entry.status==QStringLiteral("launching")) {
        bool live=processIdentityAlive(entry.helperPid,entry.helperCreationTime);
        if(!live) for(int i=0;i<entry.retainedProcessIds.size() && i<entry.retainedProcessCreationTimes.size();++i) if(processIdentityAlive(entry.retainedProcessIds[i],entry.retainedProcessCreationTimes[i])) { live=true; break; }
        if(!live) { entry.status=QStringLiteral("launch-failed"); entry.error=tr("The recorded helper process tree is no longer running; verify the destination before retrying."); registryChanged=true; }
    }
    if(registryChanged) { QString saveError; PendingInstallerRegistry::upsert(registryPath,entries.first(),saveError); for(int i=1;i<entries.size();++i)PendingInstallerRegistry::upsert(registryPath,entries[i],saveError); }
    // Reconcile manifests left by a crash or injected registry-write failure.
    for(const auto& root:configuredGameLibraryRoots()) {
        const QDir pendingRoot(QDir(root).filePath(QStringLiteral("XMB Games/Pending Installers")));
        for(const auto& dir:pendingRoot.entryInfoList(QDir::Dirs|QDir::NoDotAndDotDot|QDir::NoSymLinks)) {
            QFile manifest(QDir(dir.absoluteFilePath()).filePath(QStringLiteral(".xmb-pending-recovery.json")));
            if(!manifest.open(QIODevice::ReadOnly))continue;
            const auto o=QJsonDocument::fromJson(manifest.readAll()).object(); PendingInstaller recovered;
            recovered.id=o.value("id").toString(); recovered.title=o.value("title").toString(); recovered.installerPath=o.value("installer").toString(); recovered.archivePath=o.value("archive").toString(); recovered.libraryRoot=o.value("libraryRoot").toString(); recovered.status=QStringLiteral("unavailable");
            const QString manifestRoot=dir.canonicalFilePath(); const QString libraryRoot=QDir(recovered.libraryRoot).canonicalPath();
            const QString expectedPending=QDir(libraryRoot).filePath(QStringLiteral("Pending Installers/")+recovered.id);
            const QString expectedArchive=QDir(libraryRoot).filePath(QStringLiteral("Download Archives/")+recovered.id);
            const QString archiveParent=QDir(QFileInfo(recovered.archivePath).absolutePath()).canonicalPath();
            const QString installer=QFileInfo(recovered.installerPath).canonicalFilePath();
            if(recovered.id.isEmpty() || manifestRoot.isEmpty() || libraryRoot.isEmpty() ||
               QDir(expectedPending).canonicalPath().compare(manifestRoot,Qt::CaseInsensitive)!=0 ||
               QDir(expectedArchive).canonicalPath().compare(archiveParent,Qt::CaseInsensitive)!=0 ||
               installer.isEmpty() || !installer.startsWith(manifestRoot+QLatin1Char('/'),Qt::CaseInsensitive))continue;
            QString hash; if(recovered.id.isEmpty() || !sha256File(recovered.installerPath,&hash,&error))continue; recovered.sha256=hash;
            QString ignored; PendingInstallerRegistry::upsert(registryPath,recovered,ignored);
        }
    }
    PendingInstallerRegistry::load(registryPath,entries,error);
    Page page; page.title=tr("Pending Installers");
    for(const auto& pending:entries) {
        Entry row=pendingRow(QStringLiteral("pending:")+pending.id,pending.title,Action::PendingInstaller,pending.id);
        row.detail=pending.status==QStringLiteral("pending")?tr("Not installed"):(installerRun_ && !installerRun_->exited && installerRun_->id==pending.id)?tr("Installing"):pending.status;
        row.setting=QDir::toNativeSeparators(pending.installerPath)+QStringLiteral("\n")+
            tr("Select to inspect the exact installer and destination before installing.");
        page.entries.append(std::move(row));
    }
    if(page.entries.isEmpty())page.entries.append(pendingRow(QStringLiteral("pending:none"),tr("No pending installers"),Action::Unavailable));
    pages_.push_back(std::move(page)); emit changed();
}

void Shell::openPendingInstaller(const QString& id) {
    QVector<PendingInstaller> entries; QString error;
    if(!PendingInstallerRegistry::load(QDir(dataDirectory_).filePath(QStringLiteral("pending-installers.json")),entries,error)) { showMessage(tr("Pending Installers"),error,MessageKind::Page); emit changed(); return; }
    const auto it=std::find_if(entries.cbegin(),entries.cend(),[&](const auto& e){return e.id==id;});
    if(it==entries.cend())return;
    if(installerRun_ && installerRun_->id==id && !installerRun_->exited){openInstallerPanel();return;}
    Page page; page.title=it->title;
    Entry status=pendingRow(QStringLiteral("pending:")+id+QStringLiteral(":status"),tr("Installer"),Action::Unavailable);
    status.detail=tr("Exact executable: %1").arg(QDir::toNativeSeparators(it->installerPath));
    status.setting=tr("SHA-256: %1\nDestination must be confirmed before launch.").arg(it->sha256);
    if(!it->error.isEmpty())status.setting+=QStringLiteral("\n")+it->error;
    page.entries.append(std::move(status));
    page.entries.append(pendingRow(QStringLiteral("pending:")+id+QStringLiteral(":folder"),tr("Open Download Folder"),Action::Unavailable));
    page.entries.append(pendingRow(QStringLiteral("pending:")+id+QStringLiteral(":verify"),tr("Verify Installation"),Action::VerifyPendingInstaller,id));
    for(const auto& root:gameLibraryRoots()) {
        const QString destination=QDir(root.second).filePath(QStringLiteral("XMB Games/")+pendingDestinationName(it->title));
        // The installer's own window, tracked, with the Installing panel (the default); then the unattended helper path.
        Entry visible=pendingRow(QStringLiteral("pending:")+id+QStringLiteral(":install-visible:")+root.second,tr("Install (show installer) in %1").arg(QDir::toNativeSeparators(destination)),Action::InstallPendingInstallerVisible,id+QLatin1Char('|')+destination);
        visible.setting=tr("Opens the real installer window so you can use it, and shows an Installing panel here with its progress and a Close option.");
        page.entries.append(std::move(visible));
        Entry install=pendingRow(QStringLiteral("pending:")+id+QStringLiteral(":install:")+root.second,tr("Install (silent) in %1").arg(QDir::toNativeSeparators(destination)),Action::InstallPendingInstaller,id+QLatin1Char('|')+destination);
        page.entries.append(std::move(install));
    }
    pages_.push_back(std::move(page)); emit changed();
}

void Shell::verifyPendingInstaller(const QString& id,const QString& executable) {
    const QString registry=QDir(dataDirectory_).filePath(QStringLiteral("pending-installers.json"));
    QVector<PendingInstaller> entries; QString error;
    if(!PendingInstallerRegistry::load(registry,entries,error)){showMessage(tr("Verify Installation"),error,MessageKind::Page);emit changed();return;}
    const auto it=std::find_if(entries.cbegin(),entries.cend(),[&](const auto& e){return e.id==id;});
    if(it==entries.cend() || it->destination.isEmpty()){showMessage(tr("Verify Installation"),tr("No recorded destination is available yet."),MessageKind::Page);emit changed();return;}
    if(verifyAndRegisterPendingInstaller(registry,appRegistryPath(),*it,&error,executable)){refreshContent();showMessage(tr("Verify Installation"),tr("The installed game was registered."),MessageKind::Page);}
    else if(executable.isEmpty() && error.contains(QStringLiteral("More than one"))) {
        const QStringList candidates=findGameExecutables(it->destination); Page chooser; chooser.title=tr("Choose Game Executable");
        for(const auto& candidate:candidates) chooser.entries.append(pendingRow(QStringLiteral("pending:choose:")+id+QLatin1Char(':' )+candidate,QFileInfo(candidate).fileName(),Action::VerifyPendingInstaller,id+QLatin1Char('|')+candidate));
        if(chooser.entries.isEmpty()) chooser.entries.append(pendingRow(QStringLiteral("pending:none"),tr("No executable found"),Action::Unavailable));
        pages_.push_back(std::move(chooser));
    } else showMessage(tr("Verify Installation"),error.isEmpty()?tr("The destination is not complete."):error,MessageKind::Page);
    emit changed();
}

void Shell::installPendingInstaller(const QString& id,const QString& destination) {
    if (activePendingInstallerIds_.contains(id)) {
        showMessage(assets_.text("explore_plugin_full","msg_install",tr("Install")),tr("This installer is already running; use Verify Installation after it exits."),MessageKind::Page);
        emit changed();
        return;
    }
    QVector<PendingInstaller> entries; QString error;
    const QString registry=QDir(dataDirectory_).filePath(QStringLiteral("pending-installers.json"));
    if(!PendingInstallerRegistry::load(registry,entries,error)){showMessage(tr("Pending Installers"),error,MessageKind::Page);emit changed();return;}
    const auto it=std::find_if(entries.begin(),entries.end(),[&](const auto& e){return e.id==id;});
    if(it==entries.end())return;
    if(it->status==QStringLiteral("launching") || it->status==QStringLiteral("process-still-running") || it->status==QStringLiteral("timeout") || it->status==QStringLiteral("manual-review")) {
        showMessage(assets_.text("explore_plugin_full","msg_install",tr("Install")),tr("This installer is already recorded as running; use Verify Installation after confirming its destination."),MessageKind::Page);
        emit changed();
        return;
    }
    QString hash; QString validation;
    if(!sha256File(it->installerPath,&hash,&validation) || hash.compare(it->sha256,Qt::CaseInsensitive)!=0) {
        showMessage(assets_.text("explore_plugin_full","msg_install",tr("Install")),tr("The installer changed since it was downloaded. It will not be launched."),MessageKind::Page);emit changed();return;
    }
    const QString canonical=QFileInfo(it->installerPath).canonicalFilePath();
    if(canonical.isEmpty() || !QDir::isAbsolutePath(destination) || QFileInfo(destination).isSymLink()) {
        showMessage(assets_.text("explore_plugin_full","msg_install",tr("Install")),tr("The installer or destination could not be verified."),MessageKind::Page);emit changed();return;
    }
    showConfirm(tr("Install %1?").arg(it->title),tr("Executable:\n%1\n\nDestination:\n%2").arg(QDir::toNativeSeparators(canonical),QDir::toNativeSeparators(destination)),[this,id,canonical,destination]{
        // Re-read and revalidate after the confirmation dialog: the source may
        // have been replaced while the user was deciding.
        const QString registry=QDir(dataDirectory_).filePath(QStringLiteral("pending-installers.json"));
        QVector<PendingInstaller> latest; QString validationError;
        if(!PendingInstallerRegistry::load(registry,latest,validationError)) { showMessage(assets_.text("explore_plugin_full","msg_install",tr("Install")),validationError,MessageKind::Page); emit changed(); return; }
        const auto current=std::find_if(latest.begin(),latest.end(),[&](const auto& e){return e.id==id;});
        QString currentHash;
        const QString currentCanonical=current==latest.end()?QString{}:QFileInfo(current->installerPath).canonicalFilePath();
        const QString libraryRoot=current==latest.end()?QString{}:current->libraryRoot;
        if(current==latest.end() || currentCanonical!=canonical ||
           canonicalInstallDestination(libraryRoot,destination,&validationError).isEmpty() || QFileInfo(destination).exists() ||
           !sha256File(currentCanonical,&currentHash,&validationError) || currentHash.compare(current->sha256,Qt::CaseInsensitive)!=0) {
            showMessage(assets_.text("explore_plugin_full","msg_install",tr("Install")),tr("The installer or destination changed after confirmation. Nothing was launched."),MessageKind::Page); emit changed(); return;
        }
        const QString helper=QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("repack-install.ps1"));
        if(!QFileInfo(helper).isFile()){showMessage(assets_.text("explore_plugin_full","msg_install",tr("Install")),tr("The packaged installer helper is missing."),MessageKind::Page);emit changed();return;}
        auto* process=new QProcess(this);
        connect(process, qOverload<int,QProcess::ExitStatus>(&QProcess::finished), this, [this,process,id](int, QProcess::ExitStatus exitStatus){
            const QString registry=QDir(dataDirectory_).filePath(QStringLiteral("pending-installers.json"));
            QVector<PendingInstaller> current; QString registryError;
            QString helperStatus,helperMessage,creationTime; QVector<qint64> processIds; QStringList creationTimes;
            const QByteArray helperOutput=process->readAllStandardOutput();
            const bool protocolOk=parseHelperProtocol(helperOutput,helperStatus,helperMessage,processIds,creationTime,creationTimes);
            if(PendingInstallerRegistry::load(registry,current,registryError)) {
                const auto found=std::find_if(current.begin(),current.end(),[&](const auto& e){return e.id==id;});
                if(found!=current.end()) {
                    found->helperPid=processIds.isEmpty()?0:processIds.first(); found->helperCreationTime=creationTime; found->retainedProcessIds=processIds; found->retainedProcessCreationTimes=creationTimes;
                    if(!protocolOk || exitStatus!=QProcess::NormalExit) {
                        found->status=QStringLiteral("helper-failed"); found->error=protocolOk?helperMessage:QStringLiteral("Helper returned malformed JSON protocol."); PendingInstallerRegistry::upsert(registry,*found,registryError);
                    } else if(helperStatus==QStringLiteral("exited")) {
                        QString verifyError;
                        if(!verifyAndRegisterPendingInstaller(registry,appRegistryPath(),*found,&verifyError)) { found->status=QStringLiteral("helper-exited-needs-verification"); found->error=verifyError; PendingInstallerRegistry::upsert(registry,*found,registryError); }
                    } else if(helperStatus==QStringLiteral("process-still-running") || helperStatus==QStringLiteral("timeout")) {
                        found->status=helperStatus; found->error=helperMessage; PendingInstallerRegistry::upsert(registry,*found,registryError);
                    } else { found->status=helperStatus==QStringLiteral("nonzero")||helperStatus==QStringLiteral("no-window")||helperStatus==QStringLiteral("manual-review")?helperStatus:QStringLiteral("helper-failed"); found->error=helperMessage; PendingInstallerRegistry::upsert(registry,*found,registryError); }
                }
            }
            const QString text=protocolOk?tr("Installer helper result: %1; %2").arg(helperStatus,helperMessage):tr("Installer helper returned an invalid result protocol.");
            notify(tr("Pending Installers"),text); process->deleteLater(); Q_UNUSED(id); emit changed();
            activePendingInstallerIds_.remove(id);
        });
        // Use one explicitly quoted PowerShell command: this preserves
        // canonical paths containing spaces through PowerShell's second
        // command-line parser.
        const auto psLiteral=[](const QString& value){QString escaped=value;escaped.replace(QLatin1Char('\''),QStringLiteral("''"));return QStringLiteral("'")+escaped+QStringLiteral("'");};
        const QString command=QStringLiteral("& %1 -Setup %2 -InstallDir %3").arg(psLiteral(helper),psLiteral(canonical),psLiteral(destination));
        QStringList args={QStringLiteral("-NoProfile"),QStringLiteral("-ExecutionPolicy"),QStringLiteral("Bypass"),QStringLiteral("-Command"),command};
        process->start(QStringLiteral("powershell.exe"),args);
        if(!process->waitForStarted(3000)){
            current->destination=destination; current->status=QStringLiteral("launch-failed"); current->error=process->errorString(); QString saveError; PendingInstallerRegistry::upsert(registry,*current,saveError);
            showMessage(assets_.text("explore_plugin_full","msg_install",tr("Install")),tr("Could not start the packaged installer helper."),MessageKind::Page);process->deleteLater();
        } else {
            current->destination=destination; current->status=QStringLiteral("launching"); current->helperPid=process->processId(); current->helperCreationTime=processCreationTime(current->helperPid);
            if(current->helperPid<=0 || current->helperCreationTime.isEmpty() || !PendingInstallerRegistry::upsert(registry,*current,validationError)) {
                process->kill(); process->deleteLater();
                showMessage(assets_.text("explore_plugin_full","msg_install",tr("Install")),tr("The installer helper started but its durable process identity could not be recorded."),MessageKind::Page); emit changed(); return;
            }
            activePendingInstallerIds_.insert(id);
        }
    });
}
// ---- Visible installer: the real installer as a tracked window plus the Installing panel -----------------------------
// The installer is started directly (never through repack-install.ps1 and never with /VERYSILENT), so its own window is
// on screen and usable. /LOG gives the XMB a file to read. Nothing here launches by itself: the entry point is a row,
// and the confirm box names the exact executable, its SHA-256 and the destination.
void Shell::installPendingInstallerVisible(const QString& id,const QString& destination) {
    if(installerRunning()) {
        showMessage(assets_.text("explore_plugin_full","msg_install",tr("Install")),tr("An installer is already running. Wait for it to finish or close it first."),MessageKind::Page);
        emit changed();
        return;
    }
    if(activePendingInstallerIds_.contains(id)) {
        showMessage(assets_.text("explore_plugin_full","msg_install",tr("Install")),tr("This installer is already running; use Verify Installation after it exits."),MessageKind::Page);
        emit changed();
        return;
    }
    QVector<PendingInstaller> entries; QString error;
    const QString registry=QDir(dataDirectory_).filePath(QStringLiteral("pending-installers.json"));
    if(!PendingInstallerRegistry::load(registry,entries,error)){showMessage(tr("Pending Installers"),error,MessageKind::Page);emit changed();return;}
    const auto it=std::find_if(entries.begin(),entries.end(),[&](const auto& e){return e.id==id;});
    if(it==entries.end())return;
    if(it->status==QStringLiteral("launching") || it->status==QStringLiteral("process-still-running") || it->status==QStringLiteral("timeout") || it->status==QStringLiteral("manual-review")) {
        showMessage(assets_.text("explore_plugin_full","msg_install",tr("Install")),tr("This installer is already recorded as running; use Verify Installation after confirming its destination."),MessageKind::Page);
        emit changed();
        return;
    }
    QString hash; QString validation;
    if(!sha256File(it->installerPath,&hash,&validation) || hash.compare(it->sha256,Qt::CaseInsensitive)!=0) {
        showMessage(assets_.text("explore_plugin_full","msg_install",tr("Install")),tr("The installer changed since it was downloaded. It will not be launched."),MessageKind::Page);emit changed();return;
    }
    const QString canonical=QFileInfo(it->installerPath).canonicalFilePath();
    if(canonical.isEmpty() || !QDir::isAbsolutePath(destination) || QFileInfo(destination).isSymLink()) {
        showMessage(assets_.text("explore_plugin_full","msg_install",tr("Install")),tr("The installer or destination could not be verified."),MessageKind::Page);emit changed();return;
    }
    if(QFileInfo::exists(destination)) {
        // Never reused and never deleted: a folder here may be a finished or a half-finished install.
        showMessage(assets_.text("explore_plugin_full","msg_install",tr("Install")),tr("The destination already exists:\n%1\n\nIt is never deleted or reused. If it is a half-finished install, remove or rename it yourself, then try again.").arg(QDir::toNativeSeparators(destination)),MessageKind::Page);
        emit changed();
        return;
    }
    // The box wraps at spaces and elides long unbroken tokens, so the full hash is shown in groups of eight.
    QString groupedHash; for(int i=0;i<it->sha256.size();i+=8){if(i)groupedHash+=QLatin1Char(' ');groupedHash+=it->sha256.mid(i,8);}
    showConfirm(tr("Install %1?").arg(it->title),
        tr("Executable:\n%1\n\nSHA-256:\n%2\n\nDestination:\n%3\n\nThe installer's own window opens. You can use it, or close it from here.")
            .arg(QDir::toNativeSeparators(canonical),groupedHash,QDir::toNativeSeparators(destination)),
        [this,id,canonical,destination]{
        // Re-read and revalidate after the confirmation: the source may have been replaced while the owner was deciding.
        const QString registry=QDir(dataDirectory_).filePath(QStringLiteral("pending-installers.json"));
        QVector<PendingInstaller> latest; QString validationError;
        if(!PendingInstallerRegistry::load(registry,latest,validationError)) { showMessage(assets_.text("explore_plugin_full","msg_install",tr("Install")),validationError,MessageKind::Page); emit changed(); return; }
        const auto current=std::find_if(latest.begin(),latest.end(),[&](const auto& e){return e.id==id;});
        QString currentHash;
        const QString currentCanonical=current==latest.end()?QString{}:QFileInfo(current->installerPath).canonicalFilePath();
        const QString libraryRoot=current==latest.end()?QString{}:current->libraryRoot;
        if(current==latest.end() || currentCanonical!=canonical ||
           canonicalInstallDestination(libraryRoot,destination,&validationError).isEmpty() || QFileInfo(destination).exists() ||
           !sha256File(currentCanonical,&currentHash,&validationError) || currentHash.compare(current->sha256,Qt::CaseInsensitive)!=0) {
            showMessage(assets_.text("explore_plugin_full","msg_install",tr("Install")),tr("The installer or destination changed after confirmation. Nothing was launched."),MessageKind::Page); emit changed(); return;
        }
        startVisibleInstaller(id,canonical,destination);
    });
}

void Shell::startVisibleInstaller(const QString& id,const QString& canonical,const QString& destination) {
    const QString registry=QDir(dataDirectory_).filePath(QStringLiteral("pending-installers.json"));
    QVector<PendingInstaller> entries; QString error;
    if(!PendingInstallerRegistry::load(registry,entries,error)){showMessage(assets_.text("explore_plugin_full","msg_install",tr("Install")),error,MessageKind::Page);emit changed();return;}
    const auto current=std::find_if(entries.begin(),entries.end(),[&](const auto& e){return e.id==id;});
    if(current==entries.end())return;
    const QString logDir=QDir(dataDirectory_).filePath(QStringLiteral("installer-logs"));
    QDir().mkpath(logDir);
    QString safeId=id; safeId.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9._-]")),QStringLiteral("_"));
    const QString logPath=QDir(logDir).filePath(safeId.left(60)+QLatin1Char('-')+QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"))+QStringLiteral(".log"));

    auto run=std::make_shared<InstallerRun>();
    run->id=id; run->title=current->title; run->installer=canonical; run->destination=destination; run->libraryRoot=current->libraryRoot; run->logPath=logPath;
    auto* process=new QProcess(this);
    run->process=process;
    process->setProgram(canonical);
    process->setWorkingDirectory(QFileInfo(canonical).absolutePath());
    process->setProcessChannelMode(QProcess::ForwardedChannels);
    // Inno parses /DIR="..." itself, so the command line is given verbatim (Qt's argument quoting would escape the quotes).
    // No /VERYSILENT and no /SUPPRESSMSGBOXES: the installer's wizard and message boxes are meant to be seen.
#ifdef Q_OS_WIN
    process->setNativeArguments(QStringLiteral("/DIR=\"%1\" /LANG=en /NORESTART /SP- /LOG=\"%2\"").arg(QDir::toNativeSeparators(destination),QDir::toNativeSeparators(logPath)));
#else
    process->setArguments({QStringLiteral("/DIR=")+destination,QStringLiteral("/LANG=en"),QStringLiteral("/NORESTART"),QStringLiteral("/SP-"),QStringLiteral("/LOG=")+logPath});
#endif
    connect(process,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this,process,weak=std::weak_ptr<InstallerRun>(run)](int code,QProcess::ExitStatus status){
        const auto finished=weak.lock();
        process->deleteLater();
        if(finished && finished==installerRun_ && !finished->exited)installerFinished(code,status==QProcess::CrashExit);
    });
    process->start();
    if(!process->waitForStarted(4000)) {
        current->destination=destination; current->status=QStringLiteral("launch-failed"); current->error=process->errorString();
        QString saveError; PendingInstallerRegistry::upsert(registry,*current,saveError);
        showMessage(assets_.text("explore_plugin_full","msg_install",tr("Install")),tr("The installer could not be started.\n%1").arg(process->errorString()),MessageKind::Page);
        process->deleteLater(); emit changed(); return;
    }
    run->pid=process->processId();
    const QString creation=processCreationTime(run->pid);
    run->startTime=creation.toULongLong();
    current->destination=destination; current->status=QStringLiteral("launching"); current->error.clear();
    current->helperPid=run->pid; current->helperCreationTime=creation; current->retainedProcessIds.clear(); current->retainedProcessCreationTimes.clear();
    QString saveError;
    if(run->pid<=0 || creation.isEmpty() || !PendingInstallerRegistry::upsert(registry,*current,saveError)) {
        process->kill();
        showMessage(assets_.text("explore_plugin_full","msg_install",tr("Install")),tr("The installer started but its durable process identity could not be recorded."),MessageKind::Page); emit changed(); return;
    }
    run->clock.start();
    installerRun_=run;
    activePendingInstallerIds_.insert(id);
    activity_.start();
    run->timer.setInterval(500);
    connect(&run->timer,&QTimer::timeout,this,[this]{installerTick();});
    run->timer.start();
    qInfo().noquote()<<"installer: started"<<canonical<<"pid="+QString::number(run->pid)<<"destination="+destination<<"log="+logPath<<"(visible, tracked)";
    openInstallerPanel();
}

void Shell::openInstallerPanel() {
    if(!installerRun_)return;
    for(const auto& page:pages_)if(page.installer){refreshInstallerPanel(true);return;}
    if(pages_.size()>=32)return;
    Page page; page.title=tr("Installing %1").arg(installerRun_->title); page.installer=true; page.identity=++pageIdentityCounter_;
    pages_.push_back(std::move(page));
    refreshInstallerPanel(true);
}

void Shell::pollInstallerLog() {
    const auto run=installerRun_;
    if(!run)return;
    QFile file(run->logPath);
    if(!file.open(QIODevice::ReadOnly))return;
    run->logAvailable=true;
    if(file.size()<run->logOffset){run->tracker.reset();run->logOffset=0;}
    if(!file.seek(run->logOffset))return;
    const QByteArray bytes=file.read(512*1024);
    run->logOffset+=bytes.size();
    run->tracker.feed(bytes);
}

void Shell::refreshInstallerPanel(bool rebuild) {
    const auto run=installerRun_;
    if(!run)return;
    Page* page=nullptr;
    for(auto& candidate:pages_)if(candidate.installer){page=&candidate;break;}
    if(!page)return;
    using namespace installerpanel;
    QVector<Entry> rows;
    const auto row=[&](const QString& key,const QString& title,const QString& detail,Action action=Action::Unavailable,const QString& value={},const QString& setting={}) {
        Entry entry=pendingRow(QStringLiteral("installer:")+key,title,action,value);
        entry.detail=detail; entry.setting=setting; rows.append(std::move(entry));
    };
    const auto info=[&](const QString& key,const QString& label,const QString& value) {
        Entry entry=pendingRow(QStringLiteral("installer:")+key,label+QStringLiteral(": ")+value,Action::Unavailable);
        rows.append(std::move(entry));
    };
    const QString destination=QDir::toNativeSeparators(run->destination);
    const QString logPath=QDir::toNativeSeparators(run->logPath);
    if(!run->exited) {
        StatusInputs in;
        in.running=true; in.elapsedMs=run->clock.elapsed(); in.bytesWritten=run->bytes; in.bytesLowerBound=run->bytesLower;
        in.logAvailable=run->logAvailable; in.log=run->tracker.state();
        in.closeRequested=run->escalation.closeRequested();
        in.awaitingForceConfirm=run->escalation.stage()==CloseEscalation::Stage::AwaitingConfirm;
        in.terminating=run->escalation.stage()==CloseEscalation::Stage::Terminating;
        const StatusView view=deriveStatus(in);
        page->title=tr("Installing %1").arg(run->title);
        row(QStringLiteral("close"),tr("Close Installer"),tr("Asks it to close; you are asked before it is forced"),Action::InstallerClose);
        info(QStringLiteral("status"),assets_.text("explore_plugin_full","msg_status",tr("Status")),view.headline);
        for(const auto& line:view.lines)info(QStringLiteral("line:")+line.label,line.label,line.value);
        info(QStringLiteral("destination"),tr("Destination"),destination);
        info(QStringLiteral("log"),tr("Log file"),logPath);
        if(!run->closeNote.isEmpty())info(QStringLiteral("note"),assets_.text("hknw_plugin","msg_close",tr("Close")),run->closeNote);
        if(run->escalation.stage()==CloseEscalation::Stage::TerminateFailed)
            info(QStringLiteral("stuck"),tr("Still running"),tr("The installer did not end after it was force closed. Nothing else was done."));
    } else {
        page->title=run->title;
        QString headline;
        switch(run->outcome) {
        case Outcome::Succeeded:headline=tr("Installer finished");break;
        case Outcome::ExitedUnverified:headline=tr("Installer finished, not verified");break;
        case Outcome::Failed:headline=tr("Installer failed (exit code %1)").arg(run->exitCode);break;
        case Outcome::Crashed:headline=tr("Installer crashed");break;
        case Outcome::Cancelled:headline=tr("Installer closed");break;
        }
        if(run->outcome==Outcome::Succeeded || run->outcome==Outcome::ExitedUnverified)
            row(QStringLiteral("register"),tr("Register Installed Game"),tr("Looks for the game executable in the destination"),Action::VerifyPendingInstaller,run->id+QLatin1Char('|'));
        row(QStringLiteral("result"),tr("Result: %1").arg(headline),run->resultText);
        info(QStringLiteral("elapsed"),tr("Elapsed"),formatElapsed(run->elapsedAtExitMs));
        if(run->bytes>=0)info(QStringLiteral("written"),tr("Written to destination"),(run->bytesLower?tr("at least "):QString())+formatBytes(run->bytes));
        info(QStringLiteral("destination"),tr("Destination"),destination);
        info(QStringLiteral("log"),tr("Log file"),run->logAvailable?logPath:tr("%1 (not written)").arg(logPath));
    }
    const bool shapeChanged=rows.size()!=page->entries.size() || rebuild;
    page->entries=rows;
    if(shapeChanged)page->selection=qBound(0,page->selection,qMax(0,int(rows.size())-1));
    if(!pages_.isEmpty() && pages_.last().installer)emit changed();
}

void Shell::installerTick() {
    const auto run=installerRun_;
    if(!run || run->exited)return;
    pollInstallerLog();
    const bool alive=run->process && run->process->state()!=QProcess::NotRunning;
    const qint64 now=run->clock.elapsed();
    // The destination's size, measured off the UI thread, one scan at a time; an unreadable folder stays unknown.
    if(!run->scanning && now-run->lastScanMs>=2000) {
        run->scanning=true; run->lastScanMs=now;
        auto* watcher=new QFutureWatcher<QPair<qint64,bool>>(this);
        connect(watcher,&QFutureWatcher<QPair<qint64,bool>>::finished,this,[watcher,weak=std::weak_ptr<InstallerRun>(run)]{
            const auto result=watcher->result();
            watcher->deleteLater();
            if(const auto live=weak.lock()){live->scanning=false;live->bytes=result.first;live->bytesLower=result.second;}
        });
        const QString dest=run->destination;
        watcher->setFuture(QtConcurrent::run([dest]{bool lower=false;const qint64 bytes=installerpanel::directoryBytes(dest,300000,&lower);return QPair<qint64,bool>(bytes,lower);}));
    }
    const auto action=run->escalation.tick(now,alive);
    if(action==installerpanel::CloseEscalation::Action::AskForce)run->askPending=true;
    // The force-close question was dismissed without Yes: nothing was done, the installer simply keeps running.
    if(run->escalation.stage()==installerpanel::CloseEscalation::Stage::AwaitingConfirm && run->confirmShown && message_!=run->confirmText) {
        run->escalation.declineForce(); run->confirmShown=false; run->askPending=false;
        run->closeNote=tr("Force close declined; the installer is still running.");
    }
    if(run->askPending && message_.isEmpty()) {
        run->askPending=false; run->confirmShown=true;
        showConfirm(tr("Force close the installer?"),
            tr("The installer did not close when asked.\n\nForce closing it may leave a half-finished install in:\n%1\n\nThat folder is not deleted.").arg(QDir::toNativeSeparators(run->destination)),
            [this]{installerForceConfirmed();});
        run->confirmText=message_;
    }
    refreshInstallerPanel(false);
}

void Shell::installerClosePressed() {
    const auto run=installerRun_;
    if(!run || run->exited)return;
    using Action=installerpanel::CloseEscalation::Action;
    const auto action=run->escalation.requestClose(run->clock.elapsed());
    if(action==Action::SendClose) {
        const auto tree=installerpanel::installerTree(steamquit::snapshotProcesses(),quint32(run->pid),run->startTime);
        const int posted=steamquit::postCloseToProcesses(tree,false);
        run->closeNote=posted>0?tr("Asked the installer to close; waiting for its answer."):tr("The installer has no window to close yet; waiting.");
        qInfo().noquote()<<"installer: polite close"<<"processes="+QString::number(tree.size())<<"windows="+QString::number(posted);
    } else if(action==Action::AskForce)run->askPending=true;
    refreshInstallerPanel(true);
}

void Shell::installerForceConfirmed() {
    const auto run=installerRun_;
    if(!run || run->exited)return;
    if(run->escalation.confirmForce(run->clock.elapsed())!=installerpanel::CloseEscalation::Action::Terminate)return;
    run->confirmShown=false;
    const auto tree=installerpanel::installerTree(steamquit::snapshotProcesses(),quint32(run->pid),run->startTime);
    const int ended=steamquit::terminateProcesses(tree);
    run->closeNote=tr("Force closing the installer. Files already written are left in place.");
    qInfo().noquote()<<"installer: force close confirmed"<<"processes="+QString::number(tree.size())<<"terminated="+QString::number(ended);
    refreshInstallerPanel(true);
}

void Shell::installerFinished(int code,bool crashed) {
    const auto run=installerRun_;
    if(!run || run->exited)return;
    using namespace installerpanel;
    pollInstallerLog();
    run->elapsedAtExitMs=run->clock.elapsed();
    run->timer.stop();
    run->exited=true; run->exitCode=code; run->crashed=crashed;
    run->escalation.processExited();
    if(!message_.isEmpty() && message_==run->confirmText)clearMessage();
    bool lower=false;
    run->bytes=directoryBytes(run->destination,300000,&lower); run->bytesLower=lower;
    ExitInputs in;
    in.exitCode=code; in.crashed=crashed; in.destinationHasFiles=directoryHasFiles(run->destination);
    in.closeRequested=run->escalation.closeRequested(); in.forced=run->escalation.forced();
    in.logAvailable=run->logAvailable; in.log=run->tracker.state();
    run->outcome=classifyExit(in);
    run->resultText=outcomeText(run->outcome,in,QDir::toNativeSeparators(run->destination),QDir::toNativeSeparators(run->logPath),run->bytes);
    qInfo().noquote()<<"installer: exited code="+QString::number(code)<<(crashed?"crashed":"normal")<<"outcome="+QString::number(int(run->outcome))
        <<"files="+QString::number(in.destinationHasFiles?1:0)<<"closeRequested="+QString::number(in.closeRequested?1:0)<<"forced="+QString::number(in.forced?1:0);
    // The registry mirrors what was observed. A cancelled run returns the row to pending; nothing is deleted.
    const QString registry=QDir(dataDirectory_).filePath(QStringLiteral("pending-installers.json"));
    QVector<PendingInstaller> entries; QString registryError;
    if(PendingInstallerRegistry::load(registry,entries,registryError)) {
        const auto found=std::find_if(entries.begin(),entries.end(),[&](const auto& e){return e.id==run->id;});
        if(found!=entries.end()) {
            found->helperPid=0; found->helperCreationTime.clear(); found->retainedProcessIds.clear(); found->retainedProcessCreationTimes.clear();
            switch(run->outcome) {
            case Outcome::Succeeded:
            case Outcome::ExitedUnverified:
                found->status=QStringLiteral("helper-exited-needs-verification"); found->error=run->resultText.left(1024); break;
            case Outcome::Failed:
            case Outcome::Crashed:
                found->status=QStringLiteral("nonzero"); found->error=run->resultText.left(1024); break;
            case Outcome::Cancelled:
                found->status=QStringLiteral("pending"); found->error.clear(); found->destination.clear(); break;
            }
            PendingInstallerRegistry::upsert(registry,*found,registryError);
        }
    }
    activePendingInstallerIds_.remove(run->id);
    activity_.start();
    const QString headline=run->outcome==Outcome::Succeeded?tr("Installer finished"):run->outcome==Outcome::Cancelled?tr("Installer closed"):
        run->outcome==Outcome::ExitedUnverified?tr("Installer finished, not verified"):tr("Installer failed");
    notify(tr("Pending Installers"),headline+QStringLiteral(": ")+run->title);
    refreshInstallerPanel(true);
    for(auto& page:pages_)if(page.installer){page.selection=0;break;}
    // The result as a page, once, if the owner is looking at the panel and nothing else is on screen; otherwise the notice stands.
    if(!pages_.isEmpty() && pages_.last().installer && message_.isEmpty())showMessage(tr("Installer"),run->resultText,MessageKind::Page);
    emit changed();
}

namespace {
QString releaseId(const QString& source,const QString& title) {
    return QStringLiteral("release:item:")+source+QLatin1Char(':')+
        QString::fromLatin1(QCryptographicHash::hash(title.toUtf8(),QCryptographicHash::Sha256).toHex());
}
Entry releaseRow(const QString& id,const QString& title,Action action,const QString& value={}) {
    Entry entry;
    entry.id=id;entry.title=title;entry.action=action;entry.value=value;
    entry.container=QStringLiteral("explore_plugin_full");
    entry.texture=action==Action::ReleaseDownload?QStringLiteral("game_tex_default_ps3"):QStringLiteral("item_tex_plain_folder");
    entry.source=QStringLiteral("native");
    return entry;
}
QString coverUrl(const IndexedRelease& release) {
    for(const char* key:{"artwork","thumbnail","cover","image","poster","cover_url","image_url"}) {
        const auto value=release.raw.value(QLatin1String(key));
        const QString url=value.isObject()?value.toObject().value(QStringLiteral("url")).toString():value.toString();
        if(!url.isEmpty())return url;
    }
    return {};
}
QImage readCover(const QByteArray& bytes) {
    QBuffer buffer;buffer.setData(bytes);buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    const QSize size=reader.size();
    if(size.isEmpty() || size.width()>8192 || size.height()>8192)return {};
    reader.setScaledSize(size.scaled(512,512,Qt::KeepAspectRatio));
    return reader.read();
}
QImage fetchCover(const QUrl& url,const QString& path) {
    QImage cached(path);
    if(!cached.isNull())return cached;
    if(url.scheme()!=QLatin1String("https") && url.scheme()!=QLatin1String("http"))return {};
    QNetworkAccessManager network;
    QNetworkRequest request(url);request.setTransferTimeout(15000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::NoLessSafeRedirectPolicy);
    auto* reply=network.get(request);
    QEventLoop loop;
    QObject::connect(reply,&QNetworkReply::finished,&loop,&QEventLoop::quit);
    QByteArray bytes;
    QObject::connect(reply,&QNetworkReply::readyRead,&loop,[&]{
        bytes+=reply->readAll();
        if(bytes.size()>8*1024*1024)reply->abort();
    });
    loop.exec();
    if(reply->error()!=QNetworkReply::NoError)return {};
    bytes+=reply->readAll();
    if(bytes.size()>8*1024*1024)return {};
    QImage image=readCover(bytes);
    if(!image.isNull()) {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QSaveFile file(path);
        if(file.open(QIODevice::WriteOnly) && image.save(&file,"PNG"))file.commit();
    }
    return image;
}
QString gameSearchKey(const QString& title) {
    return title.normalized(QString::NormalizationForm_KC).simplified().toCaseFolded();
}
QString coverCachePath(const QString& url,const QString& cacheRoot) {
    return cacheRoot+QLatin1Char('/')+QStringLiteral("hot-")+
        QString::fromLatin1(QCryptographicHash::hash(url.toUtf8(),QCryptographicHash::Sha256).toHex().left(16))+QStringLiteral(".png");
}
// Fetch each game's cover into the same cache the browse page uses, keyed by its list
// position. Online Browse and search share this so a search result carries its box art the
// moment the row lands instead of waiting for a second round-trip.
QHash<int,QImage> fetchCovers(const QVector<GameResult>& games,const QString& cacheRoot) {
    QHash<int,QImage> covers;
    for(int i=0;i<games.size();++i) {
        const QString url=games[i].coverUrl;
        if(url.isEmpty())continue;
        const QImage image=fetchCover(QUrl(url),coverCachePath(url,cacheRoot));
        if(!image.isNull())covers.insert(i,image);
    }
    return covers;
}
// The local cache path `fetchCover` wrote for a URL, or empty when the cover could not be
// cached. Used to surface game art behind the source list without a second network round-trip.
QString cachedCoverPath(const QString& url,const QString& cacheRoot) {
    if(url.isEmpty())return {};
    const QString path=coverCachePath(url,cacheRoot);
    if(!QFileInfo::exists(path)) {
        const QImage image=fetchCover(QUrl(url),path);
        if(image.isNull())return {};
    }
    return path;
}

GameResult importedGame(const ReleaseSource& source,const IndexedRelease& release) {
    GameResult game;
    game.name=release.raw.value(QStringLiteral("gameTitle")).toString().trimmed();
    if(game.name.isEmpty())game.name=release.raw.value(QStringLiteral("name")).toString().trimmed();
    if(game.name.isEmpty())game.name=release.title;
    const QString cover=coverUrl(release);
    if(!cover.isEmpty())game.coverUrl=source.url.resolved(QUrl(cover)).toString();
    QSet<QString> multipart, seen;
    for(const auto& mirror:release.mirrors)
        if(mirror.parts.size()>1)
            for(const auto& part:mirror.parts)multipart.insert(part.uri);
    const auto add=[&](const Download& download,const QString& host) {
        if(download.kind!=QLatin1String("direct") && download.kind!=QLatin1String("magnet"))return;
        if(download.uri.isEmpty() || multipart.contains(download.uri) || seen.contains(download.uri) || game.options.size()>=24)return;
        seen.insert(download.uri);
        GameSourceOption option;
        option.source=source.name;
        option.sourceSlug=source.slug;
        option.sourceUrl=source.url.toString();
        option.releaseTitle=release.title;
        option.fileSize=release.sizeLabel;
        option.mirror=host.isEmpty()?QUrl(download.uri).host():host;
        if(option.mirror.isEmpty() && download.kind==QLatin1String("magnet"))option.mirror=QObject::tr("Magnet");
        option.downloads={download};
        game.options.append(std::move(option));
    };
    for(const auto& mirror:release.mirrors)
        if(mirror.parts.size()==1)add(mirror.parts.first(),mirror.host);
    for(const auto& download:release.downloads)add(download,{});
    return game;
}

QString optionCount(const GameResult& game) {
    QSet<QString> sources;
    for(const auto& option:game.options)sources.insert(option.source);
    if(sources.size()==1 && game.options.size()==1)return game.options.first().source;
    if(sources.size()>1)return QObject::tr("%n source(s)",nullptr,int(sources.size()));
    return QObject::tr("%n download option(s)",nullptr,int(game.options.size()));
}

QVector<Entry> downloadHubRows(const QVector<ReleaseSource>& sources) {
    Q_UNUSED(sources);
    QVector<Entry> rows;
    rows.append(releaseRow(QStringLiteral("game:search"),QObject::tr("Search Games"),Action::SearchGames));
    rows.append(releaseRow(QStringLiteral("game:browse"),QObject::tr("Popular Games"),Action::BrowseGames));
    rows.append(releaseRow(QStringLiteral("game:genres"),QObject::tr("Browse by Genre"),Action::BrowseGenres));
    rows.append(releaseRow(QStringLiteral("game:sources"),QObject::tr("Browse Sources"),Action::ReleaseFolder));
    return rows;
}

// Browse worker result: source-complete popular games. Covers are deliberately not part of
// first paint; they are fetched after the Store page is visible.
struct BrowseOutcome { QVector<GameResult> games; QHash<int,QImage> covers; QString error; };
struct HydraSourcesOutcome { QVector<HydraSource> sources; QString error; HydraFailure failure; };
// Source feed worker result: the games, the library's own error text and why the request failed.
struct HydraSourceOutcome { QVector<GameResult> games; QString error; HydraFailure failure; };
// A repeat can help only when the failure was transient. A refusal (HTTP 401/403) is the host's decision
// and an oversized feed stays oversized, so those pages get no Retry row; a rate limit says to wait and
// keeps a manual one. Nothing here ever retries on its own.
bool hydraRetryCanHelp(const HydraFailure& failure) {
    return failure.kind!=HydraFailureKind::Refused && failure.kind!=HydraFailureKind::TooLarge;
}
// The on-screen reason for a failed Hydra request, worded for the failure's category. Falls back to the
// library's own text for timeouts, 5xx and anything unclassified, where Retry stays offered.
QString hydraFailureText(const HydraFailure& failure,const QString& libraryError,bool directory) {
    switch(failure.kind) {
    case HydraFailureKind::Refused:
        return directory?QObject::tr("The source directory blocks the app (HTTP %1)").arg(failure.status)
                        :QObject::tr("This source blocks the app (HTTP %1)").arg(failure.status);
    case HydraFailureKind::RateLimited:
        return directory?QObject::tr("The source directory is rate limiting requests; try again later")
                        :QObject::tr("The source is rate limiting requests; try again later");
    case HydraFailureKind::TooLarge:
        return directory?QObject::tr("Source directory too large for this device"):QObject::tr("Source too large for this device");
    default: return libraryError;
    }
}
// Lazy cross-source resolution worker result for one selected source-browsed game.
struct ResolveOutcome { GameResult game; QString error; };
// Browse-by-Genre list worker result: the grouped hot snapshot (reused by genre selection) and the
// ordered distinct-genre list with counts. No download source is resolved here.
struct GenresOutcome { QVector<PopularTitleGroup> groups; QVector<GenreGroup> genres; QString error; };
}

void Shell::refreshReleaseSources(const QUrl& importUrl) {
    const bool importing=!importUrl.isEmpty();
    if(importing && busy())return;
    if(importing)++releaseSourcesGeneration_;
    struct Result { QVector<ReleaseSource> sources; QHash<QString,QString> paths; QString error; };
    auto* watcher=new QFutureWatcher<Result>(this);
    connect(watcher,&QFutureWatcher<Result>::finished,this,[this,watcher,importing]{
        const auto result=watcher->result();watcher->deleteLater();
        releaseSources_=result.sources;releaseLocalPaths_=result.paths;
        rebuildReleaseSources();
        if(importing){busy_=false;status_.clear();busyProgress_=-1.;busySpinnerPhase_=-1.;}
        if(!result.error.isEmpty())showMessage(tr("Release Sources"),result.error,MessageKind::Page);
        else if(importing)showMessage(tr("Import Source"),tr("Source imported. Open its folder in Download Games to browse releases."),MessageKind::Page);
        if(!importing)refreshGameFeeds();
        emit changed();
    });
    const QString data=dataDirectory_;
    watcher->setFuture(QtConcurrent::run([data,importUrl,importing]{
        Preferences preferences(data);ReleaseSources store(data,preferences);Result result;
        if(importing)store.importSource(importUrl,&result.error);
        QString listError;result.sources=store.listSources(&listError);
        if(result.error.isEmpty())result.error=listError;
        if(qEnvironmentVariableIntValue("XMB_RELEASE_ART_STALE_FIXTURE")==1) {
            ReleaseSource fixture;fixture.slug=QStringLiteral("stale-art-fixture");fixture.name=QStringLiteral("Stale Art Fixture");
            fixture.url=QUrl(qEnvironmentVariable("XMB_RELEASE_ART_FIXTURE_SOURCE_URL"));
            IndexedRelease release;release.title=QStringLiteral("Delayed Cover Release");release.sizeLabel=QStringLiteral("1 GB");
            release.raw=QJsonObject{{QStringLiteral("artwork"),qEnvironmentVariable("XMB_RELEASE_ART_RED_URL")}};
            fixture.releases.append(std::move(release));result.sources.append(std::move(fixture));
        }
        for(const auto& source:result.sources)for(const auto& release:source.releases)
            result.paths.insert(releaseId(source.slug,release.title),store.downloadedPath(source.slug,release.title));
        return result;
    }));
    if(importing) {
        clearMessage();busy_=true;status_=tr("Importing source...");
        busyProgress_=-1.;busySpinnerPhase_=0.;busyClock_.start();emit changed();
    }
}
void Shell::refreshGameFeeds() {
    if(releaseFeedsRefreshing_ || releaseSources_.isEmpty() || diagnostics::safeMode())return;
    releaseFeedsRefreshing_=true;
    const auto generation=releaseSourcesGeneration_;
    auto* watcher=new QFutureWatcher<QVector<ReleaseSource>>(this);
    connect(watcher,&QFutureWatcher<QVector<ReleaseSource>>::finished,this,[this,watcher,generation]{
        auto sources=watcher->result();watcher->deleteLater();
        releaseFeedsRefreshing_=false;
        if(generation!=releaseSourcesGeneration_ || sources.isEmpty())return;
        releaseSources_=std::move(sources);
        rebuildReleaseSources();
        emit changed();
    });
    const QString data=dataDirectory_;
    watcher->setFuture(QtConcurrent::run([data]{
        Preferences prefs(data);
        ReleaseSources store(data,prefs);
        if(store.refreshSources()==0)return QVector<ReleaseSource>{};
        return store.listSources();
    }));
}

void Shell::rebuildReleaseSources() {
    for(auto& page:pages_)if(page.downloadHub) {
        const QString focus=page.entries.value(page.selection).id;
        page.entries=downloadHubRows(releaseSources_);
        page.selection=0;
        for(int i=0;i<page.entries.size();++i)
            if(page.entries[i].id==focus){page.selection=i;break;}
    }
    // The imported source folders no longer sit in the column: they are listed inside the Download Games
    // hub (openDownloadHub). This just keeps the hub folder's detail line honest about how many sources
    // are imported, so the column itself stays a fixed set of folders.
    for(auto& category:categories_)if(category.id==QLatin1String("game")) {
        for(auto& entry:category.entries)if(entry.action==Action::DownloadHub) {
            entry.detail=releaseSources_.isEmpty()?tr("Browse and import")
                :tr("%1 source%2").arg(releaseSources_.size()).arg(releaseSources_.size()==1?QString():QStringLiteral("s"));
        }
    }
}
void Shell::openReleaseSource(const QString& slug) {
    if(pages_.size()>=32)return;
    for(const auto& source:releaseSources_)if(source.slug==slug) {
        QVector<IndexedRelease> releases=source.releases;
        if(qEnvironmentVariableIntValue("XMB_RELEASE_ART_STALE_FIXTURE")==1 && !releases.isEmpty()) {
            const QString url=qEnvironmentVariable(releaseArtFixtureOpenCount_++==0
                ? "XMB_RELEASE_ART_RED_URL" : "XMB_RELEASE_ART_BLUE_URL");
            releases[0].raw.insert(QStringLiteral("artwork"),url);
        }
        Page page;page.title=source.name;page.identity=++pageIdentityCounter_;
        for(const auto& release:releases) {
            Entry entry=releaseRow(releaseId(slug,release.title),release.title,Action::ReleaseDownload,slug);
            entry.setting=release.title;entry.artwork=releaseArt_.value(entry.id);entry.iconSized=true;
            entry.rawgArtworkVisible=releaseRawgArt_.contains(entry.id);
            entry.artworkUrl=coverUrl(release);
            entry.detail=release.sizeLabel;
            const QString local=releaseLocalPaths_.value(entry.id);
            entry.fieldValue=local.isEmpty()?assets_.text("friendim_plugin","msg_download",tr("Download")):tr("Downloaded");
            if(!local.isEmpty())entry.detail=QDir::toNativeSeparators(local);
            page.entries.append(entry);
        }
        pages_.push_back(std::move(page));
        if(source.releases.isEmpty())showMessage(assets_.text("explore_plugin_full","msg_error_no_content",tr("There are no content items.")),MessageKind::Inline);
        for(int i=0;i<releases.size();++i)requestReleaseArt(pages_.last().entries[i],releases[i],source.url);
        emit changed();return;
    }
}
void Shell::requestReleaseArt(const Entry& entry,const IndexedRelease& release,const QUrl& sourceUrl) {
    if(!entry.artwork.isNull())return;
    if(!releaseArtwork_) {
        releaseArtwork_=std::make_unique<RawgArtwork>(QDir(dataDirectory_).filePath(QStringLiteral("cache/release-art")),this);
        connect(releaseArtwork_.get(),&RawgArtwork::ready,this,[this](const QString& id,const QString& title,const QString&,const QImage& image){
            const quint64 generation=releaseArtRequestGeneration_.value(id,0);
            if(generation==0 || releaseArtRequestResource_.value(id)!=QStringLiteral("rawg:")+title)return;
            releaseArt_.insert(id,image);
            releaseRawgArt_.insert(id);
            const quint64 identity=releaseArtPageIdentity_.value(id,0);
            for(auto& page:pages_)if(page.identity==identity)for(auto& row:page.entries)if(row.id==id){row.artwork=image;row.rawgArtworkVisible=true;}
            emit changed();
        });
    }
    const QString imageUrl=coverUrl(release);
    const quint64 pageIdentity=pages_.isEmpty()?0:pages_.last().identity;
    const quint64 previousPageIdentity=releaseArtPageIdentity_.value(entry.id,0);
    const QString resource=imageUrl.isEmpty()
        ? QStringLiteral("rawg:")+entry.title
        : sourceUrl.resolved(QUrl(imageUrl)).toString();
    if(releaseArtRequested_.contains(entry.id) && previousPageIdentity==pageIdentity &&
       releaseArtRequestResource_.value(entry.id)==resource)return;
    releaseArtRequested_.remove(entry.id);
    releaseArtPageIdentity_.insert(entry.id,pageIdentity);
    const quint64 generation=++releaseArtRequestCounter_;
    releaseArtRequestGeneration_.insert(entry.id,generation);
    releaseArtRequestResource_.insert(entry.id,resource);
    const auto fallback=[this,pageIdentity]{
        QVector<QPair<QString,QString>> targets;
        for(const auto& page:pages_)if(page.identity==pageIdentity)for(const auto& row:page.entries)
            if(row.action==Action::ReleaseDownload && row.artwork.isNull() && row.artworkUrl.isEmpty() && !releaseArtRequested_.contains(row.id)) {
                releaseArtPageIdentity_.insert(row.id,pageIdentity); targets.append(qMakePair(row.id,row.title));
                releaseArtRequestGeneration_.insert(row.id,++releaseArtRequestCounter_);
                releaseArtRequestResource_.insert(row.id,QStringLiteral("rawg:")+row.title);
            }
        releaseArtwork_->refresh(targets);
    };
    if(imageUrl.isEmpty()){fallback();return;}
    releaseArtRequested_.insert(entry.id);
    const QString cache=QDir(dataDirectory_).filePath(QStringLiteral("cache/release-covers/")+
        QString::fromLatin1(QCryptographicHash::hash((entry.id+imageUrl).toUtf8(),QCryptographicHash::Sha256).toHex())+QStringLiteral(".png"));
    auto* watcher=new QFutureWatcher<QImage>(this);
    connect(watcher,&QFutureWatcher<QImage>::finished,this,[this,watcher,id=entry.id,pageIdentity,generation,resource,fallback]{
        const QImage image=watcher->result();watcher->deleteLater();
        if(releaseArtRequestGeneration_.value(id,0)!=generation || releaseArtRequestResource_.value(id)!=resource)return;
        releaseArtRequested_.remove(id);
        if(image.isNull()) {
            for(auto& page:pages_)if(page.identity==pageIdentity)for(auto& row:page.entries)if(row.id==id)row.artworkUrl.clear();
            fallback();return;
        }
        releaseArt_.insert(id,image);
        for(auto& page:pages_)if(page.identity==pageIdentity)for(auto& row:page.entries)if(row.id==id)row.artwork=image;
        emit changed();
    });
    watcher->setFuture(QtConcurrent::run([url=sourceUrl.resolved(QUrl(imageUrl)),cache]{return fetchCover(url,cache);}));
}
void Shell::activateRelease(const Entry& entry) {
    for(const auto& source:releaseSources_) {
        if(source.slug!=entry.value)continue;
        for(const auto& release:source.releases)
            if(release.title==entry.setting) {
                openGameSources(importedGame(source,release));
                return;
            }
    }
    showMessage(tr("Release Sources"),tr("This release is no longer in the feed. Go back and open the source again."),MessageKind::Page);
}

void Shell::openDownloadManager() {
    if(pages_.size()>=32)return;
    Page page;page.title=tr("Download Manager");
    Entry entry=releaseRow(QStringLiteral("debrid:token"),tr("Real-Debrid API Key"),Action::DebridToken);
    entry.fieldValue=preferences_.value(QStringLiteral("debrid/realDebridToken")).toString().isEmpty()?tr("Not set"):QStringLiteral("********");
    entry.detail=tr("Enter a replacement API key, or clear the field to remove it. Stored for this profile; never shown in plain text.");
    page.entries.append(entry);
    Entry solver=releaseRow(QStringLiteral("flaresolverr:url"),tr("FlareSolverr Address"),Action::FlareSolverrUrl);
    solver.fieldValue=preferences_.value(QStringLiteral("debrid/flareSolverrUrl")).toString();
    if(solver.fieldValue.isEmpty())solver.fieldValue=tr("Not set");
    solver.detail=tr("Base URL of a local FlareSolverr instance, e.g. http://localhost:8191. Used to fetch sources behind Cloudflare bot protection.");
    page.entries.append(solver);
    pages_.push_back(std::move(page));emit changed();
}
void Shell::editDebridToken() {
    // An empty, masked editor never exposes the existing token to the view or its capture diagnostics.
    emit requestJellyfinFieldEdit(QStringLiteral("debrid:token"),tr("Real-Debrid API Key"),{},true);
}
void Shell::saveDebridToken(const QString& token) {
    if(!preferences_.setValue(QStringLiteral("debrid/realDebridToken"),token.trimmed()))return;
    for(auto& page:pages_)for(auto& row:page.entries)if(row.id==QStringLiteral("debrid:token"))
        row.fieldValue=token.trimmed().isEmpty()?tr("Not set"):QStringLiteral("********");
    setupRefresh();emit changed();
}
void Shell::editFlareSolverrUrl() {
    emit requestJellyfinFieldEdit(QStringLiteral("flaresolverr:url"),tr("FlareSolverr Address"),
                                  preferences_.value(QStringLiteral("debrid/flareSolverrUrl")).toString(),false);
}
void Shell::saveFlareSolverrUrl(const QString& url) {
    if(!preferences_.setValue(QStringLiteral("debrid/flareSolverrUrl"),url.trimmed()))return;
    const QString shown=url.trimmed().isEmpty()?tr("Not set"):url.trimmed();
    for(auto& page:pages_)for(auto& row:page.entries)if(row.id==QStringLiteral("flaresolverr:url"))row.fieldValue=shown;
    setupRefresh();emit changed();
}
void Shell::openGameSearch(const QString& scope) {
    if(!scope.isEmpty()) {
        emit requestJellyfinFieldEdit(QStringLiteral("game:search:")+scope,tr("Search Games"),{},false);
        return;
    }
    if(pages_.size()>=32)return;
    Page page;page.title=tr("Search Games");
    page.entries.append(releaseRow(QStringLiteral("game:scope:online"),tr("Hydra library"),Action::SearchGames,QStringLiteral("online")));
    pages_.push_back(std::move(page));
    emit changed();
}
void Shell::openDownloadHub() {
    if(pages_.size()>=32)return;
    Page page;page.title=tr("Download Games");page.downloadHub=true;
    page.entries=downloadHubRows(releaseSources_);
    if(qEnvironmentVariableIntValue("XMB_RELEASE_ART_STALE_FIXTURE")==1)
        page.entries.append(releaseRow(QStringLiteral("release:stale-art-fixture"),QStringLiteral("Stale Art Fixture"),Action::ReleaseFolder,QStringLiteral("stale-art-fixture")));
    pages_.push_back(std::move(page));
    refreshGameFeeds();
    emit changed();
}

void Shell::openHydraSources() {
    if(busy() || pages_.size()>=32)return;
    const quint64 generation=++hydraPageGeneration_;
    busy_=true; status_=tr("Loading Hydra sources..."); busyProgress_=-1.; busySpinnerPhase_=0.; busyClock_.start();
    auto* watcher=new QFutureWatcher<HydraSourcesOutcome>(this);
    const int depth=pages_.size();
    connect(watcher,&QFutureWatcher<HydraSourcesOutcome>::finished,this,[this,watcher,generation,depth]{
        const auto result=watcher->result(); watcher->deleteLater();
        if(generation!=hydraPageGeneration_)return;
        busy_=false;status_.clear();busyProgress_=-1.;busySpinnerPhase_=-1.;
        if(pages_.size()!=depth)return;
        Page page; page.title=tr("Browse Sources"); page.identity=++pageIdentityCounter_; page.hydraRetryKind=1; page.hydraRequest=generation;
        if(!result.error.isEmpty()) {
            const bool retry=hydraRetryCanHelp(result.failure);
            Entry row=releaseRow(QStringLiteral("hydra:sources:error"),tr("Could not load Hydra sources"),retry?Action::GameRetry:Action::Unavailable);
            row.detail=hydraFailureText(result.failure,result.error,true); row.disabled=!retry; page.entries.append(std::move(row));
        }
        else if(result.sources.isEmpty())page.entries.append(releaseRow(QStringLiteral("hydra:sources:empty"),tr("No Hydra sources available."),Action::Unavailable));
        // The health note remembers how each feed behaved last time: working feeds sort first and a feed
        // known to refuse the app (or too large for it) is dimmed with the reason. It stays openable, and
        // a refusal is asked again at most once a day, so a source that recovers comes back.
        SourceHealth health(SourceHealth::defaultPath());health.load();
        const qint64 now=QDateTime::currentSecsSinceEpoch();
        for(const auto& source:health.ordered(result.sources,now)) {
            Entry row=releaseRow(QStringLiteral("hydra:source:")+source.url.toString(),source.title,Action::ReleaseFolder,source.url.toString());
            row.detail=source.gamesCount>0?tr("%n game(s)",nullptr,source.gamesCount):tr("Open source feed");
            switch(health.standing(source.url,now)) {
            case SourceHealth::Standing::Blocked: row.detail=tr("Blocks the app");row.disabled=true;break;
            case SourceHealth::Standing::LikelyBlocked: row.detail=tr("May block the app");row.disabled=true;break;
            case SourceHealth::Standing::TooLarge: row.detail=tr("Too large for this device");row.disabled=true;break;
            default: break;
            }
            page.entries.append(std::move(row));
        }
        page.hydraRetryUrl.clear(); page.hydraRetryName.clear();
        pages_.push_back(std::move(page)); emit changed();
    });
    const QString solver=preferences_.value(QStringLiteral("debrid/flareSolverrUrl")).toString().trimmed();
    watcher->setFuture(QtConcurrent::run([solver]{ HydraSourcesOutcome result; HydraLibrary(solver).listSources(&result.sources,&result.error,&result.failure); return result; }));
    emit changed();
}

void Shell::openHydraSource(const QString& sourceIndex,const QString& sourceName) {
    if(busy() || pages_.size()>=32)return;
    const quint64 generation=++hydraPageGeneration_; const int depth=pages_.size();
    const QUrl url(sourceIndex); busy_=true;status_=tr("Loading source feed...");busyProgress_=-1.;busySpinnerPhase_=0.;busyClock_.start();
    auto* watcher=new QFutureWatcher<HydraSourceOutcome>(this);
    connect(watcher,&QFutureWatcher<HydraSourceOutcome>::finished,this,[this,watcher,generation,depth,url,sourceName]{
        const auto result=watcher->result();watcher->deleteLater();
        if(generation!=hydraPageGeneration_)return;
        busy_=false;status_.clear();busyProgress_=-1.;busySpinnerPhase_=-1.;
        if(pages_.size()!=depth)return;
        Page page;page.title=sourceName.isEmpty()?(url.fileName().isEmpty()?tr("Hydra Source"):url.fileName()):sourceName;page.identity=++pageIdentityCounter_;page.hydraRetryKind=2;page.hydraRetryUrl=url.toString();page.hydraRetryName=sourceName;page.downloadResults=result.games;
        for(int i=0;i<page.downloadResults.size();++i) { const auto& game=page.downloadResults[i]; Entry row=releaseRow(QStringLiteral("game:result:")+QString::number(i),game.name,Action::GameSearchResult,QString::number(i)); row.detail=optionCount(game);row.gameTile=true;page.entries.append(std::move(row)); }
        if(page.entries.isEmpty())page.entries.append(releaseRow(QStringLiteral("hydra:source:empty"),tr("No games in this source."),Action::Unavailable));
        if(!result.error.isEmpty()) {
            const bool retry=hydraRetryCanHelp(result.failure);
            Entry row=releaseRow(QStringLiteral("hydra:source:error"),tr("Source unavailable"),retry?Action::GameRetry:Action::Unavailable);
            row.detail=hydraFailureText(result.failure,result.error,false);row.disabled=!retry;page.entries.append(std::move(row));
        }
        pages_.push_back(std::move(page));emit changed();
    });
    const QString solver=preferences_.value(QStringLiteral("debrid/flareSolverrUrl")).toString().trimmed();
    watcher->setFuture(QtConcurrent::run([url,sourceName,solver]{
        HydraLibrary library(solver);HydraSource source;source.title=sourceName;source.url=url;HydraSourceOutcome outcome;
        // Opening a source only fetches and parses its index. Cross-source choices are resolved
        // lazily for the selected game at the Download action, never eagerly for every row. The health
        // note keeps a recent refusal from being asked again within a day and records this outcome.
        SourceHealth health(SourceHealth::defaultPath());health.load();
        bool fromNote=false;
        library.browseSourceNoted(source,&outcome.games,&outcome.error,&outcome.failure,&health,QDateTime::currentSecsSinceEpoch(),&fromNote);
        if(!fromNote)health.save();
        return outcome;
    })); emit changed();
}

QString Shell::hydraCatalogueCacheDir() const {
    // Opt-in per-profile ranked-catalogue cache: OFF by default (no settings UI yet), so the value
    // is only ever true after an external edit or a future control. The active profile scopes the
    // directory; before any profile is selected it resolves to the reserved "local" scope.
    return hydraCatalogueCacheDirectory(dataDirectory_, preferences_.activeProfile(),
                                        preferences_.value(QStringLiteral("hydra/catalogueCache")).toBool());
}

void Shell::openBrowseGames(bool forceRefresh) {
    if(busy() || pages_.size()>=32)return;
    const quint64 generation=++hydraPageGeneration_; const int depth=pages_.size();
    busy_=true;status_=tr("Loading popular games...");busyProgress_=-1.;busySpinnerPhase_=0.;busyClock_.start();
    // An explicit Retry forces a live refresh (skips the cached read); the fresh snapshot is still
    // written back, so the next ordinary open reads it instead of replaying the prior success.
    const QString cacheDir=hydraCatalogueCacheDir();
    auto* watcher=new QFutureWatcher<BrowseOutcome>(this);
    connect(watcher,&QFutureWatcher<BrowseOutcome>::finished,this,[this,watcher,generation,depth]{
        const auto result=watcher->result();watcher->deleteLater();
        if(generation!=hydraPageGeneration_)return;
        busy_=false;status_.clear();busyProgress_=-1.;busySpinnerPhase_=-1.;
        if(pages_.size()!=depth)return;
        Page page;page.title=tr("Popular Games");page.identity=++pageIdentityCounter_;page.hydraRetryKind=3;page.downloadResults=result.games;
        for(int i=0;i<page.downloadResults.size() && i<100;++i) {
            const auto& game=page.downloadResults[i]; Entry row=releaseRow(QStringLiteral("game:result:")+QString::number(i),game.name,Action::GameSearchResult,QString::number(i));
            row.detail=optionCount(game);row.fieldValue=game.options.isEmpty()?QString{}:game.options.first().fileSize;row.gameTile=true;row.artwork=result.covers.value(i);row.artworkUrl=game.coverUrl;page.entries.append(std::move(row));
        }
        if(page.entries.isEmpty()) { Entry row=releaseRow(QStringLiteral("game:error"),result.error.isEmpty()?tr("No popular games are downloadable right now."):tr("Could not load popular games"),result.error.isEmpty()?Action::Unavailable:Action::GameRetry);row.detail=result.error;page.entries.append(std::move(row)); }
        pages_.push_back(std::move(page));emit changed();
    });
    const QString solver=preferences_.value(QStringLiteral("debrid/flareSolverrUrl")).toString().trimmed();
    watcher->setFuture(QtConcurrent::run([solver,cacheDir,forceRefresh]{BrowseOutcome result;HydraLibrary(solver,cacheDir).popularGames(&result.games,&result.error,forceRefresh);return result;}));
    emit changed();
}

void Shell::openBrowseGenres(bool forceRefresh) {
    if(busy() || pages_.size()>=32)return;
    const quint64 generation=++hydraPageGeneration_; const int depth=pages_.size();
    busy_=true;status_=tr("Loading genres...");busyProgress_=-1.;busySpinnerPhase_=0.;busyClock_.start();
    // The genre list shares the same ranked snapshot as Popular Games; Retry skips the cached read
    // but still writes the fresh snapshot back.
    const QString cacheDir=hydraCatalogueCacheDir();
    auto* watcher=new QFutureWatcher<GenresOutcome>(this);
    connect(watcher,&QFutureWatcher<GenresOutcome>::finished,this,[this,watcher,generation,depth]{
        const auto result=watcher->result();watcher->deleteLater();
        if(generation!=hydraPageGeneration_)return;
        busy_=false;status_.clear();busyProgress_=-1.;busySpinnerPhase_=-1.;
        if(pages_.size()!=depth)return;
        genreGroups_=result.groups;
        Page page;page.title=tr("Browse by Genre");page.identity=++pageIdentityCounter_;page.hydraRetryKind=5;
        if(!result.error.isEmpty()) { Entry row=releaseRow(QStringLiteral("game:genres:error"),tr("Could not load genres"),Action::GameRetry);row.detail=result.error;page.entries.append(std::move(row)); }
        else if(result.genres.isEmpty())page.entries.append(releaseRow(QStringLiteral("game:genres:empty"),tr("No genres are available right now."),Action::Unavailable));
        for(const auto& genre:result.genres) {
            Entry row=releaseRow(QStringLiteral("game:genre:")+genre.name,genre.name,Action::GameGenrePick,genre.name);
            row.detail=tr("%n game(s)",nullptr,genre.count);
            page.entries.append(std::move(row));
        }
        pages_.push_back(std::move(page));emit changed();
    });
    const QString solver=preferences_.value(QStringLiteral("debrid/flareSolverrUrl")).toString().trimmed();
    watcher->setFuture(QtConcurrent::run([solver,cacheDir,forceRefresh]{ GenresOutcome result; QVector<PopularTitle> titles; if(HydraLibrary(solver,cacheDir).popularTitles(&titles,&result.error,forceRefresh)){ result.groups=groupPopularTitles(titles); result.genres=groupGenres(result.groups); } return result; }));
    emit changed();
}

void Shell::openGenre(const QString& genre) {
    if(busy() || pages_.size()>=32 || genreGroups_.isEmpty())return;
    const quint64 generation=++hydraPageGeneration_; const int depth=pages_.size();
    busy_=true;status_=tr("Loading %1 games...").arg(genre);busyProgress_=-1.;busySpinnerPhase_=0.;busyClock_.start();
    auto* watcher=new QFutureWatcher<BrowseOutcome>(this);
    connect(watcher,&QFutureWatcher<BrowseOutcome>::finished,this,[this,watcher,generation,depth,genre]{
        const auto result=watcher->result();watcher->deleteLater();
        if(generation!=hydraPageGeneration_)return;
        busy_=false;status_.clear();busyProgress_=-1.;busySpinnerPhase_=-1.;
        if(pages_.size()!=depth)return;
        // The results page is the popular catalogue filtered to one genre: the title makes that
        // subset explicit instead of claiming a whole-library genre browse.
        Page page;page.title=tr("Popular Games: %1").arg(genre);page.identity=++pageIdentityCounter_;page.hydraRetryKind=6;page.hydraRetryName=genre;page.downloadResults=result.games;
        for(int i=0;i<page.downloadResults.size() && i<100;++i) {
            const auto& game=page.downloadResults[i]; Entry row=releaseRow(QStringLiteral("game:result:")+QString::number(i),game.name,Action::GameSearchResult,QString::number(i));
            row.detail=optionCount(game);row.fieldValue=game.options.isEmpty()?QString{}:game.options.first().fileSize;row.gameTile=true;row.artwork=result.covers.value(i);row.artworkUrl=game.coverUrl;page.entries.append(std::move(row));
        }
        if(page.entries.isEmpty()) { Entry row=releaseRow(QStringLiteral("game:error"),result.error.isEmpty()?tr("No %1 games are downloadable right now.").arg(genre):tr("Could not load %1 games").arg(genre),result.error.isEmpty()?Action::Unavailable:Action::GameRetry);row.detail=result.error;page.entries.append(std::move(row)); }
        pages_.push_back(std::move(page));emit changed();
    });
    const QVector<PopularTitleGroup> groups=genreGroups_;
    const QString solver=preferences_.value(QStringLiteral("debrid/flareSolverrUrl")).toString().trimmed();
    watcher->setFuture(QtConcurrent::run([groups,genre,solver]{ BrowseOutcome result; HydraLibrary(solver).popularGames(groups,genre,&result.games,&result.error); return result; }));
    emit changed();
}

void Shell::retryHydraPage() {
    if(pages_.isEmpty() || busy())return;
    const Page page=pages_.last();
    if(page.hydraRetryKind<=0)return;
    pages_.removeLast(); ++hydraPageGeneration_;
    if(page.hydraRetryKind==1)openHydraSources();
    else if(page.hydraRetryKind==2)openHydraSource(page.hydraRetryUrl,page.hydraRetryName);
    else if(page.hydraRetryKind==3)openBrowseGames(/*forceRefresh=*/true);
    else if(page.hydraRetryKind==4)runGameSearch(page.hydraRetryQuery,QStringLiteral("online"));
    else if(page.hydraRetryKind==5)openBrowseGenres(/*forceRefresh=*/true);
    else if(page.hydraRetryKind==6)openGenre(page.hydraRetryName);
}

void Shell::runGameSearch(const QString& query,const QString& scope) {
    const QString term=query.trimmed();
    if(term.isEmpty() || busy() || pages_.size()>=32)return;
    const bool online=scope==QLatin1String("online");
    if(!online)return;
    busy_=true;status_=tr("Searching games...");
    busyProgress_=-1.;busySpinnerPhase_=0.;busyClock_.start();
    auto* watcher=new QFutureWatcher<BrowseOutcome>(this);
    const auto depth=pages_.size();
    const auto generation=++hydraPageGeneration_;
    connect(watcher,&QFutureWatcher<BrowseOutcome>::finished,this,[this,watcher,term,depth,generation]{
        auto result=watcher->result();watcher->deleteLater();
        if(generation!=hydraPageGeneration_)return;
        busy_=false;status_.clear();busyProgress_=-1.;busySpinnerPhase_=-1.;
        if(pages_.size()==depth && depth<32) {
            Page page;page.title=tr("Search: %1").arg(term);page.hydraRetryKind=4;page.hydraRetryQuery=term;
            page.downloadResults=std::move(result.games);
            const int shown=qMin(100,page.downloadResults.size());
            for(int i=0;i<shown;++i) {
                const auto& game=page.downloadResults[i];
                const QString index=QString::number(i);
                Entry entry=releaseRow(QStringLiteral("game:result:")+index,game.name,Action::GameSearchResult,index);
                entry.detail=optionCount(game);
                entry.gameTile=true;
                entry.artwork=result.covers.value(i);
                entry.artworkUrl=game.coverUrl;
                page.entries.append(std::move(entry));
            }
            if(shown==0)page.entries.append(releaseRow(QStringLiteral("game:empty"),tr("No games found for \"%1\"").arg(term),Action::Unavailable));
            if(!result.error.isEmpty()) {
                auto error=releaseRow(QStringLiteral("game:error"),tr("Online Browse unavailable"),Action::GameRetry);
                error.detail=result.error;
                page.entries.append(std::move(error));
            }
            pages_.push_back(std::move(page));
        }
        emit changed();
    });
    const QVector<ReleaseSource> sources;
    const QString cache=QDir(dataDirectory_).filePath(QStringLiteral("cache/release-art"));
    const QString solver=preferences_.value(QStringLiteral("debrid/flareSolverrUrl")).toString().trimmed();
    watcher->setFuture(QtConcurrent::run([term,online,sources,cache,solver]{
        BrowseOutcome result;
        QHash<QString,int> indexes;
        const auto add=[&](GameResult game) {
            if(game.options.isEmpty())return;
            const QString key=gameSearchKey(game.name);
            if(key.isEmpty())return;
            const auto found=indexes.constFind(key);
            if(found!=indexes.cend()) {
                auto& existing=result.games[*found];
                if(existing.coverUrl.isEmpty())existing.coverUrl=game.coverUrl;
                for(auto& option:game.options) {
                    const auto duplicate=std::any_of(existing.options.cbegin(),existing.options.cend(),[&](const GameSourceOption& old){
                        const QString oldUri=old.downloads.isEmpty()?QString{}:old.downloads.first().uri;
                        const QString uri=option.downloads.isEmpty()?QString{}:option.downloads.first().uri;
                        return old.sourceUrl==option.sourceUrl && old.releaseTitle==option.releaseTitle && oldUri==uri;
                    });
                    if(!duplicate)existing.options.append(std::move(option));
                }
            } else if(result.games.size()<100) {
                indexes.insert(key,int(result.games.size()));
                result.games.append(std::move(game));
            }
        };
        const QString normalizedTerm=gameSearchKey(term);
        if(online) {
            QVector<GameResult> results;
            if(HydraLibrary(solver).searchGames(term,&results,&result.error))
                for(auto& game:results)add(std::move(game));
        }
        result.covers=fetchCovers(result.games,cache);
        return result;
    }));
    emit changed();
}

void Shell::pickGameResult(int index) {
    if(pages_.isEmpty() || index<0 || index>=pages_.last().downloadResults.size())return;
    const GameResult game=pages_.last().downloadResults[index];
    const QImage artwork=pages_.last().entries.value(index).artwork;
    openGameDetails(game,artwork);
}

void Shell::openGameSources(const GameResult& game) {
    if(pages_.size()>=32)return;
    Page page;page.title=game.name;
    page.downloadResults={game};
    QHash<QString,int> mirrorCounts, mirrorIndex;
    for(const auto& option:game.options)
        if(!option.mirror.isEmpty())++mirrorCounts[option.source+QLatin1Char('/')+option.mirror];
    for(int i=0;i<game.options.size();++i) {
        auto& option=page.downloadResults.first().options[i];
        const QString index=QString::number(i);
        const bool supported=!(option.sourceStatus.startsWith(QStringLiteral("Only this source is known")) && option.downloads.isEmpty());
        Entry entry=releaseRow(QStringLiteral("game:source:")+index,option.source,supported?Action::GameSourcePick:Action::Unavailable,index);
        if(!option.mirror.isEmpty()) {
            const QString key=option.source+QLatin1Char('/')+option.mirror;
            if(mirrorCounts.value(key)>1)option.mirror+=tr(" · Mirror %1").arg(++mirrorIndex[key]);
            entry.title+=QStringLiteral(" / ")+option.mirror;
        }
        entry.detail=option.releaseTitle.isEmpty()?game.name:option.releaseTitle;
        if(!option.sourceStatus.isEmpty())entry.detail+=QStringLiteral(" · ")+option.sourceStatus;
        entry.fieldValue=option.fileSize.isEmpty()?tr("Size unknown"):option.fileSize;
        page.entries.append(std::move(entry));
    }
    if(page.entries.isEmpty())
        page.entries.append(releaseRow(QStringLiteral("game:no-links"),tr("No supported single-file download"),Action::Unavailable));
    pages_.push_back(std::move(page));
    requestGamePageArt();
    emit changed();
}

// The Download action for a source-browsed game resolves the selected title's complete
// cross-source choices lazily: a single /games search instead of the eager N-game fan-out the
// source-open used to run. Popular/Search games already carry complete choices (their options
// are not source-scoped), so they skip the lookup. A failed search is reported as an error and
// never presented as a complete source-only list; a successful no-match keeps the source's own
// "Only this source is known" state. The busy flag and a generation/depth/identity guard prevent
// duplicate in-flight lookups and drop stale results after Back/reopen.
void Shell::openGameSourcesResolved(const GameResult& game) {
    if(busy() || pages_.size()>=32)return;
    bool sourceOnly=false;
    for(const auto& option:game.options)
        if(option.sourceStatus.startsWith(QStringLiteral("Only this source is known"))){sourceOnly=true;break;}
    if(!sourceOnly){openGameSources(game);return;}
    const quint64 generation=++hydraPageGeneration_;
    const int depth=pages_.size();
    const quint64 pageIdentity=pages_.last().identity;
    busy_=true;status_=tr("Loading download sources...");busyProgress_=-1.;busySpinnerPhase_=0.;busyClock_.start();
    auto* watcher=new QFutureWatcher<ResolveOutcome>(this);
    connect(watcher,&QFutureWatcher<ResolveOutcome>::finished,this,[this,watcher,generation,depth,pageIdentity]{
        const auto outcome=watcher->result();watcher->deleteLater();
        if(generation!=hydraPageGeneration_ || pages_.size()!=depth || pages_.isEmpty() || pages_.last().identity!=pageIdentity)return;
        busy_=false;status_.clear();busyProgress_=-1.;busySpinnerPhase_=-1.;
        if(!outcome.error.isEmpty()) {
            showMessage(tr("Download Sources"),outcome.error,MessageKind::Page);
            emit changed();
            return;
        }
        openGameSources(outcome.game);
    });
    const QString solver=preferences_.value(QStringLiteral("debrid/flareSolverrUrl")).toString().trimmed();
    watcher->setFuture(QtConcurrent::run([game,solver]{
        ResolveOutcome outcome;
        HydraLibrary library(solver);
        library.resolveGameChoices(game,&outcome.game,&outcome.error);
        return outcome;
    }));
    emit changed();
}

void Shell::requestGamePageArt() {
    if(pages_.isEmpty() || pages_.last().downloadResults.isEmpty())return;
    const QString url=pages_.last().downloadResults.first().coverUrl;
    if(url.isEmpty())return;
    const int depth=pages_.size();
    const quint64 pageIdentity=pages_.last().identity;
    const quint64 generation=hydraPageGeneration_;
    const QString cache=QDir(dataDirectory_).filePath(QStringLiteral("cache/release-art"));
    auto* watcher=new QFutureWatcher<QString>(this);
    connect(watcher,&QFutureWatcher<QString>::finished,this,[this,watcher,depth,pageIdentity,generation]{
        const QString path=watcher->result();watcher->deleteLater();
        // Only the page this fetch was started for: a later back/pick must not repaint an older page.
        if(path.isEmpty() || generation!=hydraPageGeneration_ || pages_.size()!=depth || pages_.last().identity!=pageIdentity)return;
        for(auto& row:pages_.last().entries)
            if(row.action==Action::GameSourcePick)row.backgroundPath=path;
        emit changed();
    });
    watcher->setFuture(QtConcurrent::run([url,cache]{return cachedCoverPath(url,cache);}));
}

void Shell::pickGameSource(const QString& value) {
    if(pages_.isEmpty() || pages_.last().downloadResults.isEmpty())return;
    const auto game=pages_.last().downloadResults.first();
    bool valid=false;
    const int option=value.toInt(&valid);
    if(!valid || option<0 || option>=game.options.size())return;
    if(game.options[option].sourceStatus.startsWith(QStringLiteral("Only this source is known")) && game.options[option].downloads.isEmpty())return;
    beginGameConfirm(game.name,game.options[option]);
}

// The dedicated full-page confirmation step for a picked JSON game source (the
// free-item path: the feed carries no prices, so there is no cart or wallet). It
// shows the game, its source and its download size, and its single Download action
// hands off to the drive picker. It is an ordinary page in the stack, so Circle/Back
// returns to the compact source list, and the list stays beneath it untouched.
void Shell::beginGameConfirm(const QString& title,const GameSourceOption& option) {
    if(pages_.size()>=32)return;
    Page page;page.title=title;
    GameResult game;game.name=title;game.options={option};
    page.downloadResults={std::move(game)};
    QString source=option.source;
    if(!option.mirror.isEmpty())source+=QStringLiteral(" / ")+option.mirror;
    Entry entry=releaseRow(QStringLiteral("game:confirm:download"),assets_.text("friendim_plugin","msg_download",tr("Download")),Action::GameDownloadConfirm);
    entry.detail=tr("Source: %1").arg(source);
    entry.fieldValue=option.fileSize.isEmpty()?tr("Size unknown"):option.fileSize;
    page.entries.append(std::move(entry));
    pages_.push_back(std::move(page));
    emit changed();
}

void Shell::confirmGameDownload() {
    if(pages_.isEmpty() || pages_.last().downloadResults.isEmpty())return;
    const auto game=pages_.last().downloadResults.first();
    if(game.options.size()!=1)return;
    beginGameDownload(game.name,game.options.first());
}

// The destinations the drive picker offers. XMB_GAME_LIBRARY_ROOT (local verification only,
// like XMB_STEAM_ROOT) replaces the real drive list with one scratch root, so a replay can install
// into a temporary folder without touching any real library. Its value is the folder whose child
// "XMB Games" receives the install.
QVector<QPair<QString,QString>> gameLibraryRoots() {
    const QString override=qEnvironmentVariable("XMB_GAME_LIBRARY_ROOT");
    if(!override.isEmpty()) {
        const QString root=QDir::cleanPath(override);
        const QFileInfo info(root);
        if(info.isDir() && QDir::isAbsolutePath(root))
            return {qMakePair(QDir::toNativeSeparators(root),root)};
    }
    QVector<QPair<QString,QString>> roots;
    for(const auto& drive:QDir::drives())roots.append(qMakePair(QDir::toNativeSeparators(drive.absolutePath()),drive.absolutePath()));
    return roots;
}

void Shell::beginGameDownload(const QString& title,const GameSourceOption& option) {
    if(pages_.size()>=32)return;
    Page page;page.title=tr("Choose a drive");
    GameResult game;
    game.name=title;
    game.options={option};
    page.downloadResults={std::move(game)};
    for(const auto& root:gameLibraryRoots()) {
        Entry entry=releaseRow(QStringLiteral("drive:")+root.second,QDir::toNativeSeparators(root.second),Action::GameDownloadDrive,root.second);
        entry.detail=tr("Install in %1").arg(QDir::toNativeSeparators(QDir(root.second).filePath(QStringLiteral("XMB Games"))));
        page.entries.append(std::move(entry));
    }
    if(page.entries.isEmpty())
        page.entries.append(releaseRow(QStringLiteral("drive:none"),tr("No drives found"),Action::Unavailable));
    // Preselect the last-used install drive when it is still offered. The persisted value is only a
    // focus default (the console remembers the last destination); enqueue re-validates the volume, so a
    // stale or removed drive simply falls back to the first row.
    const QString last=preferences_.value(QStringLiteral("downloads/lastGameDrive")).toString();
    for(int i=0;i<page.entries.size();++i)
        if(page.entries[i].action==Action::GameDownloadDrive && page.entries[i].value==last){page.selection=i;break;}
    pages_.push_back(std::move(page));
    emit changed();
}

void Shell::completeGameDownload(const QString& drive) {
    if(pages_.isEmpty() || pages_.last().downloadResults.isEmpty())return;
    const auto game=pages_.last().downloadResults.first();
    if(game.options.size()!=1)return;
    const auto option=game.options.first();
    const QString directory=QDir(drive).filePath(QStringLiteral("XMB Games"));
    // The confirmation step and the drive picker are both done now: pop them so the
    // compact source list stays beneath Download Management (which enqueue opens).
    // Circle/Back never reaches this path; it only navigates each step back.
    pages_.removeLast();                             // drive picker
    if(!pages_.isEmpty())pages_.removeLast();        // confirmation page
    // Remember this drive only when the enqueue actually succeeded: a refused download (duplicate,
    // full queue, invalid volume) must not become the preselected "last used" location.
    if(enqueueReleaseGame(game.name,option.releaseTitle.isEmpty()?game.name:option.releaseTitle,
                          QUrl(option.sourceUrl),option.sourceSlug,directory,option.downloads))
        preferences_.setValue(QStringLiteral("downloads/lastGameDrive"),drive);
    emit changed();
}

void Shell::fetchGameArtwork(const QString& id,const QString& title) {
    if(!releaseArtwork_) {
        releaseArtwork_=std::make_unique<RawgArtwork>(QDir(dataDirectory_).filePath(QStringLiteral("cache/release-art")),this);
        connect(releaseArtwork_.get(),&RawgArtwork::ready,this,[this](const QString& rid,const QString&,const QString&,const QImage& image){
            releaseArt_.insert(rid,image);
            for(auto& page:pages_)for(auto& row:page.entries)if(row.id==rid){row.artwork=image;row.rawgArtworkVisible=true;}
            emit changed();
        });
    }
    if(!gameArtHooked_) {
        gameArtHooked_=true;
        connect(releaseArtwork_.get(),&RawgArtwork::ready,this,[this](const QString& rid,const QString&,const QString& path,const QImage&){
            const QString registryPath=QDir(dataDirectory_).filePath(QStringLiteral("apps.json"));
            QVector<ContentApp> apps; QString error;
            if(!ContentRegistry::load(registryPath,apps,error))return;
            for(const auto& app:apps)if(app.id==rid && app.artwork!=path) {
                ContentApp updated=app; updated.artwork=path;
                if(ContentRegistry::upsert(registryPath,updated,error))refreshContent();
                break;
            }
        });
    }
    releaseArtwork_->refresh(QVector<QPair<QString,QString>>{{id,title}});
}
} // namespace xmb

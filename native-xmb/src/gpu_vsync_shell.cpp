// Force VSync (NVIDIA), the Shell side (gpu_vsync.h has the rules, gpu_vsync_host.h the helper): the Game Settings row's
// action. It reads the driver state that is already cached, asks, and only after the owner says yes runs the helper
// elevated on a worker thread, so the XMB never waits on the Windows administrator prompt.
#include "shell.h"
#include "gpu_vsync_host.h"
#include <QCoreApplication>
#include <QDebug>
#include <QPointer>
#include <thread>

namespace xmb {

void Shell::activateGpuVsync(const Entry& entry) {
    using namespace gpuvsync;
    const QString appDirectory=QCoreApplication::applicationDirPath();
    const QString title=entry.title;
    const auto now=snapshot();
    if(!now.known) {
        refreshAsync(appDirectory,true);
        showMessage(title,tr("The NVIDIA driver is still being checked. Try again in a moment."),MessageKind::Page);
        return;
    }
    const Status& status=now.status;
    if(!status.available) {
        showMessage(title,tr("Force VSync needs an NVIDIA graphics card with its driver installed.\n\n%1").arg(QString::fromStdString(status.message)),MessageKind::Page);
        return;
    }
    const QString profile=QString::fromStdString(status.profile);
    const QString current=QString::fromLatin1(stateLabel(status.state));
    Target target=Target::On;
    QString question;
    if(status.state==State::On) {
        if(!status.restorePending) {
            showMessage(title,tr("VSync is forced on in the NVIDIA driver, but not by this XMB, so there is no earlier setting recorded to put back. Change it in the NVIDIA Control Panel if you want it back to the application default."),MessageKind::Page);
            return;
        }
        target=Target::Default;
        question=tr("Put VSync back to what it was?\n\nThe NVIDIA driver's global profile (%1) is set back to the value that was there before this XMB forced VSync on.\n\nWindows asks for administrator permission, so a keyboard or mouse is needed once.").arg(profile);
    } else {
        question=tr("Force VSync on for every game?\n\nThe NVIDIA driver's global profile (%1) is set to Force on, which stops screen tearing in games that have no VSync option. It now reads: %2. That value is recorded first, and choosing this row again puts it back exactly.\n\nWindows asks for administrator permission, so a keyboard or mouse is needed once.").arg(profile,current);
    }
    QPointer<Shell> self(this);
    showConfirm(title,question,[self,appDirectory,title,target] {
        if(!self)return;
        qInfo().noquote()<<"gpu-vsync: asking Windows to run the helper elevated:"<<QString::fromStdString(elevatedArguments(target,std::string()));
        // Off the UI thread: the administrator prompt and the helper's run both block.
        std::thread([self,appDirectory,title,target] {
            const ElevatedResult result=runElevated(appDirectory,target);
            if(!self)return;
            QMetaObject::invokeMethod(self.data(),[self,appDirectory,title,target,result] {
                if(!self)return;
                refreshAsync(appDirectory,true);
                switch(result.kind) {
                case ElevatedResult::Kind::Declined:
                    qInfo().noquote()<<"gpu-vsync: the administrator prompt was declined";
                    self->showMessage(title,tr("The administrator prompt was declined. VSync was not changed."),MessageKind::Page);
                    return;
                case ElevatedResult::Kind::NotStarted:
                    qWarning().noquote()<<"gpu-vsync: the helper did not start:"<<result.why;
                    self->showMessage(title,result.why,MessageKind::Page);
                    return;
                case ElevatedResult::Kind::Done:break;
                }
                qInfo().noquote()<<"gpu-vsync: helper exit code"<<result.exitCode;
                if(result.exitCode!=0) {
                    self->showMessage(title,QString::fromStdString(exitCodeText(result.exitCode)),MessageKind::Page);
                    return;
                }
                self->notify(title,target==Target::On?tr("VSync is forced on"):tr("VSync is back to what it was"),QStringLiteral("tex_notification_info"),false);
            },Qt::QueuedConnection);
        }).detach();
    });
}

}

#include "gpu_vsync_host.h"

#include <QByteArray>
#include <QDebug>
#include <QDir>
#include <QFileInfo>

#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace xmb::gpuvsync {

QString helperPath(const QString& appDirectory) {
#ifdef Q_OS_WIN
    const QString path=QDir(appDirectory).filePath(QStringLiteral("xmb-gpu-profile.exe"));
    return QFileInfo(path).isFile()?QDir::toNativeSeparators(path):QString();
#else
    Q_UNUSED(appDirectory);
    return {};
#endif
}

bool disabledByEnvironment() {
    return qEnvironmentVariable("XMB_GPU_VSYNC")==QLatin1String("0");
}

namespace {
struct Cache {
    std::mutex lock;
    Snapshot value;
    std::chrono::steady_clock::time_point lastStart{};
    bool started=false;
};
// Leaked on purpose: a read may still be running while the process exits.
Cache& cache() {static Cache& instance=*new Cache;return instance;}
std::atomic<bool> inFlight{false};

Status unavailable(const std::string& why) {
    Status status;
    status.exitCode=static_cast<int>(ExitCode::NoDriver);
    status.message=why;
    return status;
}

#ifdef Q_OS_WIN
// Runs the helper with a read-only command and returns what it printed. Hidden, bounded, no shell.
bool runCapture(const QString& exe,const QString& arguments,int timeoutMs,std::string& output,int& exitCode) {
    SECURITY_ATTRIBUTES security{sizeof(security),nullptr,TRUE};
    HANDLE read=nullptr,write=nullptr;
    if(!CreatePipe(&read,&write,&security,0))return false;
    SetHandleInformation(read,HANDLE_FLAG_INHERIT,0);
    STARTUPINFOW startup{};startup.cb=sizeof(startup);startup.dwFlags=STARTF_USESTDHANDLES;
    startup.hStdOutput=write;startup.hStdError=write;startup.hStdInput=INVALID_HANDLE_VALUE;
    std::wstring command=L"\""+exe.toStdWString()+L"\" "+arguments.toStdWString();
    PROCESS_INFORMATION info{};
    const BOOL started=CreateProcessW(nullptr,command.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,nullptr,nullptr,&startup,&info);
    CloseHandle(write);
    if(!started){CloseHandle(read);return false;}
    // Read on this thread until the helper closes its output; a stuck helper is stopped at the deadline.
    std::thread reader([&]{
        char buffer[4096];DWORD got=0;
        while(ReadFile(read,buffer,sizeof(buffer),&got,nullptr) && got)output.append(buffer,got);
    });
    const DWORD waited=WaitForSingleObject(info.hProcess,static_cast<DWORD>(timeoutMs));
    if(waited!=WAIT_OBJECT_0)TerminateProcess(info.hProcess,static_cast<UINT>(ExitCode::DriverError));
    reader.join();
    DWORD code=0;
    GetExitCodeProcess(info.hProcess,&code);
    exitCode=static_cast<int>(code);
    CloseHandle(read);CloseHandle(info.hProcess);CloseHandle(info.hThread);
    return waited==WAIT_OBJECT_0;
}
#endif

Status readNow(const QString& appDirectory) {
    if(disabledByEnvironment())return unavailable("Force VSync is turned off for this run (XMB_GPU_VSYNC=0).");
#ifdef Q_OS_WIN
    const QString exe=helperPath(appDirectory);
    if(exe.isEmpty())return unavailable("This build does not carry xmb-gpu-profile.exe.");
    std::string output;
    int exitCode=-1;
    if(!runCapture(exe,QStringLiteral("status --json"),8000,output,exitCode))return unavailable("The NVIDIA driver helper did not answer.");
    if(const auto parsed=parseStatusJson(output))return *parsed;
    return unavailable("The NVIDIA driver helper gave an answer this build cannot read.");
#else
    Q_UNUSED(appDirectory);
    return unavailable("Force VSync is Windows only.");
#endif
}
}

void refreshAsync(const QString& appDirectory,bool force) {
    Cache& c=cache();
    {
        std::lock_guard<std::mutex> guard(c.lock);
        const auto now=std::chrono::steady_clock::now();
        if(!force && c.started && now-c.lastStart<std::chrono::seconds(10))return;
        if(inFlight.exchange(true))return;
        c.started=true;
        c.lastStart=now;
    }
    std::thread([appDirectory]{
        const Status status=readNow(appDirectory);
        Cache& c=cache();
        {
            std::lock_guard<std::mutex> guard(c.lock);
            c.value.known=true;
            c.value.status=status;
        }
        qInfo().noquote()<<"gpu-vsync: driver state"<<QString::fromLatin1(stateName(status.state))
            <<"profile="+QString::fromStdString(status.profile)<<"driver="+QString::fromStdString(status.driver)
            <<"restorePending="+QString::number(status.restorePending?1:0)
            <<(status.available?QString():QStringLiteral("why=")+QString::fromStdString(status.message));
        inFlight=false;
    }).detach();
}

Snapshot snapshot() {
    Cache& c=cache();
    std::lock_guard<std::mutex> guard(c.lock);
    return c.value;
}

QString rowValue() {
    const auto now=snapshot();
    if(!now.known)return QStringLiteral("Checking...");
    return QString::fromLatin1(stateLabel(now.status.state));
}

ElevatedResult runElevated(const QString& appDirectory,Target target) {
    ElevatedResult result;
#ifdef Q_OS_WIN
    const QString exe=helperPath(appDirectory);
    if(exe.isEmpty()){result.why=QStringLiteral("This build does not carry xmb-gpu-profile.exe.");return result;}
    const std::wstring file=exe.toStdWString();
    const std::wstring parameters=QString::fromStdString(elevatedArguments(target,std::string())).toStdWString();
    // The folder the helper sits in, so a relative lookup can never go anywhere else.
    const std::wstring directory=QDir::toNativeSeparators(appDirectory).toStdWString();
    SHELLEXECUTEINFOW info{};info.cbSize=sizeof(info);
    info.fMask=SEE_MASK_NOCLOSEPROCESS|SEE_MASK_NOASYNC;
    info.lpVerb=L"runas";info.lpFile=file.c_str();info.lpParameters=parameters.c_str();info.lpDirectory=directory.c_str();info.nShow=SW_HIDE;
    if(!ShellExecuteExW(&info) || !info.hProcess) {
        const DWORD error=GetLastError();
        if(error==ERROR_CANCELLED){result.kind=ElevatedResult::Kind::Declined;result.why=QStringLiteral("The administrator prompt was declined.");}
        else result.why=QStringLiteral("The helper could not be started (error %1).").arg(error);
        return result;
    }
    const DWORD waited=WaitForSingleObject(info.hProcess,120000);
    DWORD code=0;
    if(waited!=WAIT_OBJECT_0 || !GetExitCodeProcess(info.hProcess,&code)) {
        CloseHandle(info.hProcess);
        result.why=QStringLiteral("The helper did not finish.");
        return result;
    }
    CloseHandle(info.hProcess);
    result.kind=ElevatedResult::Kind::Done;
    result.exitCode=static_cast<int>(code);
#else
    Q_UNUSED(appDirectory);Q_UNUSED(target);
    result.why=QStringLiteral("Force VSync is Windows only.");
#endif
    return result;
}

}  // namespace xmb::gpuvsync

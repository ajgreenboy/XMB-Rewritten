// xmb-gpu-profile.exe: read or change the NVIDIA driver's VSync mode in the GLOBAL driver profile, reversibly.
// See gpu_vsync.h for the rules and usageText() for the command line. Nothing but the global profile is ever opened, and
// the previous value is written to a restore record BEFORE the driver is changed.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>

#include "gpu_vsync.h"
#include "gpu_vsync_nvapi.h"

#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace xmb::gpuvsync;

namespace {

std::string toUtf8(const wchar_t* wide) {
    if(!wide || !*wide)return {};
    const int bytes=WideCharToMultiByte(CP_UTF8,0,wide,-1,nullptr,0,nullptr,nullptr);
    if(bytes<=1)return {};
    std::string out(static_cast<std::size_t>(bytes-1),'\0');
    WideCharToMultiByte(CP_UTF8,0,wide,-1,out.data(),bytes,nullptr,nullptr);
    return out;
}

fs::path pathFromUtf8(const std::string& text) {
    if(text.empty())return {};
    const int chars=MultiByteToWideChar(CP_UTF8,0,text.c_str(),-1,nullptr,0);
    if(chars<=1)return {};
    std::wstring wide(static_cast<std::size_t>(chars-1),L'\0');
    MultiByteToWideChar(CP_UTF8,0,text.c_str(),-1,wide.data(),chars);
    return fs::path(wide);
}

// The restore record's folder: --data-dir, else %ProgramData%\XMB\gpu-profile (machine-wide, like the driver setting,
// and the same for the elevated process and for the app that reads it).
fs::path recordPath(const std::string& dataDir) {
    if(!dataDir.empty())return pathFromUtf8(dataDir)/"restore.json";
    PWSTR known=nullptr;
    fs::path base;
    if(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_ProgramData,0,nullptr,&known)) && known)base=known;
    if(known)CoTaskMemFree(known);
    if(base.empty())return {};
    return base/"XMB"/"gpu-profile"/"restore.json";
}

std::string nowUtc() {
    const std::time_t now=std::time(nullptr);
    std::tm parts{};
    gmtime_s(&parts,&now);
    char buffer[32];
    std::strftime(buffer,sizeof(buffer),"%Y-%m-%dT%H:%M:%SZ",&parts);
    return buffer;
}

enum class RecordRead { Missing, Ok, Unreadable };
RecordRead readRecord(const fs::path& path, std::optional<Record>& record, std::string* rawText=nullptr) {
    std::error_code error;
    if(path.empty() || !fs::is_regular_file(path,error))return RecordRead::Missing;
    std::ifstream file(path,std::ios::binary);
    if(!file)return RecordRead::Unreadable;
    std::string text((std::istreambuf_iterator<char>(file)),std::istreambuf_iterator<char>());
    if(rawText)*rawText=text;
    record=parseRecord(text);
    return record?RecordRead::Ok:RecordRead::Unreadable;
}

bool writeFileAtomically(const fs::path& path, const std::string& text, std::string& why) {
    std::error_code error;
    fs::create_directories(path.parent_path(),error);
    if(error){why="The restore record folder could not be created: "+error.message();return false;}
    const fs::path temporary=path.parent_path()/"restore.json.tmp";
    {
        std::ofstream file(temporary,std::ios::binary|std::ios::trunc);
        if(!file){why="The restore record could not be written (is the folder writable?).";return false;}
        file.write(text.data(),static_cast<std::streamsize>(text.size()));
        file.flush();
        if(!file){why="The restore record could not be written.";return false;}
    }
    fs::rename(temporary,path,error);
    if(error){fs::remove(temporary,error);why="The restore record could not be put in place.";return false;}
    return true;
}

struct Output {
    std::string out;
    int exitCode=0;
};

Status baseStatus(const Args& args) {
    Status status;
    status.elevated=processIsElevated();
    std::optional<Record> record;
    status.restorePending=readRecord(recordPath(args.dataDir),record)==RecordRead::Ok;
    return status;
}

void fail(Status& status, ExitCode code, const std::string& message) {
    status.exitCode=static_cast<int>(code);
    status.message=message;
}

// Opens the driver and fills `status` with what it holds. Returns false (status says why) when it cannot.
bool inspect(Drs& drs, Status& status, Drs::Reading& reading) {
    std::string message;
    switch(drs.open(message)) {
    case Drs::Open::Ok:break;
    case Drs::Open::NoLibrary:case Drs::Open::NoDevice:fail(status,ExitCode::NoDriver,message);return false;
    case Drs::Open::Error:fail(status,ExitCode::DriverError,message);return false;
    }
    if(!drs.read(reading,message)){fail(status,ExitCode::DriverError,message);return false;}
    status.available=true;
    status.userSet=reading.userSet;
    status.value=reading.value;
    status.state=stateFromReading(reading.userSet,reading.value);
    status.profile=drs.profileName();
    status.driver=drs.driverVersion();
    return true;
}

Output report(const Args& args, const Status& status) {
    Output output;
    output.exitCode=status.exitCode;
    if(args.json)output.out=statusJson(status)+"\n";
    else if(args.command==Command::Get) {
        output.out=std::string("NVIDIA global profile VSync: ")+stateLabel(status.state)+"\n";
        if(!status.message.empty())output.out+=status.message+"\n";
    } else output.out=statusText(status);
    return output;
}

Output runRead(const Args& args) {
    Status status=baseStatus(args);
    Drs drs;
    Drs::Reading reading;
    inspect(drs,status,reading);   // a failure is in status.exitCode and status.message
    return report(args,status);
}

Output runSet(const Args& args) {
    Status status=baseStatus(args);
    Drs drs;
    Drs::Reading reading;
    if(!inspect(drs,status,reading))return report(args,status);
    if(!status.elevated) {
        fail(status,ExitCode::NeedsAdmin,"Changing the NVIDIA driver profile needs administrator rights. Run this from an elevated prompt "
            "(or: powershell -Command \"Start-Process xmb-gpu-profile.exe 'set-vsync "+std::string(args.target==Target::On?"on":"default")+"' -Verb RunAs -Wait\"). Nothing was changed.");
        return report(args,status);
    }
    const fs::path path=recordPath(args.dataDir);
    if(path.empty()){fail(status,ExitCode::RecordError,"The restore record folder (ProgramData) could not be found. Nothing was changed.");return report(args,status);}

    std::optional<Record> record;
    std::string oldText;
    const RecordRead recordState=readRecord(path,record,&oldText);
    std::string message;

    if(args.target==Target::On) {
        // An unreadable record is not overwritten: it may be the only note of what was there before.
        if(recordState==RecordRead::Unreadable){fail(status,ExitCode::RecordError,"The restore record exists but cannot be read ("+path.string()+"). Nothing was changed; move it aside to continue.");return report(args,status);}
        // A value the driver does not define could not be put back (a record naming it is refused), so it is never overwritten.
        if(reading.userSet && !isKnownVsyncValue(reading.value)) {
            fail(status,ExitCode::DriverError,"VSync holds a value this tool does not recognise ("+valueHex(reading.value)+"), and could not put it back. Nothing was changed.");
            return report(args,status);
        }        const ApplyPlan plan=planApply(record,reading.userSet,reading.value);
        if(plan.kind==ApplyPlan::Kind::AlreadyOn) {
            status.message=plan.keepRecord?"VSync was already forced on by this tool. Nothing changed.":
                "VSync is already forced on, and not by this tool, so there is nothing to restore. Nothing changed.";
            return report(args,status);
        }
        Record fresh;
        fresh.profile=drs.profileName();
        fresh.previousUserSet=reading.userSet;
        fresh.previousValue=reading.value;
        fresh.wrote=kVsyncForceOn;
        fresh.writtenAt=nowUtc();
        // The record first: if it cannot be written the driver is left alone.
        if(!writeFileAtomically(path,recordJson(fresh),message)){fail(status,ExitCode::RecordError,message+" Nothing was changed.");return report(args,status);}
        if(!drs.write(kVsyncForceOn,message)) {
            std::string ignored;
            if(recordState==RecordRead::Ok)writeFileAtomically(path,oldText,ignored);   // put the older note back
            else {std::error_code error;fs::remove(path,error);}
            fail(status,drs.accessDenied()?ExitCode::NeedsAdmin:ExitCode::DriverError,message+" Nothing was changed.");
            return report(args,status);
        }
        status.message="VSync is now forced on for every game. Undo with: xmb-gpu-profile set-vsync default";
    } else {
        if(recordState==RecordRead::Missing) {
            status.message="There is no restore record, so there is nothing to put back. VSync was left exactly as it is.";
            return report(args,status);
        }
        if(recordState==RecordRead::Unreadable){fail(status,ExitCode::RecordError,"The restore record cannot be read ("+path.string()+"), so what was there before is unknown. Nothing was changed.");return report(args,status);}
        const RestorePlan plan=planRestore(*record,reading.userSet,reading.value);
        switch(plan.kind) {
        case RestorePlan::Kind::WriteValue:
            if(!drs.write(plan.value,message)){fail(status,drs.accessDenied()?ExitCode::NeedsAdmin:ExitCode::DriverError,message+" Nothing was changed.");return report(args,status);}
            status.message="VSync is back to "+valueHex(plan.value)+", the value that was set before.";
            break;
        case RestorePlan::Kind::DeleteSetting:
            if(!drs.remove(message)){fail(status,drs.accessDenied()?ExitCode::NeedsAdmin:ExitCode::DriverError,message+" Nothing was changed.");return report(args,status);}
            status.message="VSync is back to the driver's own default (nothing was set before).";
            break;
        case RestorePlan::Kind::AlreadyRestored:
            status.message="VSync already holds what was there before. The restore record was removed.";
            break;
        case RestorePlan::Kind::ChangedSince:
            status.message="VSync was changed by something else after this tool set it, so that value was left alone. The restore record was removed.";
            break;
        }
        std::error_code error;
        fs::remove(path,error);
    }
    // Report what the driver holds now, not what was meant.
    Drs::Reading after;
    if(drs.read(after,message)) {
        status.userSet=after.userSet;
        status.value=after.value;
        status.state=stateFromReading(after.userSet,after.value);
    }
    std::optional<Record> remaining;
    status.restorePending=readRecord(path,remaining)==RecordRead::Ok;
    return report(args,status);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    std::vector<std::string> arguments;
    for(int i=1;i<argc;++i)arguments.push_back(toUtf8(argv[i]));
    const Args args=parseArgs(arguments);
    if(args.command==Command::Help) {
        std::fputs(usageText().c_str(),stdout);
        return static_cast<int>(ExitCode::Ok);
    }
    if(!args.error.empty()) {
        std::fprintf(stderr,"xmb-gpu-profile: %s\n\n%s",args.error.c_str(),usageText().c_str());
        return static_cast<int>(ExitCode::Usage);
    }
    CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    const Output output=args.command==Command::SetVsync?runSet(args):runRead(args);
    CoUninitialize();
    std::FILE* stream=output.exitCode==0?stdout:(args.json?stdout:stderr);
    std::fputs(output.out.c_str(),stream);
    return output.exitCode;
}

#include "gpu_vsync_nvapi.h"
#include "gpu_vsync.h"
#include "nvapi_drs.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <memory>

namespace xmb::gpuvsync {

namespace nv = xmb::nvapi;

namespace {
using QueryInterfaceFn = void*(__cdecl*)(nv::NvU32);
using InitializeFn = nv::Status(__cdecl*)();
using UnloadFn = nv::Status(__cdecl*)();
using GetErrorMessageFn = nv::Status(__cdecl*)(nv::Status, char*);
using GetDriverVersionFn = nv::Status(__cdecl*)(nv::NvU32*, char*);
using CreateSessionFn = nv::Status(__cdecl*)(void**);
using DestroySessionFn = nv::Status(__cdecl*)(void*);
using SessionFn = nv::Status(__cdecl*)(void*);
using GetGlobalProfileFn = nv::Status(__cdecl*)(void*, void**);
using GetProfileInfoFn = nv::Status(__cdecl*)(void*, void*, nv::Profile*);
using GetSettingFn = nv::Status(__cdecl*)(void*, void*, nv::NvU32, nv::Setting*);
using SetSettingFn = nv::Status(__cdecl*)(void*, void*, nv::Setting*);
using DeleteSettingFn = nv::Status(__cdecl*)(void*, void*, nv::NvU32);

std::string utf8(const nv::NvU16* wide, int maxLength) {
    int length=0;
    while(length<maxLength && wide[length])++length;
    if(!length)return {};
    const int bytes=WideCharToMultiByte(CP_UTF8,0,reinterpret_cast<const wchar_t*>(wide),length,nullptr,0,nullptr,nullptr);
    if(bytes<=0)return {};
    std::string out(static_cast<std::size_t>(bytes),'\0');
    WideCharToMultiByte(CP_UTF8,0,reinterpret_cast<const wchar_t*>(wide),length,out.data(),bytes,nullptr,nullptr);
    return out;
}

std::string hexStatus(nv::Status status) {
    char buffer[24];
    std::snprintf(buffer,sizeof(buffer),"%d",static_cast<int>(status));
    return buffer;
}
}

struct Drs::Impl {
    HMODULE module=nullptr;
    QueryInterfaceFn query=nullptr;
    InitializeFn initialize=nullptr;
    UnloadFn unload=nullptr;
    GetErrorMessageFn errorMessage=nullptr;
    GetDriverVersionFn driverVersion=nullptr;
    CreateSessionFn createSession=nullptr;
    DestroySessionFn destroySession=nullptr;
    SessionFn loadSettings=nullptr;
    SessionFn saveSettings=nullptr;
    GetGlobalProfileFn getGlobalProfile=nullptr;
    GetProfileInfoFn getProfileInfo=nullptr;
    GetSettingFn getSetting=nullptr;
    SetSettingFn setSetting=nullptr;
    DeleteSettingFn deleteSetting=nullptr;
    bool initialized=false;
    void* session=nullptr;
    void* profile=nullptr;

    template<typename Fn> bool bind(Fn& target, nv::NvU32 id) {
        target=reinterpret_cast<Fn>(query(id));
        return target!=nullptr;
    }
    std::string describe(nv::Status status) const {
        std::string text="NVAPI status "+hexStatus(status);
        if(errorMessage) {
            char buffer[nv::kShortStringMax]{};
            if(errorMessage(status,buffer)==nv::kOk && buffer[0])text+=std::string(" (")+buffer+")";
        }
        return text;
    }
};

Drs::Drs() : impl_(new Impl) {}

Drs::~Drs() {
    if(impl_->session && impl_->destroySession)impl_->destroySession(impl_->session);
    if(impl_->initialized && impl_->unload)impl_->unload();
    if(impl_->module)FreeLibrary(impl_->module);
    delete impl_;
}

Drs::Open Drs::open(std::string& message) {
    Impl& n=*impl_;
    // The system folder only: a copy of nvapi64.dll next to this exe or on PATH is never loaded.
    n.module=LoadLibraryExW(L"nvapi64.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!n.module){message="No NVIDIA driver was found: nvapi64.dll is not installed on this PC.";return Open::NoLibrary;}
    n.query=reinterpret_cast<QueryInterfaceFn>(GetProcAddress(n.module,"nvapi_QueryInterface"));
    if(!n.query){message="nvapi64.dll does not export nvapi_QueryInterface; it is not an NVIDIA NVAPI library.";return Open::Error;}
    if(!n.bind(n.initialize,nv::id::Initialize) || !n.bind(n.unload,nv::id::Unload) || !n.bind(n.createSession,nv::id::DrsCreateSession) ||
       !n.bind(n.destroySession,nv::id::DrsDestroySession) || !n.bind(n.loadSettings,nv::id::DrsLoadSettings) ||
       !n.bind(n.saveSettings,nv::id::DrsSaveSettings) || !n.bind(n.getGlobalProfile,nv::id::DrsGetCurrentGlobalProfile) ||
       !n.bind(n.getProfileInfo,nv::id::DrsGetProfileInfo) || !n.bind(n.getSetting,nv::id::DrsGetSetting) ||
       !n.bind(n.setSetting,nv::id::DrsSetSetting) || !n.bind(n.deleteSetting,nv::id::DrsDeleteProfileSetting)) {
        message="This NVIDIA driver does not offer the Driver Settings (DRS) interface.";
        return Open::Error;
    }
    n.bind(n.errorMessage,nv::id::GetErrorMessage);
    n.bind(n.driverVersion,nv::id::SysGetDriverAndBranchVersion);

    nv::Status status=n.initialize();
    if(status==nv::kNvidiaDeviceNotFound || status==nv::kLibraryNotFound) {
        message="The NVIDIA driver reports no NVIDIA GPU in this PC.";
        return Open::NoDevice;
    }
    if(status!=nv::kOk){message="NVAPI could not start: "+n.describe(status)+".";return Open::Error;}
    n.initialized=true;

    if(n.driverVersion) {
        nv::NvU32 version=0;
        char branch[nv::kShortStringMax]{};
        if(n.driverVersion(&version,branch)==nv::kOk && version) {
            char text[24];
            std::snprintf(text,sizeof(text),"%u.%02u",static_cast<unsigned>(version/100),static_cast<unsigned>(version%100));
            driver_=text;
        }
    }
    status=n.createSession(&n.session);
    if(status!=nv::kOk){n.session=nullptr;message="NVAPI could not open a driver settings session: "+n.describe(status)+".";return Open::Error;}
    status=n.loadSettings(n.session);
    if(status!=nv::kOk){message="NVAPI could not load the driver settings: "+n.describe(status)+".";return Open::Error;}
    status=n.getGlobalProfile(n.session,&n.profile);
    if(status!=nv::kOk || !n.profile){message="NVAPI reports no global driver profile: "+n.describe(status)+".";return Open::Error;}
    auto info=std::make_unique<nv::Profile>();
    std::memset(info.get(),0,sizeof(nv::Profile));
    info->version=nv::kProfileVersion;
    if(n.getProfileInfo(n.session,n.profile,info.get())==nv::kOk)profile_=utf8(info->profileName,nv::kUnicodeStringMax);
    if(profile_.empty())profile_="(global profile)";
    return Open::Ok;
}

bool Drs::read(Reading& reading, std::string& message) {
    Impl& n=*impl_;
    auto setting=std::make_unique<nv::Setting>();
    std::memset(setting.get(),0,sizeof(nv::Setting));
    setting->version=nv::kSettingVersion;
    const nv::Status status=n.getSetting(n.session,n.profile,kSettingVsyncMode,setting.get());
    if(status==nv::kSettingNotFound) {
        // Nothing stored for VSync in this profile: the application decides.
        reading.userSet=false;
        reading.value=kVsyncPassive;
        return true;
    }
    if(status!=nv::kOk){message="NVAPI could not read the VSync setting: "+n.describe(status)+".";return false;}
    reading.userSet=setting->isCurrentPredefined==0;
    reading.value=setting->currentValue.u32;
    return true;
}

bool Drs::write(std::uint32_t value, std::string& message) {
    Impl& n=*impl_;
    accessDenied_=false;
    auto setting=std::make_unique<nv::Setting>();
    std::memset(setting.get(),0,sizeof(nv::Setting));
    setting->version=nv::kSettingVersion;
    setting->settingId=kSettingVsyncMode;
    setting->settingType=nv::kDwordType;
    setting->currentValue.u32=value;
    nv::Status status=n.setSetting(n.session,n.profile,setting.get());
    if(status==nv::kOk)status=n.saveSettings(n.session);
    if(status==nv::kOk)return true;
    accessDenied_=status==nv::kAccessDenied || status==nv::kInvalidUserPrivilege;
    message="NVAPI could not write the VSync setting: "+n.describe(status)+".";
    return false;
}

bool Drs::remove(std::string& message) {
    Impl& n=*impl_;
    accessDenied_=false;
    nv::Status status=n.deleteSetting(n.session,n.profile,kSettingVsyncMode);
    // Already absent is the state asked for.
    if(status==nv::kSettingNotFound)status=nv::kOk;
    if(status==nv::kOk)status=n.saveSettings(n.session);
    if(status==nv::kOk)return true;
    accessDenied_=status==nv::kAccessDenied || status==nv::kInvalidUserPrivilege;
    message="NVAPI could not remove the VSync setting: "+n.describe(status)+".";
    return false;
}

bool processIsElevated() {
    HANDLE token=nullptr;
    if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token))return false;
    TOKEN_ELEVATION elevation{};
    DWORD size=0;
    const bool ok=GetTokenInformation(token,TokenElevation,&elevation,sizeof(elevation),&size)!=0;
    CloseHandle(token);
    return ok && elevation.TokenIsElevated!=0;
}

}  // namespace xmb::gpuvsync

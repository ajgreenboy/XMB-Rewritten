// The part of NVIDIA's public NVAPI the Force VSync helper uses: the Driver Settings (DRS) calls, restated here so the
// 1.4 MB nvapi.h need not be vendored. Every type and constant below is copied from NVIDIA's SDK, and the comments
// give the place in nvapi.h (SHA-256 6969BF2E9657F9C113B592333E26213ABE8D50390137B6B49E6F5599C99DFD9B, commit
// 51e5aae4bc40c3ccd3fb7d4dfd94256e7bfc496e of https://github.com/NVIDIA/nvapi , MIT). The function ids are those of the
// vendored third_party/nvapi/nvapi_interface.h; gpu_vsync_tests.cpp checks each one against that file, and the sizes
// below are static_assert'ed against what the SDK's own structs measure.
//
// NVAPI is reached without an import library: nvapi64.dll (from the NVIDIA driver, System32) exports nvapi_QueryInterface,
// which turns an id into a function pointer. That export is not declared in any public header.
#pragma once

#include <cstddef>
#include <cstdint>

namespace xmb::nvapi {

using NvU8 = std::uint8_t;
using NvU16 = std::uint16_t;
using NvU32 = std::uint32_t;
using NvU64 = std::uint64_t;
using NvF32 = float;
using Status = std::int32_t;   // NvAPI_Status (nvapi_lite_common.h:266-428)

// NvAPI_Status values the helper reacts to (nvapi_lite_common.h lines 266-359).
constexpr Status kOk = 0;
constexpr Status kError = -1;
constexpr Status kLibraryNotFound = -2;
constexpr Status kNoImplementation = -3;
constexpr Status kApiNotInitialized = -4;
constexpr Status kNvidiaDeviceNotFound = -6;
constexpr Status kIncompatibleStructVersion = -9;
constexpr Status kInvalidUserPrivilege = -137;
constexpr Status kSettingNotFound = -160;
constexpr Status kAccessDenied = -175;

constexpr int kUnicodeStringMax = 2048;   // NVAPI_UNICODE_STRING_MAX, nvapi.h:1064
constexpr int kBinaryDataMax = 4096;      // NVAPI_BINARY_DATA_MAX, nvapi.h:1065
constexpr int kShortStringMax = 64;       // NVAPI_SHORT_STRING_MAX, nvapi_lite_common.h:180

// NVDRS_SETTING_TYPE / NVDRS_SETTING_LOCATION (nvapi.h:24515-24531).
constexpr NvU32 kDwordType = 0;

// NVDRS_BINARY_SETTING (nvapi.h:24571).
struct BinarySetting {
    NvU32 valueLength;
    NvU8 valueData[kBinaryDataMax];
};

// NVDRS_SETTING_V1 (nvapi.h:24606-24638), packed to 4 bytes as upstream does. The anonymous unions are named here.
#pragma pack(push, 4)
union SettingValue {
    NvU32 u32;
    BinarySetting binary;
    NvU16 wsz[kUnicodeStringMax];
    NvU64 u64;
    NvF32 f32;
};
struct Setting {
    NvU32 version;
    NvU16 settingName[kUnicodeStringMax];
    NvU32 settingId;
    NvU32 settingType;
    NvU32 settingLocation;
    NvU32 isCurrentPredefined;   // non-zero: the value in effect is the driver's predefined one, not a user value
    NvU32 isPredefinedValid;
    SettingValue predefinedValue;
    SettingValue currentValue;
};
#pragma pack(pop)

// NVDRS_PROFILE_V1 (nvapi.h:24704-24713). gpuSupport is the NVDRS_GPU_SUPPORT bit set, one NvU32.
struct Profile {
    NvU32 version;
    NvU16 profileName[kUnicodeStringMax];
    NvU32 gpuSupport;
    NvU32 isPredefined;
    NvU32 numOfApps;
    NvU32 numOfSettings;
};

// MAKE_NVAPI_VERSION(type, ver) is sizeof(type) | (ver << 16) (nvapi_lite_common.h:248).
constexpr NvU32 makeVersion(std::size_t size, NvU32 version) { return static_cast<NvU32>(size) | (version << 16); }
constexpr NvU32 kSettingVersion = makeVersion(sizeof(Setting), 1);   // NVDRS_SETTING_VER1
constexpr NvU32 kProfileVersion = makeVersion(sizeof(Profile), 1);   // NVDRS_PROFILE_VER1

static_assert(sizeof(BinarySetting) == 4100, "NVDRS_BINARY_SETTING is a length and 4096 bytes");
static_assert(sizeof(Setting) == 12320, "NVDRS_SETTING_V1: 4 + 4096 + 5*4 + 2*4100 under pack(4)");
static_assert(sizeof(Profile) == 4116, "NVDRS_PROFILE_V1: 4 + 4096 + 4*4");

// Function ids for nvapi_QueryInterface (third_party/nvapi/nvapi_interface.h).
namespace id {
constexpr NvU32 Initialize = 0x0150e828;
constexpr NvU32 Unload = 0xd22bdd7e;
constexpr NvU32 GetErrorMessage = 0x6c2d048c;
constexpr NvU32 SysGetDriverAndBranchVersion = 0x2926aaad;
constexpr NvU32 DrsCreateSession = 0x0694d52e;
constexpr NvU32 DrsDestroySession = 0xdad9cff8;
constexpr NvU32 DrsLoadSettings = 0x375dbd6b;
constexpr NvU32 DrsSaveSettings = 0xfcbc7e14;
constexpr NvU32 DrsGetCurrentGlobalProfile = 0x617bff9f;
constexpr NvU32 DrsGetProfileInfo = 0x61cd6fd6;
constexpr NvU32 DrsSetSetting = 0x577dd202;
constexpr NvU32 DrsGetSetting = 0x73bf8338;
constexpr NvU32 DrsDeleteProfileSetting = 0xe4a26362;
}  // namespace id

}  // namespace xmb::nvapi

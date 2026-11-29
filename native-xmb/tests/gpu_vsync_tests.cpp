// Force VSync (NVIDIA) tests: the pure rules in gpu_vsync.h, the ids and sizes against NVIDIA's vendored headers, and the
// helper executable's command line, exit codes and restore-record handling. Never writes a driver setting: the helper is
// only ever run with commands that read (status) or fail before touching anything (usage errors, help).
//
// Arguments: <third_party/nvapi folder> <xmb-gpu-profile.exe> <scratch folder>
#include "gpu_vsync.h"
#include "nvapi_drs.h"

// NVIDIA's header expects its own base types (nvapi_lite_common.h) to be declared first.
#include <cstdint>
using NvU32 = std::uint32_t;
#include "NvApiDriverSettings.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace xmb::gpuvsync;

namespace {
int failures = 0;
void check(bool condition, const std::string& what) {
    if(!condition) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", what.c_str());
    }
}

// The values this build hard-codes are NVIDIA's, byte for byte (the vendored header is the SDK's own).
static_assert(kSettingVsyncMode == VSYNCMODE_ID, "VSYNCMODE_ID");
static_assert(kVsyncPassive == VSYNCMODE_PASSIVE, "VSYNCMODE_PASSIVE");
static_assert(kVsyncForceOff == VSYNCMODE_FORCEOFF, "VSYNCMODE_FORCEOFF");
static_assert(kVsyncForceOn == VSYNCMODE_FORCEON, "VSYNCMODE_FORCEON");
static_assert(kVsyncFlipInterval2 == VSYNCMODE_FLIPINTERVAL2, "VSYNCMODE_FLIPINTERVAL2");
static_assert(kVsyncFlipInterval3 == VSYNCMODE_FLIPINTERVAL3, "VSYNCMODE_FLIPINTERVAL3");
static_assert(kVsyncFlipInterval4 == VSYNCMODE_FLIPINTERVAL4, "VSYNCMODE_FLIPINTERVAL4");
static_assert(kVsyncVirtual == VSYNCMODE_VIRTUAL, "VSYNCMODE_VIRTUAL");
static_assert(VSYNCMODE_NUM_VALUES == 7, "the helper knows all seven VSync values");
static_assert(VSYNCMODE_DEFAULT == VSYNCMODE_PASSIVE, "the driver default is application-controlled");

std::string readAll(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
}

void testInterfaceIds(const fs::path& nvapiDir) {
    const std::string header = readAll(nvapiDir / "nvapi_interface.h");
    check(!header.empty(), "nvapi_interface.h is readable");
    struct Id { const char* name; unsigned value; };
    const Id ids[] = {
        {"NvAPI_Initialize", xmb::nvapi::id::Initialize}, {"NvAPI_Unload", xmb::nvapi::id::Unload},
        {"NvAPI_GetErrorMessage", xmb::nvapi::id::GetErrorMessage},
        {"NvAPI_SYS_GetDriverAndBranchVersion", xmb::nvapi::id::SysGetDriverAndBranchVersion},
        {"NvAPI_DRS_CreateSession", xmb::nvapi::id::DrsCreateSession}, {"NvAPI_DRS_DestroySession", xmb::nvapi::id::DrsDestroySession},
        {"NvAPI_DRS_LoadSettings", xmb::nvapi::id::DrsLoadSettings}, {"NvAPI_DRS_SaveSettings", xmb::nvapi::id::DrsSaveSettings},
        {"NvAPI_DRS_GetCurrentGlobalProfile", xmb::nvapi::id::DrsGetCurrentGlobalProfile},
        {"NvAPI_DRS_GetProfileInfo", xmb::nvapi::id::DrsGetProfileInfo}, {"NvAPI_DRS_SetSetting", xmb::nvapi::id::DrsSetSetting},
        {"NvAPI_DRS_GetSetting", xmb::nvapi::id::DrsGetSetting}, {"NvAPI_DRS_DeleteProfileSetting", xmb::nvapi::id::DrsDeleteProfileSetting},
    };
    for(const auto& id : ids) {
        char expected[96];
        std::snprintf(expected, sizeof(expected), "{ \"%s\", 0x%08x }", id.name, id.value);
        check(header.find(expected) != std::string::npos, std::string("function id of ") + id.name + " matches nvapi_interface.h");
    }
}

void testStates() {
    check(stateFromReading(true, kVsyncForceOn) == State::On, "explicit force on is On");
    check(stateFromReading(true, kVsyncForceOff) == State::Off, "explicit force off is Off");
    check(stateFromReading(true, kVsyncPassive) == State::Default, "explicit application-controlled is Default");
    check(stateFromReading(false, kVsyncPassive) == State::Default, "nothing stored is Default");
    check(stateFromReading(false, kVsyncForceOn) == State::Default, "a predefined value is not a user choice: Default");
    check(stateFromReading(true, kVsyncFlipInterval2) == State::Other, "every second refresh is Other");
    check(stateFromReading(true, 0x12345678) == State::Other, "an unknown value is Other");
    check(std::string(stateLabel(State::On)) == "On", "label On");
    check(std::string(stateLabel(State::Default)) == "Application default", "label Application default");
    check(std::string(stateLabel(State::Unavailable)) == "Not available", "label Not available");
    for(const State state : {State::On, State::Default, State::Off, State::Other, State::Unavailable})
        check(stateFromName(stateName(state)) == state, std::string("state name round trips: ") + stateName(state));
    check(!stateFromName("maybe"), "an unknown state name is refused");
    check(valueHex(0x47814940) == "0x47814940" && valueHex(0x1) == "0x00000001", "hex form is fixed width");
    check(isKnownVsyncValue(kVsyncVirtual) && !isKnownVsyncValue(0) && !isKnownVsyncValue(0xFFFFFFFF), "known values");
}

Args parse(std::initializer_list<const char*> list) {
    std::vector<std::string> args;
    for(const char* item : list)args.push_back(item);
    return parseArgs(args);
}

void testArgs() {
    check(parse({"get"}).command == Command::Get, "get");
    check(parse({"status"}).command == Command::Status && !parse({"status"}).json, "status");
    check(parse({"status", "--json"}).json, "status --json");
    check(parse({"--json", "status"}).json, "--json before the command");
    const Args on = parse({"set-vsync", "on"});
    check(on.command == Command::SetVsync && on.target == Target::On && on.error.empty(), "set-vsync on");
    const Args def = parse({"set-vsync", "default"});
    check(def.command == Command::SetVsync && def.target == Target::Default, "set-vsync default");
    check(parse({"set-vsync", "off"}).command == Command::None && !parse({"set-vsync", "off"}).error.empty(), "off is refused");
    check(!parse({"set-vsync"}).error.empty(), "set-vsync needs a value");
    check(!parse({"set-vsync", "on", "default"}).error.empty(), "set-vsync takes one value");
    check(!parse({"set-vsync", "on", "--json"}).error.empty(), "set-vsync has no json form");
    check(!parse({"get", "--json"}).error.empty(), "get has no json form");
    check(!parse({"get", "extra"}).error.empty(), "get takes no arguments");
    check(!parse({}).error.empty(), "no command is an error");
    check(!parse({"reset"}).error.empty(), "unknown command");
    check(!parse({"--bogus"}).error.empty(), "unknown option");
    check(parse({"--help"}).command == Command::Help && parse({"help"}).command == Command::Help && parse({"-h"}).command == Command::Help, "help");
    check(parse({"status", "--data-dir", "C:\\x y"}).dataDir == "C:\\x y", "--data-dir");
    check(!parse({"status", "--data-dir"}).error.empty(), "--data-dir needs a folder");
    check(elevatedArguments(Target::On, "") == "set-vsync on", "elevated arguments: on");
    check(elevatedArguments(Target::Default, "") == "set-vsync default", "elevated arguments: default");
    check(elevatedArguments(Target::On, "C:\\Data Dir\\") == "set-vsync on --data-dir \"C:\\Data Dir\\\\\"", "elevated arguments: a trailing backslash is doubled");
    check(elevatedArguments(Target::On, "C:\\a\" & calc") == "set-vsync on", "elevated arguments: a quote in the folder drops the option");
    check(parse({"set-vsync", "on", "--data-dir", "D:\\d"}).dataDir == "D:\\d", "set-vsync accepts --data-dir");
    const Args reparsed = parseArgs({"set-vsync", "on", "--data-dir", "C:\\Data Dir\\"});
    check(reparsed.error.empty(), "an app-built argument string parses back");
}

void testJson() {
    const auto flat = parseFlatJson("{ \"a\": \"x\\ny\\u00e9\\\"\", \"b\": 12, \"c\": true, \"d\": null, \"e\": -5 }");
    check(flat && flat->fields.size() == 5, "flat json parses");
    if(flat) {
        check(flat->find("a") && flat->find("a")->text == "x\ny\xC3\xA9\"", "string escapes and \\u are decoded to UTF-8");
        check(flat->find("b") && flat->find("b")->text == "12", "number");
        check(flat->find("c") && flat->find("c")->kind == JsonFlat::Field::Kind::Bool, "bool");
        check(flat->find("d") && flat->find("d")->kind == JsonFlat::Field::Kind::Null, "null");
    }
    check(!parseFlatJson("{\"a\":{\"b\":1}}"), "nesting is refused");
    check(!parseFlatJson("{\"a\":[1]}"), "arrays are refused");
    check(!parseFlatJson("{\"a\":1} x"), "trailing text is refused");
    check(!parseFlatJson("{\"a\":1"), "an unterminated object is refused");
    check(!parseFlatJson("{\"a\":\"\\q\"}"), "a bad escape is refused");
    check(!parseFlatJson(""), "empty text is refused");
    check(jsonEscape("a\"b\\c\n\x01") == "a\\\"b\\\\c\\n\\u0001", "json escaping");
}

Status sampleStatus() {
    Status status;
    status.available = true;
    status.state = State::On;
    status.userSet = true;
    status.value = kVsyncForceOn;
    status.profile = "Base Profile";
    status.driver = "610.60";
    status.elevated = false;
    status.restorePending = true;
    status.exitCode = 0;
    status.message = "say \"hi\"\nnext";
    return status;
}

void testStatusJson() {
    const Status status = sampleStatus();
    const auto back = parseStatusJson(statusJson(status));
    check(back.has_value(), "status json parses back");
    if(back) {
        check(back->available && back->state == State::On && back->userSet && back->value == kVsyncForceOn, "status fields survive");
        check(back->profile == "Base Profile" && back->driver == "610.60" && back->restorePending && !back->elevated, "status text fields survive");
        check(back->message == status.message, "a message with a quote and a newline survives");
    }
    check(statusJson(status).find("\"valueHex\":\"0x47814940\"") != std::string::npos, "status json carries the hex value");
    Status none;
    none.exitCode = static_cast<int>(ExitCode::NoDriver);
    none.message = "No NVIDIA driver was found.";
    const auto unavailable = parseStatusJson(statusJson(none));
    check(unavailable && !unavailable->available && unavailable->state == State::Unavailable && unavailable->exitCode == 2, "an unavailable status round trips");
    check(statusText(none).find("Not available") != std::string::npos, "statusText names Not available");
    check(statusText(status).find("On") != std::string::npos && statusText(status).find("0x47814940") != std::string::npos, "statusText names the mode and value");
    // A damaged or edited reply must not read as a live driver value.
    std::string liar = statusJson(none);
    const auto at = liar.find("\"available\":false");
    check(at != std::string::npos, "sample has available:false");
    liar.replace(at, 17, "\"available\":true");
    check(!parseStatusJson(liar), "available:true with state unavailable is refused");
    check(!parseStatusJson("{\"schema\":\"other\"}"), "a foreign schema is refused");
    check(!parseStatusJson("not json"), "garbage is refused");
    std::string wrongState = statusJson(status);
    wrongState.replace(wrongState.find("\"state\":\"on\""), 12, "\"state\":\"zz\"");
    check(!parseStatusJson(wrongState), "an unknown state name is refused");
}

Record sampleRecord(bool userSet, std::uint32_t previous) {
    Record record;
    record.profile = "Base Profile";
    record.previousUserSet = userSet;
    record.previousValue = previous;
    record.wrote = kVsyncForceOn;
    record.writtenAt = "2026-11-28T12:00:00Z";
    return record;
}

void testRecord() {
    for(const bool userSet : {false, true}) {
        const Record record = sampleRecord(userSet, kVsyncForceOff);
        const auto back = parseRecord(recordJson(record));
        check(back.has_value(), "record parses back");
        if(back) {
            check(back->previousUserSet == userSet && back->previousValue == kVsyncForceOff && back->wrote == kVsyncForceOn &&
                  back->settingId == kSettingVsyncMode && back->profile == "Base Profile" && back->writtenAt == record.writtenAt,
                  "record fields survive");
        }
    }
    check(recordJson(sampleRecord(false, kVsyncPassive)).find("\"settingIdHex\":\"0x00A879CF\"") != std::string::npos, "record names the setting id");
    std::string text = recordJson(sampleRecord(true, kVsyncForceOff));
    std::string other = text;
    other.replace(other.find("\"wrote\":" + std::to_string(kVsyncForceOn)), std::string("\"wrote\":" + std::to_string(kVsyncForceOn)).size(), "\"wrote\":5");
    check(!parseRecord(other), "a record whose wrote value is not Force on is refused");
    std::string unknown = text;
    unknown.replace(unknown.find("\"previousValue\":" + std::to_string(kVsyncForceOff)), std::string("\"previousValue\":" + std::to_string(kVsyncForceOff)).size(), "\"previousValue\":123");
    check(!parseRecord(unknown), "a record to restore an unknown VSync value is refused");
    std::string wrongId = text;
    wrongId.replace(wrongId.find("\"settingId\":" + std::to_string(kSettingVsyncMode)), std::string("\"settingId\":" + std::to_string(kSettingVsyncMode)).size(), "\"settingId\":7");
    check(!parseRecord(wrongId), "a record for another setting is refused");
    check(!parseRecord("{}") && !parseRecord("[]") && !parseRecord(""), "empty and foreign documents are refused");
}

void testPlans() {
    // Nothing was stored before: restoring deletes our value.
    const Record fresh = sampleRecord(false, kVsyncPassive);
    check(planRestore(fresh, true, kVsyncForceOn).kind == RestorePlan::Kind::DeleteSetting, "was default, still ours: delete");
    check(planRestore(fresh, false, kVsyncPassive).kind == RestorePlan::Kind::AlreadyRestored, "was default, is default: already restored");
    check(planRestore(fresh, true, kVsyncForceOff).kind == RestorePlan::Kind::ChangedSince, "was default, someone set Force off: leave it");
    // A user value was stored before: restoring writes exactly it back.
    const Record custom = sampleRecord(true, kVsyncForceOff);
    const auto write = planRestore(custom, true, kVsyncForceOn);
    check(write.kind == RestorePlan::Kind::WriteValue && write.value == kVsyncForceOff, "was Force off, still ours: write Force off back");
    check(planRestore(custom, true, kVsyncForceOff).kind == RestorePlan::Kind::AlreadyRestored, "was Force off, is Force off: already restored");
    check(planRestore(custom, false, kVsyncPassive).kind == RestorePlan::Kind::ChangedSince, "was Force off, now nothing stored: leave it");
    check(planRestore(custom, true, kVsyncFlipInterval2).kind == RestorePlan::Kind::ChangedSince, "was Force off, now every 2nd refresh: leave it");
    const Record explicitPassive = sampleRecord(true, kVsyncPassive);
    const auto passive = planRestore(explicitPassive, true, kVsyncForceOn);
    check(passive.kind == RestorePlan::Kind::WriteValue && passive.value == kVsyncPassive, "an explicit application-controlled value is written back, not deleted");

    check(planApply(std::nullopt, false, kVsyncPassive).kind == ApplyPlan::Kind::Write, "default: write");
    check(planApply(std::nullopt, true, kVsyncForceOff).kind == ApplyPlan::Kind::Write, "Force off: write");
    const auto already = planApply(std::nullopt, true, kVsyncForceOn);
    check(already.kind == ApplyPlan::Kind::AlreadyOn && !already.keepRecord, "Force on set by someone else: nothing to write and nothing to record");
    const auto ours = planApply(fresh, true, kVsyncForceOn);
    check(ours.kind == ApplyPlan::Kind::AlreadyOn && ours.keepRecord, "Force on that our record explains: keep the record");
    check(planApply(fresh, false, kVsyncPassive).kind == ApplyPlan::Kind::Write, "a stale record and a different value: write again with a new record");
}

// --- The executable ------------------------------------------------------------------------------------------------
struct Run { int exitCode = -1; std::string output; };

Run run(const fs::path& exe, const std::wstring& arguments) {
    Run result;
    SECURITY_ATTRIBUTES security{sizeof(security), nullptr, TRUE};
    HANDLE read = nullptr, write = nullptr;
    if(!CreatePipe(&read, &write, &security, 0))return result;
    SetHandleInformation(read, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdOutput = write;
    startup.hStdError = write;
    startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    std::wstring command = L"\"" + exe.wstring() + L"\" " + arguments;
    PROCESS_INFORMATION info{};
    const BOOL started = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &info);
    CloseHandle(write);
    if(!started){CloseHandle(read);return result;}
    char buffer[4096];
    DWORD got = 0;
    while(ReadFile(read, buffer, sizeof(buffer), &got, nullptr) && got)result.output.append(buffer, got);
    CloseHandle(read);
    WaitForSingleObject(info.hProcess, 30000);
    DWORD code = 0;
    GetExitCodeProcess(info.hProcess, &code);
    result.exitCode = static_cast<int>(code);
    CloseHandle(info.hProcess);
    CloseHandle(info.hThread);
    return result;
}

void testExecutable(const fs::path& exe, const fs::path& scratch) {
    check(fs::exists(exe), "the helper executable exists");
    const Run help = run(exe, L"--help");
    check(help.exitCode == 0 && help.output.find("set-vsync") != std::string::npos, "--help prints the usage and exits 0");
    const Run bad = run(exe, L"set-vsync maybe");
    check(bad.exitCode == static_cast<int>(ExitCode::Usage), "a bad value exits 1");
    check(run(exe, L"").exitCode == static_cast<int>(ExitCode::Usage), "no command exits 1");
    check(run(exe, L"get --json").exitCode == static_cast<int>(ExitCode::Usage), "get --json exits 1");

    // status --json: with an NVIDIA driver it reads (exit 0); without one it fails closed (exit 2). Either way the JSON
    // parses and agrees with the exit code. Nothing is written.
    std::error_code error;
    fs::remove_all(scratch, error);
    fs::create_directories(scratch / "empty", error);
    const Run status = run(exe, L"status --json --data-dir \"" + (scratch / "empty").wstring() + L"\"");
    const auto parsed = parseStatusJson(status.output);
    check(parsed.has_value(), "status --json prints a document the app can parse: " + status.output);
    if(parsed) {
        check(parsed->exitCode == status.exitCode, "the JSON exit code matches the process exit code");
        check(status.exitCode == 0 || status.exitCode == static_cast<int>(ExitCode::NoDriver) || status.exitCode == static_cast<int>(ExitCode::DriverError),
              "status exits 0, 2 or 3 and never crashes");
        check(parsed->available == (status.exitCode == 0), "available means exit 0");
        check(!parsed->restorePending, "no record, nothing pending");
        if(status.exitCode == static_cast<int>(ExitCode::NoDriver))
            check(parsed->state == State::Unavailable && !parsed->message.empty(), "no driver: Not available with a reason");
        std::printf("status exit %d: %s", status.exitCode, status.output.c_str());
    }
    const Run get = run(exe, L"get --data-dir \"" + (scratch / "empty").wstring() + L"\"");
    check(get.exitCode == status.exitCode, "get and status agree");
    check(get.output.find("NVIDIA global profile VSync:") != std::string::npos, "get prints one line starting with the setting");

    // A record is noticed (restorePending), an unreadable one is not trusted.
    fs::create_directories(scratch / "withrecord", error);
    {std::ofstream file(scratch / "withrecord" / "restore.json", std::ios::binary); file << recordJson(sampleRecord(false, kVsyncPassive));}
    const auto withRecord = parseStatusJson(run(exe, L"status --json --data-dir \"" + (scratch / "withrecord").wstring() + L"\"").output);
    check(withRecord && withRecord->restorePending, "a valid record shows as restorePending");
    fs::create_directories(scratch / "badrecord", error);
    {std::ofstream file(scratch / "badrecord" / "restore.json", std::ios::binary); file << "{\"schema\":\"nope\"}";}
    const auto badRecord = parseStatusJson(run(exe, L"status --json --data-dir \"" + (scratch / "badrecord").wstring() + L"\"").output);
    check(badRecord && !badRecord->restorePending, "an unreadable record is not reported as pending");
    check(readAll(scratch / "badrecord" / "restore.json") == "{\"schema\":\"nope\"}", "status never touches a record");
    fs::remove_all(scratch, error);
}
}  // namespace

int main(int argc, char** argv) {
    if(argc < 4) {
        std::fprintf(stderr, "usage: xmb-gpu-vsync-tests <third_party/nvapi> <xmb-gpu-profile.exe> <scratch folder>\n");
        return 2;
    }
    testInterfaceIds(argv[1]);
    testStates();
    testArgs();
    testJson();
    testStatusJson();
    testRecord();
    testPlans();
    testExecutable(argv[2], argv[3]);
    if(failures) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("gpu vsync tests passed\n");
    return 0;
}

#include "gpu_vsync.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>

namespace xmb::gpuvsync {

bool isKnownVsyncValue(std::uint32_t value) {
    for(const auto known:{kVsyncPassive,kVsyncForceOff,kVsyncForceOn,kVsyncFlipInterval2,kVsyncFlipInterval3,kVsyncFlipInterval4,kVsyncVirtual})
        if(value==known)return true;
    return false;
}

State stateFromReading(bool userSet, std::uint32_t value) {
    if(!userSet)return State::Default;
    switch(value) {
    case kVsyncForceOn:return State::On;
    case kVsyncForceOff:return State::Off;
    case kVsyncPassive:return State::Default;
    default:return State::Other;
    }
}

const char* stateName(State state) {
    switch(state) {
    case State::On:return "on";
    case State::Default:return "default";
    case State::Off:return "off";
    case State::Other:return "other";
    case State::Unavailable:break;
    }
    return "unavailable";
}

const char* stateLabel(State state) {
    switch(state) {
    case State::On:return "On";
    case State::Default:return "Application default";
    case State::Off:return "Force off";
    case State::Other:return "Other";
    case State::Unavailable:break;
    }
    return "Not available";
}

std::optional<State> stateFromName(const std::string& name) {
    for(const State state:{State::On,State::Default,State::Off,State::Other,State::Unavailable})
        if(name==stateName(state))return state;
    return std::nullopt;
}

std::string valueHex(std::uint32_t value) {
    char buffer[16];
    std::snprintf(buffer,sizeof(buffer),"0x%08X",static_cast<unsigned>(value));
    return buffer;
}

std::string exitCodeText(int code) {
    switch(static_cast<ExitCode>(code)) {
    case ExitCode::Ok:return "Done.";
    case ExitCode::Usage:return "The helper was started with arguments it does not understand. Nothing was changed.";
    case ExitCode::NoDriver:return "No NVIDIA driver answered. Nothing was changed.";
    case ExitCode::DriverError:return "The NVIDIA driver refused the change. Nothing was changed.";
    case ExitCode::NeedsAdmin:return "Windows did not grant administrator rights, so the driver refused the change. Nothing was changed.";
    case ExitCode::RecordError:return "The note of the previous setting could not be written or read, so the driver was left alone. Nothing was changed.";
    }
    return "The helper ended with an unexpected result ("+std::to_string(code)+"). Check the state shown on the row.";
}

// --- The command line ----------------------------------------------------------------------------------------------
Args parseArgs(const std::vector<std::string>& args) {
    Args out;
    std::vector<std::string> words;
    for(std::size_t i=0;i<args.size();++i) {
        const std::string& arg=args[i];
        if(arg=="--json"){out.json=true;continue;}
        if(arg=="--data-dir") {
            if(i+1>=args.size() || args[i+1].empty()){out.error="--data-dir needs a folder";return out;}
            out.dataDir=args[++i];
            continue;
        }
        if(arg=="--help" || arg=="-h" || arg=="/?" || arg=="help"){out.command=Command::Help;return out;}
        if(arg.size()>1 && arg[0]=='-'){out.error="unknown option "+arg;return out;}
        words.push_back(arg);
    }
    if(words.empty()){out.error="no command";return out;}
    const std::string& command=words[0];
    if(command=="get" || command=="status") {
        if(words.size()!=1){out.error=command+" takes no arguments";return out;}
        if(command=="get" && out.json){out.error="get has no --json form; use status --json";return out;}
        out.command=command=="get"?Command::Get:Command::Status;
        return out;
    }
    if(command=="set-vsync") {
        if(words.size()!=2){out.error="set-vsync needs exactly one of: on, default";return out;}
        if(out.json){out.error="set-vsync has no --json form; read the result with status --json";return out;}
        if(words[1]=="on")out.target=Target::On;
        else if(words[1]=="default")out.target=Target::Default;
        else{out.error="set-vsync: \""+words[1]+"\" is not on or default";return out;}
        out.command=Command::SetVsync;
        return out;
    }
    out.error="unknown command "+command;
    return out;
}

std::string usageText() {
    return
        "xmb-gpu-profile: read or change the NVIDIA driver's VSync mode in the GLOBAL profile (no other profile is touched)\n"
        "\n"
        "  xmb-gpu-profile get                    print the current mode\n"
        "  xmb-gpu-profile status [--json]        the mode, driver, profile, elevation and restore record\n"
        "  xmb-gpu-profile set-vsync on           force VSync on for every game (needs administrator rights)\n"
        "  xmb-gpu-profile set-vsync default      put back what was there before set-vsync on (administrator)\n"
        "\n"
        "  --data-dir <folder>   where the restore record is kept (default: %ProgramData%\\XMB\\gpu-profile)\n"
        "\n"
        "Exit codes: 0 ok, 1 usage, 2 no NVIDIA driver, 3 driver error, 4 administrator rights needed, 5 restore record error.\n"
        "From a normal prompt: powershell -Command \"Start-Process xmb-gpu-profile.exe 'set-vsync on' -Verb RunAs -Wait\"\n";
}

std::string elevatedArguments(Target target, const std::string& dataDir) {
    std::string text=target==Target::On?"set-vsync on":"set-vsync default";
    if(!dataDir.empty() && dataDir.find('"')==std::string::npos) {
        std::string quoted=dataDir;
        // A trailing backslash would escape the closing quote.
        if(quoted.back()=='\\')quoted+='\\';
        text+=" --data-dir \""+quoted+"\"";
    }
    return text;
}

// --- JSON ----------------------------------------------------------------------------------------------------------
std::string jsonEscape(const std::string& text) {
    std::string out;
    for(const char raw:text) {
        const unsigned char c=static_cast<unsigned char>(raw);
        switch(c) {
        case '"':out+="\\\"";break;
        case '\\':out+="\\\\";break;
        case '\n':out+="\\n";break;
        case '\r':out+="\\r";break;
        case '\t':out+="\\t";break;
        default:
            if(c<0x20){char buffer[8];std::snprintf(buffer,sizeof(buffer),"\\u%04x",static_cast<unsigned>(c));out+=buffer;}
            else out+=raw;
        }
    }
    return out;
}

const JsonFlat::Field* JsonFlat::find(const std::string& key) const {
    for(const auto& field:fields)if(field.key==key)return &field;
    return nullptr;
}

namespace {
void appendUtf8(std::string& out, unsigned code) {
    if(code<0x80)out+=static_cast<char>(code);
    else if(code<0x800){out+=static_cast<char>(0xC0|(code>>6));out+=static_cast<char>(0x80|(code&0x3F));}
    else{out+=static_cast<char>(0xE0|(code>>12));out+=static_cast<char>(0x80|((code>>6)&0x3F));out+=static_cast<char>(0x80|(code&0x3F));}
}
struct Reader {
    const std::string& text;
    std::size_t pos=0;
    void skip(){while(pos<text.size() && std::isspace(static_cast<unsigned char>(text[pos])))++pos;}
    bool eat(char c){skip();if(pos<text.size() && text[pos]==c){++pos;return true;}return false;}
    bool string(std::string& out) {
        skip();
        if(pos>=text.size() || text[pos]!='"')return false;
        ++pos;
        out.clear();
        while(pos<text.size()) {
            const char c=text[pos++];
            if(c=='"')return true;
            if(c!='\\'){out+=c;continue;}
            if(pos>=text.size())return false;
            const char e=text[pos++];
            switch(e) {
            case '"':out+='"';break;
            case '\\':out+='\\';break;
            case '/':out+='/';break;
            case 'n':out+='\n';break;
            case 'r':out+='\r';break;
            case 't':out+='\t';break;
            case 'b':out+='\b';break;
            case 'f':out+='\f';break;
            case 'u': {
                if(pos+4>text.size())return false;
                unsigned code=0;
                for(int i=0;i<4;++i) {
                    const char h=text[pos++];
                    code<<=4;
                    if(h>='0' && h<='9')code|=static_cast<unsigned>(h-'0');
                    else if(h>='a' && h<='f')code|=static_cast<unsigned>(h-'a'+10);
                    else if(h>='A' && h<='F')code|=static_cast<unsigned>(h-'A'+10);
                    else return false;
                }
                appendUtf8(out,code);
                break;
            }
            default:return false;
            }
        }
        return false;
    }
};
}

std::optional<JsonFlat> parseFlatJson(const std::string& text) {
    Reader reader{text};
    JsonFlat out;
    if(!reader.eat('{'))return std::nullopt;
    if(reader.eat('}')) {reader.skip();return reader.pos==text.size()?std::optional<JsonFlat>(out):std::nullopt;}
    for(;;) {
        JsonFlat::Field field;
        if(!reader.string(field.key) || !reader.eat(':'))return std::nullopt;
        reader.skip();
        if(reader.pos>=text.size())return std::nullopt;
        const char c=text[reader.pos];
        if(c=='"') {
            field.kind=JsonFlat::Field::Kind::String;
            if(!reader.string(field.text))return std::nullopt;
        } else if(text.compare(reader.pos,4,"true")==0){field.kind=JsonFlat::Field::Kind::Bool;field.text="true";reader.pos+=4;}
        else if(text.compare(reader.pos,5,"false")==0){field.kind=JsonFlat::Field::Kind::Bool;field.text="false";reader.pos+=5;}
        else if(text.compare(reader.pos,4,"null")==0){field.kind=JsonFlat::Field::Kind::Null;reader.pos+=4;}
        else if(c=='-' || std::isdigit(static_cast<unsigned char>(c))) {
            const std::size_t start=reader.pos;
            while(reader.pos<text.size() && (std::isdigit(static_cast<unsigned char>(text[reader.pos])) || text[reader.pos]=='-'))++reader.pos;
            field.kind=JsonFlat::Field::Kind::Number;
            field.text=text.substr(start,reader.pos-start);
        } else return std::nullopt;   // an object or an array: not a flat document
        out.fields.push_back(std::move(field));
        if(reader.eat(','))continue;
        if(!reader.eat('}'))return std::nullopt;
        reader.skip();
        return reader.pos==text.size()?std::optional<JsonFlat>(out):std::nullopt;
    }
}

namespace {
const char* boolText(bool value){return value?"true":"false";}
std::string quoted(const std::string& text){return "\""+jsonEscape(text)+"\"";}

bool stringField(const JsonFlat& json,const char* key,std::string& out) {
    const auto* field=json.find(key);
    if(!field || field->kind!=JsonFlat::Field::Kind::String)return false;
    out=field->text;
    return true;
}
bool boolField(const JsonFlat& json,const char* key,bool& out) {
    const auto* field=json.find(key);
    if(!field || field->kind!=JsonFlat::Field::Kind::Bool)return false;
    out=field->text=="true";
    return true;
}
bool numberField(const JsonFlat& json,const char* key,long long& out) {
    const auto* field=json.find(key);
    if(!field || field->kind!=JsonFlat::Field::Kind::Number)return false;
    char* end=nullptr;
    out=std::strtoll(field->text.c_str(),&end,10);
    return end && *end=='\0' && !field->text.empty();
}
bool u32Field(const JsonFlat& json,const char* key,std::uint32_t& out) {
    long long number=0;
    if(!numberField(json,key,number) || number<0 || number>0xFFFFFFFFLL)return false;
    out=static_cast<std::uint32_t>(number);
    return true;
}
constexpr const char* kStatusSchema="xmb-gpu-profile/1";
constexpr const char* kRecordSchema="xmb-gpu-profile-restore/1";
}

std::string statusJson(const Status& status) {
    std::string out="{";
    out+="\"schema\":"+quoted(kStatusSchema);
    out+=",\"available\":"+std::string(boolText(status.available));
    out+=",\"state\":"+quoted(stateName(status.state));
    out+=",\"label\":"+quoted(stateLabel(status.state));
    out+=",\"userSet\":"+std::string(boolText(status.userSet));
    out+=",\"value\":"+std::to_string(status.value);
    out+=",\"valueHex\":"+quoted(valueHex(status.value));
    out+=",\"profile\":"+quoted(status.profile);
    out+=",\"driver\":"+quoted(status.driver);
    out+=",\"elevated\":"+std::string(boolText(status.elevated));
    out+=",\"restorePending\":"+std::string(boolText(status.restorePending));
    out+=",\"exitCode\":"+std::to_string(status.exitCode);
    out+=",\"message\":"+quoted(status.message);
    out+="}";
    return out;
}

std::optional<Status> parseStatusJson(const std::string& text) {
    const auto json=parseFlatJson(text);
    if(!json)return std::nullopt;
    std::string schema,stateText;
    if(!stringField(*json,"schema",schema) || schema!=kStatusSchema)return std::nullopt;
    Status status;
    long long exitCode=0;
    if(!boolField(*json,"available",status.available) || !stringField(*json,"state",stateText) ||
       !boolField(*json,"userSet",status.userSet) || !u32Field(*json,"value",status.value) ||
       !stringField(*json,"profile",status.profile) || !stringField(*json,"driver",status.driver) ||
       !boolField(*json,"elevated",status.elevated) || !boolField(*json,"restorePending",status.restorePending) ||
       !numberField(*json,"exitCode",exitCode) || !stringField(*json,"message",status.message))return std::nullopt;
    const auto state=stateFromName(stateText);
    if(!state)return std::nullopt;
    status.state=*state;
    status.exitCode=static_cast<int>(exitCode);
    // "available" and the state must agree, so a damaged or hand-edited reply cannot read as a live driver value.
    if(status.available==(status.state==State::Unavailable))return std::nullopt;
    return status;
}

std::string statusText(const Status& status) {
    std::string out="NVIDIA global profile VSync: ";
    out+=stateLabel(status.state);
    out+="\n";
    if(status.available) {
        out+="  value:    "+valueHex(status.value)+(status.userSet?" (set in the profile)":" (the driver's own default)")+"\n";
        out+="  profile:  "+status.profile+"\n";
        if(!status.driver.empty())out+="  driver:   "+status.driver+"\n";
        out+=std::string("  restore:  ")+(status.restorePending?"a restore record is waiting (set-vsync default puts it back)":"no restore record")+"\n";
        out+=std::string("  elevated: ")+(status.elevated?"yes":"no (set-vsync needs yes)")+"\n";
    }
    if(!status.message.empty())out+="  "+status.message+"\n";
    return out;
}

// --- The record ----------------------------------------------------------------------------------------------------
std::string recordJson(const Record& record) {
    std::string out="{";
    out+="\"schema\":"+quoted(kRecordSchema);
    out+=",\"settingId\":"+std::to_string(record.settingId);
    out+=",\"settingIdHex\":"+quoted(valueHex(record.settingId));
    out+=",\"profile\":"+quoted(record.profile);
    out+=",\"previousUserSet\":"+std::string(boolText(record.previousUserSet));
    out+=",\"previousValue\":"+std::to_string(record.previousValue);
    out+=",\"previousValueHex\":"+quoted(valueHex(record.previousValue));
    out+=",\"wrote\":"+std::to_string(record.wrote);
    out+=",\"writtenAt\":"+quoted(record.writtenAt);
    out+="}\n";
    return out;
}

std::optional<Record> parseRecord(const std::string& text) {
    const auto json=parseFlatJson(text);
    if(!json)return std::nullopt;
    std::string schema;
    if(!stringField(*json,"schema",schema) || schema!=kRecordSchema)return std::nullopt;
    Record record;
    if(!u32Field(*json,"settingId",record.settingId) || record.settingId!=kSettingVsyncMode ||
       !stringField(*json,"profile",record.profile) || !boolField(*json,"previousUserSet",record.previousUserSet) ||
       !u32Field(*json,"previousValue",record.previousValue) || !u32Field(*json,"wrote",record.wrote) ||
       !stringField(*json,"writtenAt",record.writtenAt))return std::nullopt;
    if(record.wrote!=kVsyncForceOn || (record.previousUserSet && !isKnownVsyncValue(record.previousValue)))return std::nullopt;
    return record;
}

RestorePlan planRestore(const Record& record, bool currentUserSet, std::uint32_t currentValue) {
    RestorePlan plan;
    if(currentUserSet && currentValue==record.wrote) {
        if(record.previousUserSet){plan.kind=RestorePlan::Kind::WriteValue;plan.value=record.previousValue;}
        else plan.kind=RestorePlan::Kind::DeleteSetting;
        return plan;
    }
    const bool backToPrevious=currentUserSet==record.previousUserSet && (!currentUserSet || currentValue==record.previousValue);
    plan.kind=backToPrevious?RestorePlan::Kind::AlreadyRestored:RestorePlan::Kind::ChangedSince;
    return plan;
}

ApplyPlan planApply(const std::optional<Record>& record, bool currentUserSet, std::uint32_t currentValue) {
    ApplyPlan plan;
    if(currentUserSet && currentValue==kVsyncForceOn) {
        plan.kind=ApplyPlan::Kind::AlreadyOn;
        // The old record is only worth keeping when it explains this Force on, i.e. we are the ones who wrote it.
        plan.keepRecord=record.has_value() && record->wrote==kVsyncForceOn;
    }
    return plan;
}

}  // namespace xmb::gpuvsync

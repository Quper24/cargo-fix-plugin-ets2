#include "shared_jobs.h"
#include <Windows.h>
#include <winhttp.h>
#include <roapi.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <wincred.h>
#include <wincodec.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <atomic>
#include <chrono>
#include <cstring>
#include <future>
#include <fstream>
#include "convoy_schedule.h"
#include <tuple>
#include <array>
#include <charconv>
#include <mutex>
#include <ctime>
#include <unordered_set>
#include <stdexcept>

namespace shared_jobs {
namespace {
using namespace winrt::Windows::Data::Json;
struct Endpoint {
    std::wstring host;
    INTERNET_PORT port = 0;
    bool secure = false;
};
struct Handle {
    HINTERNET value;
    explicit Handle(HINTERNET handle) : value(handle) {}
    ~Handle() { if(value) WinHttpCloseHandle(value); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};
struct Response {
    DWORD status = 0;
    std::string json;
    bool sent = false;
    bool via_ip = false;
};
constexpr wchar_t public_host[]=L"logistic.qupersimulator.com";
constexpr wchar_t legacy_host[]=L"logistic.qupersimulator.ru";
constexpr wchar_t backup_host[]=L"193.148.59.17";
bool HasIpFallback(const Endpoint& site) {
    return site.secure && site.port==443 &&
        (_wcsicmp(site.host.c_str(),public_host)==0 || _wcsicmp(site.host.c_str(),legacy_host)==0);
}
// Requests run on one worker at a time. Reset the preference on plugin reload.
bool prefer_ip=false;
struct Apartment {
    Apartment() { winrt::init_apartment(); }
    ~Apartment() {
        // The next request can run in a new apartment after this worker exits.
        winrt::clear_factory_cache();
        winrt::uninit_apartment();
    }
};

std::optional<Endpoint> endpoint;
std::shared_ptr<const CurrentJob> current_job = std::make_shared<const CurrentJob>();
std::filesystem::path settings, credentials;
bool enabled_in_settings = true;
std::future<Result> pending;
// Odd epochs are visible. Reopening must not revive requests from the previous window.
std::atomic<unsigned long long> menu_epoch{0};
thread_local unsigned long long worker_epoch=0;
std::string retry_key;
std::optional<Job> retry_job;
std::string convoy_retry_payload,convoy_retry_company,convoy_retry_id,convoy_retry_job;

bool SameJob(const Job& a, const Job& b) {
    return std::tie(a.american,a.origin,a.destination,a.cargo,a.all_cargos,a.delivery_time_x4) ==
           std::tie(b.american,b.origin,b.destination,b.cargo,b.all_cargos,b.delivery_time_x4) &&
           a.pickup==b.pickup;
}

std::optional<Endpoint> ParseEndpoint(const std::wstring& url) {
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength =
        parts.dwUserNameLength = parts.dwPasswordLength = static_cast<DWORD>(-1);
    if(!WinHttpCrackUrl(url.c_str(),0,0,&parts) || !parts.dwHostNameLength ||
        parts.dwExtraInfoLength || parts.dwUserNameLength || parts.dwPasswordLength ||
        (parts.dwUrlPathLength && std::wstring_view(parts.lpszUrlPath,parts.dwUrlPathLength)!=L"/")) return {};
    std::wstring host(parts.lpszHostName,parts.dwHostNameLength);
    const bool secure = parts.nScheme == INTERNET_SCHEME_HTTPS;
    if(!secure && (parts.nScheme != INTERNET_SCHEME_HTTP || host != L"127.0.0.1")) return {};
    if(host.size()>253 ||
       host.find_first_not_of(L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-")!=std::wstring::npos)
        return {};
    return Endpoint{std::move(host),parts.nPort,secure};
}

Response RequestOnce(const Endpoint& site, const wchar_t* verb, const std::wstring& route,
                     const std::wstring& headers, std::string& body,std::size_t max_response) {
    Handle session(WinHttpOpen(L"CargoControl/1",WINHTTP_ACCESS_TYPE_NO_PROXY,
        WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0));
    if(!session.value || !WinHttpSetTimeouts(session.value,1500,2000,2000,2500)) return {};
    Handle connection(WinHttpConnect(session.value,site.host.c_str(),site.port,0));
    if(!connection.value) return {};
    const auto path=!route.empty() && route.front()==L'/'?route:L"/api/v1/"+route;
    Handle request(WinHttpOpenRequest(connection.value,verb,path.c_str(),
        nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,site.secure ? WINHTTP_FLAG_SECURE : 0));
    DWORD disabled = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    if(!request.value || !WinHttpSetOption(request.value,WINHTTP_OPTION_DISABLE_FEATURE,&disabled,sizeof(disabled))) return {};
    const auto size = static_cast<DWORD>(body.size());
    if(!(worker_epoch & 1) || worker_epoch!=menu_epoch.load()) return {};
    if(!WinHttpSendRequest(request.value,headers.empty()?WINHTTP_NO_ADDITIONAL_HEADERS:headers.c_str(),
        static_cast<DWORD>(headers.size()),body.empty()?WINHTTP_NO_REQUEST_DATA:body.data(),size,size,0) ||
        !WinHttpReceiveResponse(request.value,nullptr)) {
        const auto error=GetLastError();
        const bool before_send=error==ERROR_WINHTTP_NAME_NOT_RESOLVED || error==ERROR_WINHTTP_CANNOT_CONNECT ||
            error==ERROR_WINHTTP_SECURE_FAILURE;
        return {0,{},!before_send};
    }

    Response response;
    response.sent=true;
    DWORD length = sizeof(response.status);
    if(!WinHttpQueryHeaders(request.value,WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX,&response.status,&length,WINHTTP_NO_HEADER_INDEX)) return {0,{},true};
    char buffer[2048];
    const auto deadline = GetTickCount64() + 5000;
    DWORD read = 0;
    do {
        if(GetTickCount64() > deadline || !WinHttpReadData(request.value,buffer,sizeof(buffer),&read) ||
            response.json.size() + read > max_response) return {0,{},true};
        response.json.append(buffer,read);
    } while(read);
    return response;
}

Response Request(const Endpoint& site,const wchar_t* verb,const std::wstring& route,
                 const std::wstring& headers={},std::string body={},std::size_t max_response=8192) {
    if(!HasIpFallback(site))
        return RequestOnce(site,verb,route,headers,body,max_response);
    auto attempt=[&](bool ip) {
        const Endpoint address=ip ? Endpoint{backup_host,443,true} : site;
        auto response=RequestOnce(address,verb,route,headers,body,max_response);
        response.via_ip=ip;
        return response;
    };
    auto result=attempt(prefer_ip);
    if(result.status) return result;
    // A lost response can mean a write has already committed.
    const bool repeatable=wcscmp(verb,L"GET")==0 || wcscmp(verb,L"PUT")==0 ||
        route==L"logistic/pairings" || (route==L"shared-jobs" &&
        headers.find(L"Idempotency-Key: ")!=std::wstring::npos);
    if(result.sent && !repeatable) {
        prefer_ip=!prefer_ip;
        return result;
    }
    auto alternate=attempt(!prefer_ip);
    if(alternate.status) prefer_ip=alternate.via_ip;
    return alternate;
}

bool ValidToken(std::wstring_view token) {
    return token.size()==43 && token.find_first_not_of(
        L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-")==std::wstring_view::npos;
}

std::string NormalizeCode(std::string_view code) {
    const auto first = code.find_first_not_of(" \t\r\n");
    if(first==std::string_view::npos) return {};
    code = code.substr(first,code.find_last_not_of(" \t\r\n")-first+1);
    if(code.size()!=8 && (code.size()!=9 || code[4]!='-')) return {};
    std::string result;
    for(std::size_t i=0; i<code.size(); ++i) {
        if(i==4) {
            result += '-';
            if(code.size()==9) continue;
        }
        const char c = code[i]>='a' && code[i]<='z' ? char(code[i]-'a'+'A') : code[i];
        if(std::string_view("23456789ABCDEFGHJKLMNPQRSTUVWXYZ").find(c)==std::string_view::npos) return {};
        result += c;
    }
    return result;
}

bool ValidId(std::string_view value) {
    return !value.empty() && value.size()<=512 &&
        std::all_of(value.begin(),value.end(),[](char c){ return c>='!' && c<='~'; });
}

bool ValidUuid(std::string_view value) {
    if(value.size()!=36) return false;
    for(std::size_t i=0;i<value.size();++i) {
        const char c=value[i];
        if(i==8 || i==13 || i==18 || i==23) {
            if(c!='-') return false;
        } else if(std::string_view("0123456789abcdefABCDEF").find(c)==std::string_view::npos) return false;
    }
    return true;
}

JsonObject Encode(const Job& job) {
    JsonObject object;
    object.SetNamedValue(L"version",JsonValue::CreateNumberValue(1));
    object.SetNamedValue(L"game",JsonValue::CreateStringValue(job.american ? L"ats" : L"ets2"));
    object.SetNamedValue(L"origin",JsonValue::CreateStringValue(winrt::to_hstring(job.origin)));
    object.SetNamedValue(L"destination",JsonValue::CreateStringValue(winrt::to_hstring(job.destination)));
    object.SetNamedValue(L"cargo",JsonValue::CreateStringValue(winrt::to_hstring(job.cargo)));
    object.SetNamedValue(L"all_cargos",JsonValue::CreateBooleanValue(job.all_cargos));
    object.SetNamedValue(L"delivery_time_x4",JsonValue::CreateBooleanValue(job.delivery_time_x4));
    return object;
}

std::optional<Job> Decode(const JsonObject& object) {
    if((object.Size()!=7 && !(object.Size()==9 && object.HasKey(L"pickup") && object.HasKey(L"pickup_expires_unix"))) || object.GetNamedNumber(L"version")!=1) return {};
    const auto game = object.GetNamedString(L"game");
    if(game!=L"ets2" && game!=L"ats") return {};
    Job job;
    job.american = game==L"ats";
    job.origin = winrt::to_string(object.GetNamedString(L"origin"));
    job.destination = winrt::to_string(object.GetNamedString(L"destination"));
    job.cargo = winrt::to_string(object.GetNamedString(L"cargo"));
    job.all_cargos = object.GetNamedBoolean(L"all_cargos");
    job.delivery_time_x4 = object.GetNamedBoolean(L"delivery_time_x4");
    if(!ValidId(job.origin) || !ValidId(job.destination) || !ValidId(job.cargo) || job.origin==job.destination) return {};
    if(object.HasKey(L"pickup")){
        const auto point=object.GetNamedObject(L"pickup");
        job.pickup={point.GetNamedNumber(L"x"),point.GetNamedNumber(L"y"),
                    point.GetNamedNumber(L"z"),point.GetNamedNumber(L"heading")};
        job.pickup_expires_unix=object.GetNamedNumber(L"pickup_expires_unix");
        if(!job.pickup.Valid() || !std::isfinite(job.pickup_expires_unix) || job.pickup_expires_unix<=0)return {};
    }
    return job;
}

JsonObject Parse(const Response& response) {
    return JsonObject::Parse(winrt::to_hstring(response.json));
}

Result Failure(const Response& response) {
    if(!response.status || response.status>=500) return Result(Status::Offline);
    if(response.status==404) return Result(Status::CodeUnavailable);
    if(response.status==429) {
        return Result(Parse(response).GetNamedString(L"error",L"")==L"publication_cooldown" ?
            Status::Cooldown : Status::RateLimited);
    }
    return Result(Status::InvalidResponse);
}

Result LogisticFailure(const Response& response) {
    if(response.status==404) {
        JsonObject body{nullptr};
        const bool unavailable=JsonObject::TryParse(winrt::to_hstring(response.json),body) &&
            body.GetNamedString(L"error",L"")==L"convoy_unavailable";
        return Result(unavailable ? Status::ConvoyUnavailable : Status::ConvoysUnavailable);
    }
    if(response.status==401 || response.status==403 || response.status==400 || response.status==409) {
        const auto error=Parse(response).GetNamedString(L"error",L"");
        if(error==L"invalid_pairing") return Result(Status::InvalidPairing);
        if(error==L"invalid_moscow_time" || error==L"invalid_convoy_window") return Result(Status::InvalidConvoyWindow);
        if(error==L"active_convoy_limit") return Result(Status::ConvoyLimit);
        if(error==L"schedule_changed") return Result(Status::ScheduleChanged);
        if(error==L"active_job_limit") return Result(Status::ActiveJobLimit);
        if(error==L"invalid_convoy_title" || error==L"invalid_convoy_description") return Result(Status::InvalidConvoyDetails);
        if(response.status==401) return Result(Status::LogisticLoginRequired);
        if(response.status==403) return Result(Status::LogisticPermissionRequired);
    }
    return Failure(response);
}

std::wstring SiteOrigin(const Endpoint& site) {
    const auto scheme=site.secure ? L"https://" : L"http://";
    return scheme+site.host+((site.secure && site.port==443) || (!site.secure && site.port==80)
                           ? std::wstring{} : L":"+std::to_wstring(site.port));
}

std::wstring CredentialKey(const Endpoint& site) { return L"Cargo Control Logistic "+SiteOrigin(site); }

std::wstring LoadLogisticToken(const Endpoint& site) {
    PCREDENTIALW saved=nullptr;
    if(!CredReadW(CredentialKey(site).c_str(),CRED_TYPE_GENERIC,0,&saved)) return {};
    std::wstring token;
    if(saved->CredentialBlobSize==43*sizeof(wchar_t)) {
        token.resize(43);
        std::memcpy(token.data(),saved->CredentialBlob,saved->CredentialBlobSize);
    }
    CredFree(saved);
    return ValidToken(token) ? token : std::wstring{};
}

bool SaveLogisticToken(const Endpoint& site,std::wstring token) {
    auto key=CredentialKey(site);
    CREDENTIALW item{};
    item.Type=CRED_TYPE_GENERIC;
    item.TargetName=key.data();
    item.Persist=CRED_PERSIST_LOCAL_MACHINE;
    item.CredentialBlobSize=static_cast<DWORD>(token.size()*sizeof(wchar_t));
    item.CredentialBlob=reinterpret_cast<LPBYTE>(token.data());
    return CredWriteW(&item,0)!=FALSE;
}

Result ReadCompanies(const Response& response) {
    Result result(Status::Ok);
    const auto companies=JsonArray::Parse(winrt::to_hstring(response.json));
    for(std::uint32_t i=0;i<companies.Size();++i) {
        const auto entry=companies.GetObjectAt(i);
        Company company{winrt::to_string(entry.GetNamedString(L"id")),winrt::to_string(entry.GetNamedString(L"name"))};
        company.number=int(entry.GetNamedNumber(L"number",0));
        company.logo_version=int(entry.GetNamedNumber(L"logo_version",0));
        company.website=winrt::to_string(entry.GetNamedString(L"website",L""));
        if(company.number>0)company.name="["+std::to_string(company.number)+"] "+company.name;
        if(!ValidUuid(company.id) || company.name.empty()) return Result(Status::InvalidResponse);
        result.companies.push_back(std::move(company));
    }
    return result;
}

Result PublishOnWorker(const Endpoint& site, const std::filesystem::path& path, const Job& job, const std::string& key) {
    const auto prefix = std::wstring(site.secure ? L"https://" : L"http://") + site.host +
        L":" + std::to_wstring(site.port) + L"|";
    wchar_t saved[512]{};
    GetPrivateProfileStringW(L"Installation",L"Credential",L"",saved,512,path.c_str());
    const std::wstring_view record(saved);
    std::wstring token;
    if(record.substr(0,prefix.size())==prefix) token=record.substr(prefix.size());
    auto payload=Encode(job);
    if(job.pickup.Valid()){
        JsonObject point;
        point.SetNamedValue(L"x",JsonValue::CreateNumberValue(job.pickup.x));
        point.SetNamedValue(L"y",JsonValue::CreateNumberValue(job.pickup.y));
        point.SetNamedValue(L"z",JsonValue::CreateNumberValue(job.pickup.z));
        point.SetNamedValue(L"heading",JsonValue::CreateNumberValue(job.pickup.heading));
        payload.SetNamedValue(L"pickup",point);
    }
    const auto body = winrt::to_string(payload.Stringify());
    for(int attempt=0; attempt<2; ++attempt) {
        if(!ValidToken(token)) {
            const auto response = Request(site,L"POST",L"installations");
            if(response.status!=201) return Failure(response);
            token = Parse(response).GetNamedString(L"token").c_str();
            if(!ValidToken(token)) return Result(Status::InvalidResponse);
            if(!WritePrivateProfileStringW(L"Installation",L"Credential",(prefix+token).c_str(),path.c_str()))
                return Result(Status::StorageError);
        }
        const auto headers = L"Content-Type: application/json\r\nAuthorization: Bearer " + token +
            L"\r\nIdempotency-Key: " + std::wstring(key.begin(),key.end()) + L"\r\n";
        const auto response = Request(site,L"POST",L"shared-jobs",headers,body);
        if(response.status==401) { token.clear(); continue; }
        if(response.status!=200) return Failure(response);
        Result result(Status::Ok);
        result.code = NormalizeCode(winrt::to_string(Parse(response).GetNamedString(L"code")));
        return result.code.empty() ? Result(Status::InvalidResponse) : result;
    }
    return Result(Status::InvalidResponse);
}

std::string NewKey() {
    unsigned char bytes[16]{};
    if(BCryptGenRandom(nullptr,bytes,sizeof(bytes),BCRYPT_USE_SYSTEM_PREFERRED_RNG)!=0) return {};
    const char hex[] = "0123456789abcdef";
    std::string key;
    for(auto byte:bytes) { key += hex[byte>>4]; key += hex[byte&15]; }
    return key;
}

std::string NewUuid() {
    auto key=NewKey();
    if(key.empty()) return {};
    key[12]='4';
    key[16]="89ab"[static_cast<unsigned char>(key[16])%4];
    return key.substr(0,8)+"-"+key.substr(8,4)+"-"+key.substr(12,4)+"-"+key.substr(16,4)+"-"+key.substr(20);
}

template<class Work>
bool Start(Work work) {
    if(pending.valid() || !(menu_epoch.load() & 1)) return false;
    try {
        pending = std::async(std::launch::async,[work=std::move(work),epoch=menu_epoch.load()] {
            worker_epoch=epoch;
            try { Apartment apartment; return work(); }
            catch(...) { return Result(Status::InvalidResponse); }
        });
        return true;
    } catch(...) { return false; }
}
}

void Initialize(const std::filesystem::path& directory) {
    prefer_ip=false;
    settings = directory/L"CargoControl.ini";
    credentials = directory/L"CargoControl-installation.ini";
    enabled_in_settings = GetPrivateProfileIntW(L"SharedJobs",L"Enabled",1,settings.c_str())!=0;
    wchar_t url[512]{};
    const auto default_url=std::wstring(L"https://")+public_host;
    const auto length = GetPrivateProfileStringW(L"SharedJobs",L"Server",default_url.c_str(),url,512,settings.c_str());
    endpoint = length<511 ? ParseEndpoint(url) : std::nullopt;
}

namespace {
std::future<UpdateNotice> checking;
std::atomic<bool> update_open{false};
UpdateNotice update_notice;
std::time_t next_check=0;
bool VersionParts(std::string_view text,std::array<int,3>& parts){
    for(int i=0;i<3;i++){
        const auto end=text.find('.');
        if((i==2)!=(end==text.npos))return false;
        const auto part=text.substr(0,end);
        if(part.empty()||part.size()>5||part.find_first_not_of("0123456789")!=text.npos||
           (part.size()>1&&part.front()=='0'))return false;
        std::from_chars(part.data(),part.data()+part.size(),parts[i]);
        if(i<2)text.remove_prefix(end+1);
    }
    return true;
}
UpdateNotice ReadUpdate(const Endpoint& site,const std::filesystem::path& file){
    Apartment runtime;
    std::string json;
    {std::ifstream input(file,std::ios::binary);if(input)json.assign(std::istreambuf_iterator<char>(input),{});}
    std::error_code ec;
    const auto stamp=std::filesystem::last_write_time(file,ec);
    const auto age=ec?std::filesystem::file_time_type::duration::zero():std::filesystem::file_time_type::clock::now()-stamp;
    const bool cached=!ec&&!json.empty()&&age>=decltype(age)::zero()&&age<std::chrono::hours(24);
    if(!cached){
        if(!update_open.load())return {};
        std::string body;
        auto response=RequestOnce(site,L"GET",L"version",{},body,8192);
        if(!response.status && update_open.load() && HasIpFallback(site))
            response=RequestOnce({backup_host,443,true},L"GET",L"version",{},body,8192);
        if(response.status!=200)return {};
        json=std::move(response.json);
    }
    const auto obj=JsonObject::Parse(winrt::to_hstring(json));
    UpdateNotice info;
    if(obj.GetNamedBoolean(L"enabled",false)){
        info.version=winrt::to_string(obj.GetNamedString(L"version"));
        info.url=winrt::to_string(obj.GetNamedString(L"url"));
        info.notes=winrt::to_string(obj.GetNamedString(L"notes",L""));
        if(info.url.rfind("https://",0)!=0||info.url.size()>1024||info.notes.size()>4096)return {};
    }
    if(!cached){std::ofstream out(file,std::ios::binary|std::ios::trunc);out<<json;}
    return info;
}
}
bool NewerVersion(std::string_view latest,std::string_view current){
    std::array<int,3> a{},b{};
    return VersionParts(latest,a)&&VersionParts(current,b)&&a>b;
}
void SetMenuVisible(bool visible){
    if(bool(menu_epoch.load() & 1)!=visible) ++menu_epoch;
    if(!visible) StopUpdate();
}
void CheckUpdate(){
    if(!Enabled() || !(menu_epoch.load() & 1))return;
    update_open=true;
    const auto now=std::time(nullptr);
    if(checking.valid()||now<next_check)return;
    next_check=now+86400;
    try{
        const auto path=settings.parent_path()/L"CargoControlUpdate.json";
        checking=std::async(std::launch::async,[site=*endpoint,path,epoch=menu_epoch.load()]{
            worker_epoch=epoch;
            try{return ReadUpdate(site,path);}catch(...){return UpdateNotice{};}
        });
    }catch(...){}
}
void StopUpdate(){update_open=false;}
const UpdateNotice& UpdateInfo(std::string_view current){
    if(checking.valid()&&checking.wait_for(std::chrono::seconds(0))==std::future_status::ready){
        auto result=checking.get();
        update_notice=NewerVersion(result.version,current)?std::move(result):UpdateNotice{};
    }
    return update_notice;
}
void Shutdown() {
    SetMenuVisible(false);
    if(checking.valid()){checking.wait();checking={};}
    update_notice={};next_check=0;
    if(pending.valid()) { pending.wait(); pending = {}; }
    endpoint.reset();
    settings.clear();
    credentials.clear();
    retry_job.reset();
    retry_key.clear();
    convoy_retry_payload.clear();
    convoy_retry_company.clear();
    SetCurrentJob({});
}

void SetCurrentJob(CurrentJob current) {
    std::atomic_store(&current_job,std::make_shared<const CurrentJob>(std::move(current)));
}

std::shared_ptr<const CurrentJob> CurrentJobSnapshot() {
    return std::atomic_load(&current_job);
}

bool Enabled() { return enabled_in_settings && endpoint.has_value(); }
bool EnabledInSettings() { return enabled_in_settings; }
bool SetEnabled(bool enabled) {
    if(settings.empty() || !WritePrivateProfileStringW(L"SharedJobs",L"Enabled",enabled ? L"1" : L"0",settings.c_str()))
        return false;
    enabled_in_settings=enabled;
    return true;
}
bool Busy() { return pending.valid(); }

bool Publish(const Job& job) {
    if(!Enabled() || Busy() || !ValidId(job.origin) || !ValidId(job.destination) || !ValidId(job.cargo)) return false;
    if(!retry_job || !SameJob(*retry_job,job) || retry_key.empty()) {
        retry_key = NewKey();
        retry_job = job;
    }
    if(retry_key.empty()) return false;
    return Start([site=*endpoint,path=credentials,job,key=retry_key]{ return PublishOnWorker(site,path,job,key); });
}

bool Lookup(std::string_view input) {
    if(!Enabled()) return false;
    const auto code = NormalizeCode(input);
    return Start([site=*endpoint,code] {
        if(code.empty()) return Result(Status::InvalidCode);
        const auto response = Request(site,L"GET",L"shared-jobs/"+std::wstring(code.begin(),code.end())+L"?pickup=1");
        if(response.status!=200) return Failure(response);
        Result result(Status::Ok);
        result.job = Decode(Parse(response));
        return result.job ? result : Result(Status::InvalidResponse);
    });
}

bool ListCompanies() {
    if(!Enabled()) return false;
    return Start([site=*endpoint] {
        const auto response=Request(site,L"GET",L"vtcs",{},{},128*1024);
        if(response.status==404) return Result(Status::ConvoysUnavailable);
        if(response.status!=200) return Failure(response);
        return ReadCompanies(response);
    });
}

int LastCompany(){return GetPrivateProfileIntW(L"Convoys",L"LastCompanyID",0,settings.c_str());}
void SelectCompany(int number){
    WritePrivateProfileStringW(L"Convoys",L"LastCompanyID",std::to_wstring(number).c_str(),settings.c_str());
}
void OpenWebsite(const std::string& url){
    if(url.rfind("https://",0)==0 && url.find_first_of("\r\n\t \"")==std::string::npos)
        ShellExecuteW(nullptr,L"open",winrt::to_hstring(url).c_str(),nullptr,nullptr,SW_SHOWNORMAL);
}
bool LoadBadge(const Company& company){
    if(!Enabled()||!ValidUuid(company.id)||company.number<=0)return false;
    return Start([site=*endpoint,company]{
        const std::wstring id(company.id.begin(),company.id.end());
        auto r=Request(site,L"GET",L"vtcs/"+id+L"/logo?size=256",{},{},256*256*4);
        Result result(Status::Ok);
        if(r.status!=200)return result;
        if(r.json.size()==256*256*4){result.code=std::move(r.json);return result;}
        if(r.json.size()!=64*64*4)return result;
        result.code=std::move(r.json);
        // Older servers ignore size=256 but serve the stored PNG on the site.
        auto original=Request(site,L"GET",L"/logos/"+id,{},{},1024*1024);
        if(original.status!=200 || original.json.compare(0,8,"\x89PNG\r\n\x1a\n",8)!=0)return result;
        winrt::com_ptr<IWICImagingFactory> factory;
        winrt::com_ptr<IWICStream> stream;
        winrt::com_ptr<IWICBitmapDecoder> decoder;
        winrt::com_ptr<IWICBitmapFrameDecode> frame;
        UINT width=0,height=0;
        if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(factory.put()))) ||
           FAILED(factory->CreateStream(stream.put())) ||
           FAILED(stream->InitializeFromMemory(reinterpret_cast<BYTE*>(original.json.data()),static_cast<DWORD>(original.json.size()))) ||
           FAILED(factory->CreateDecoderFromStream(stream.get(),nullptr,WICDecodeMetadataCacheOnDemand,decoder.put())) ||
           FAILED(decoder->GetFrame(0,frame.put())) || FAILED(frame->GetSize(&width,&height)) || width!=256 || height!=256)return result;
        winrt::com_ptr<IWICFormatConverter> converter;
        std::string pixels(256*256*4,'\0');
        if(SUCCEEDED(factory->CreateFormatConverter(converter.put())) &&
           SUCCEEDED(converter->Initialize(frame.get(),GUID_WICPixelFormat32bppRGBA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)) &&
           SUCCEEDED(converter->CopyPixels(nullptr,256*4,static_cast<UINT>(pixels.size()),reinterpret_cast<BYTE*>(pixels.data()))))
            result.code=std::move(pixels);
        return result;
    });
}

bool ReportReceived(std::string_view job_id) {
    if(!Enabled() || !ValidUuid(job_id))return false;
    return Start([site=*endpoint,path=credentials,id=std::wstring(job_id.begin(),job_id.end())]{
        wchar_t saved[64]{};
        GetPrivateProfileStringW(L"Installation",L"Driver",L"",saved,64,path.c_str());
        std::string driver=winrt::to_string(saved);
        if(!ValidUuid(driver)){
            driver=NewUuid();
            if(!ValidUuid(driver)||!WritePrivateProfileStringW(L"Installation",L"Driver",winrt::to_hstring(driver).c_str(),path.c_str()))
                return Result(Status::StorageError);
        }
        const auto response=Request(site,L"POST",L"convoy-jobs/"+id+L"/received",L"Content-Type: application/json\r\n",
            "{\"driver\":\""+driver+"\"}");
        return Result(response.status==204?Status::Ok:Status::InvalidResponse);
    });
}

bool ListConvoys(std::string_view company_id,bool managed) {
    if(!Enabled() || !ValidUuid(company_id)) return false;
    return Start([site=*endpoint,company=std::wstring(company_id.begin(),company_id.end()),managed] {
        const auto token=managed?LoadLogisticToken(site):std::wstring{};
        const auto response=Request(site,L"GET",L"vtcs/"+company+L"/convoys",token.empty()?L"":L"Authorization: Bearer "+token+L"\r\n",{},1024*1024);
        if(response.status==404) return Result(Status::ConvoysUnavailable);
        if(response.status!=200) return Failure(response);
        Result result(Status::Ok);
        const auto convoys=JsonArray::Parse(winrt::to_hstring(response.json));
        for(std::uint32_t i=0;i<convoys.Size();++i) {
            const auto entry=convoys.GetObjectAt(i);
            Convoy convoy;
            convoy.id=winrt::to_string(entry.GetNamedString(L"id"));
            if(!ValidUuid(convoy.id)) return Result(Status::InvalidResponse);
            auto& details=convoy.details;
            details.title=winrt::to_string(entry.GetNamedString(L"title"));
            details.description=winrt::to_string(entry.GetNamedString(L"description",L""));
            details.starts_msk=winrt::to_string(entry.GetNamedString(L"starts_msk",L""));
            details.ends_msk=winrt::to_string(entry.GetNamedString(L"ends_msk",L""));
            details.starts_unix=entry.GetNamedNumber(L"starts_unix",0);
            details.ends_unix=entry.GetNamedNumber(L"ends_unix",0);
            const auto jobs=entry.GetNamedArray(L"jobs");
            for(std::uint32_t j=0;j<jobs.Size();++j) {
                const auto row=jobs.GetObjectAt(j);
                auto id=winrt::to_string(row.GetNamedString(L"id"));
                auto job=Decode(row.GetNamedObject(L"job"));
                if(!ValidUuid(id) || !job) return Result(Status::InvalidResponse);
                ConvoyJob leg{std::move(id),std::move(*job)};
                if(row.HasKey(L"pickup") && row.GetNamedValue(L"pickup").ValueType()==JsonValueType::Object){
                    const auto point=row.GetNamedObject(L"pickup");
                    leg.pickup={point.GetNamedNumber(L"x"),point.GetNamedNumber(L"y"),
                                point.GetNamedNumber(L"z"),point.GetNamedNumber(L"heading")};
                    if(!leg.pickup.Valid())leg.pickup={};
                }
                leg.received=static_cast<int>(row.GetNamedNumber(L"received",-1));
                leg.number=static_cast<int>(row.GetNamedNumber(L"number",0));
                leg.distance=static_cast<int>(row.GetNamedNumber(L"distance",0));
                leg.starts_unix=row.GetNamedNumber(L"starts_unix",0);
                leg.ends_unix=row.GetNamedNumber(L"ends_unix",0);
                leg.note=winrt::to_string(row.GetNamedString(L"description",L""));
                leg.alternate=winrt::to_string(row.GetNamedString(L"alternate",L""));
                const auto from=winrt::to_string(row.GetNamedString(L"starts_msk",L""));
                const auto until=winrt::to_string(row.GetNamedString(L"ends_msk",L""));
                if(from.size()==16 && until.size()==16) {
                    convoy.date=from.substr(0,10);
                    leg.start=from.substr(11);
                    leg.end=until.substr(11);
                }
                convoy.jobs.push_back(std::move(leg));
            }
            convoy.revision=static_cast<int>(entry.GetNamedNumber(L"revision",0));
            convoy.company=winrt::to_string(winrt::hstring(company));
            result.convoys.push_back(std::move(convoy));
        }
        return result;
    });
}

bool LookupConvoyJob(std::string_view job_id,bool alternate) {
    if(!Enabled() || !ValidUuid(job_id)) return false;
    return Start([site=*endpoint,id=std::wstring(job_id.begin(),job_id.end()),alternate] {
        const auto response=Request(site,L"GET",L"convoy-jobs/"+id+(alternate ? L"?variant=2" : L""));
        if(response.status==404) return Result(Status::ConvoyJobUnavailable);
        if(response.status==409 && Parse(response).GetNamedString(L"error",L"")==L"convoy_not_started")
            return Result(Status::ConvoyNotStarted);
        if(response.status!=200) return Failure(response);
        Result result(Status::Ok);
        result.job=Decode(Parse(response));
        return result.job ? result : Result(Status::InvalidResponse);
    });
}

bool BeginLogisticLogin() {
    if(!Enabled()) return false;
    return Start([site=*endpoint] {
        const auto response=Request(site,L"POST",L"logistic/pairings");
        if(response.status!=201)return LogisticFailure(response);
        const auto json=Parse(response);
        const auto state=json.GetNamedString(L"state");
        const auto pairing=json.GetNamedString(L"pairing");
        if(!ValidToken(state.c_str()) || !ValidToken(pairing.c_str()))return Result(Status::InvalidResponse);
        const auto origin=response.via_ip ? SiteOrigin({backup_host,443,true}) : SiteOrigin(site);
        const auto url=origin+L"/api/v1/logistic/steam?state="+state.c_str();
        if(reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr,L"open",url.c_str(),nullptr,nullptr,SW_SHOWNORMAL))<=32)
            return Result(Status::BrowserUnavailable);
        Result result(Status::Ok);
        result.pairing=winrt::to_string(pairing);
        return result;
    });
}

bool CompleteLogisticLogin(std::string_view pairing,std::string_view code) {
    if(!Enabled()) return false;
    return Start([site=*endpoint,pairing=std::string(pairing),code=NormalizeCode(code)] {
        if(code.empty())return Result(Status::InvalidPairing);
        JsonObject body;
        body.SetNamedValue(L"pairing",JsonValue::CreateStringValue(winrt::to_hstring(pairing)));
        body.SetNamedValue(L"code",JsonValue::CreateStringValue(winrt::to_hstring(code)));
        const auto response=Request(site,L"POST",L"logistic/pairings/complete",L"Content-Type: application/json\r\n",
                                    winrt::to_string(body.Stringify()));
        if(response.status!=200)return LogisticFailure(response);
        const std::wstring token=Parse(response).GetNamedString(L"token").c_str();
        if(!ValidToken(token))return Result(Status::InvalidResponse);
        if(!SaveLogisticToken(site,token))return Result(Status::StorageError);
        const auto companies=Request(site,L"GET",L"logistic/vtcs",L"Authorization: Bearer "+token+L"\r\n");
        return companies.status==200 ? ReadCompanies(companies) : LogisticFailure(companies);
    });
}

bool ListManagedCompanies() {
    if(!Enabled())return false;
    return Start([site=*endpoint] {
        const auto token=LoadLogisticToken(site);
        if(token.empty())return Result(Status::LogisticLoginRequired);
        const auto response=Request(site,L"GET",L"logistic/vtcs",L"Authorization: Bearer "+token+L"\r\n");
        return response.status==200 ? ReadCompanies(response) : LogisticFailure(response);
    });
}

bool LogoutLogistic() {
    if(!Enabled())return false;
    return Start([site=*endpoint] {
        const auto token=LoadLogisticToken(site);
        if(!token.empty()) {
            const auto response=Request(site,L"DELETE",L"logistic/session",L"Authorization: Bearer "+token+L"\r\n");
            if(response.status!=204 && response.status!=401)return LogisticFailure(response);
        }
        if(!CredDeleteW(CredentialKey(site).c_str(),CRED_TYPE_GENERIC,0) && GetLastError()!=ERROR_NOT_FOUND)
            return Result(Status::StorageError);
        return Result(Status::Ok);
    });
}

bool CreateConvoy(std::string_view company,const Job& job,const std::string& title,const std::string& description,
                  const std::string& starts,const std::string& ends) {
    if(!Enabled() || !ValidUuid(company))return false;
    return Start([site=*endpoint,company=std::string(company),job,title,description,starts,ends] {
        const auto token=LoadLogisticToken(site);
        if(token.empty())return Result(Status::LogisticLoginRequired);
        JsonObject body;
        body.SetNamedValue(L"title",JsonValue::CreateStringValue(winrt::to_hstring(title)));
        body.SetNamedValue(L"description",JsonValue::CreateStringValue(winrt::to_hstring(description)));
        body.SetNamedValue(L"job",Encode(job));
        if(!starts.empty() || !ends.empty()){
            body.SetNamedValue(L"available_from_msk",JsonValue::CreateStringValue(winrt::to_hstring(starts)));
            body.SetNamedValue(L"available_until_msk",JsonValue::CreateStringValue(winrt::to_hstring(ends)));
        }
        const auto payload=winrt::to_string(body.Stringify());
        if(company!=convoy_retry_company || payload!=convoy_retry_payload || convoy_retry_id.empty() || convoy_retry_job.empty()){
            convoy_retry_id=NewUuid();
            convoy_retry_job=NewUuid();
            convoy_retry_company=company;
            convoy_retry_payload=payload;
        }
        if(convoy_retry_id.empty() || convoy_retry_job.empty())return Result(Status::InvalidResponse);
        body.SetNamedValue(L"job_id",JsonValue::CreateStringValue(winrt::to_hstring(convoy_retry_job)));
        const auto path=L"vtcs/"+std::wstring(company.begin(),company.end())+L"/convoys/"+
                        std::wstring(convoy_retry_id.begin(),convoy_retry_id.end());
        const auto response=Request(site,L"PUT",path,L"Authorization: Bearer "+token+L"\r\nContent-Type: application/json\r\n",
                                    winrt::to_string(body.Stringify()));
        if(response.status!=200)return LogisticFailure(response);
        convoy_retry_payload.clear();
        return Result(Status::Ok);
    });
}

namespace {
std::wstring ConvoyPath(std::string_view company,std::string_view convoy) {
    return L"vtcs/"+std::wstring(company.begin(),company.end())+L"/convoys/"+
           std::wstring(convoy.begin(),convoy.end());
}
}

bool EditConvoy(std::string_view company,std::string_view convoy,const std::string& title,const std::string& description,
                const std::optional<std::pair<std::string,std::string>>& schedule) {
    if(!Enabled() || !ValidUuid(company) || !ValidUuid(convoy)) return false;
    return Start([site=*endpoint,path=ConvoyPath(company,convoy),title,description,schedule] {
        const auto token=LoadLogisticToken(site);
        if(token.empty()) return Result(Status::LogisticLoginRequired);
        JsonObject body;
        body.SetNamedValue(L"title",JsonValue::CreateStringValue(winrt::to_hstring(title)));
        body.SetNamedValue(L"description",JsonValue::CreateStringValue(winrt::to_hstring(description)));
        if(schedule) {
            const auto time=[](const std::string& value) {
                return value.empty() ? JsonValue::CreateNullValue() : JsonValue::CreateStringValue(winrt::to_hstring(value));
            };
            body.SetNamedValue(L"available_from_msk",time(schedule->first));
            body.SetNamedValue(L"available_until_msk",time(schedule->second));
        }
        const auto response=Request(site,L"PATCH",path,L"Authorization: Bearer "+token+L"\r\nContent-Type: application/json\r\n",
                                    winrt::to_string(body.Stringify()));
        return response.status==204 ? Result(Status::Ok) : LogisticFailure(response);
    });
}

bool CloseConvoy(std::string_view company,std::string_view convoy) {
    if(!Enabled() || !ValidUuid(company) || !ValidUuid(convoy)) return false;
    return Start([site=*endpoint,path=ConvoyPath(company,convoy)+L"/close"] {
        const auto token=LoadLogisticToken(site);
        if(token.empty()) return Result(Status::LogisticLoginRequired);
        const auto response=Request(site,L"POST",path,L"Authorization: Bearer "+token+L"\r\n");
        return response.status==204 ? Result(Status::Ok) : LogisticFailure(response);
    });
}

std::string ConvoyUuid() { return NewUuid(); }

namespace {
void PutText(JsonObject& object,const wchar_t* key,const std::string& text) {
    object.SetNamedValue(key,JsonValue::CreateStringValue(winrt::to_hstring(text)));
}

JsonObject EncodeSchedule(const Convoy& plan,bool local) {
    JsonObject body;
    PutText(body,L"title",plan.details.title);
    PutText(body,L"description",plan.details.description);
    body.SetNamedValue(L"revision",JsonValue::CreateNumberValue(plan.revision));
    if(local) {
        PutText(body,L"id",plan.id);
        if(!plan.source_id.empty())PutText(body,L"source_id",plan.source_id);
        PutText(body,L"company",plan.company);
        PutText(body,L"date",plan.date);
        body.SetNamedValue(L"archived",JsonValue::CreateBooleanValue(plan.archived));
    }
    JsonArray jobs;
    for(const auto& leg:plan.jobs) {
        JsonObject row;
        PutText(row,L"id",leg.id);
        row.SetNamedValue(L"job",Encode(leg.job));
        PutText(row,L"description",leg.note);
        PutText(row,L"alternate",leg.alternate);
        row.SetNamedValue(L"distance",JsonValue::CreateNumberValue(leg.distance));
        if(local) {
            PutText(row,L"start",leg.start);
            PutText(row,L"end",leg.end);
            if(leg.pickup.Valid()){
                row.SetNamedValue(L"pickup_x",JsonValue::CreateNumberValue(leg.pickup.x));
                row.SetNamedValue(L"pickup_y",JsonValue::CreateNumberValue(leg.pickup.y));
                row.SetNamedValue(L"pickup_z",JsonValue::CreateNumberValue(leg.pickup.z));
                row.SetNamedValue(L"pickup_heading",JsonValue::CreateNumberValue(leg.pickup.heading));
            }
            PutText(row,L"origin_label",leg.origin_label);
            PutText(row,L"destination_label",leg.destination_label);
            PutText(row,L"cargo_label",leg.cargo_label);
            row.SetNamedValue(L"favorite",JsonValue::CreateBooleanValue(leg.favorite));
        } else {
            if(leg.pickup.Valid()){
                JsonObject point;
                point.SetNamedValue(L"x",JsonValue::CreateNumberValue(leg.pickup.x));
                point.SetNamedValue(L"y",JsonValue::CreateNumberValue(leg.pickup.y));
                point.SetNamedValue(L"z",JsonValue::CreateNumberValue(leg.pickup.z));
                point.SetNamedValue(L"heading",JsonValue::CreateNumberValue(leg.pickup.heading));
                row.SetNamedValue(L"pickup",point);
            }
            const auto window=LegWindow(plan.date,leg.start,leg.end);
            if(!window) throw std::invalid_argument("Invalid schedule");
            PutText(row,L"available_from_msk",window->first);
            PutText(row,L"available_until_msk",window->second);
        }
        jobs.Append(row);
    }
    body.SetNamedValue(L"jobs",jobs);
    return body;
}

struct JsonApartment {
    HRESULT status=RoInitialize(RO_INIT_MULTITHREADED);
    ~JsonApartment(){
        if(SUCCEEDED(status)) {
            winrt::clear_factory_cache();
            RoUninitialize();
        }
    }
};

int CheckedInt(double value){
    if(!std::isfinite(value)||std::trunc(value)!=value||value<=INT_MIN||value>INT_MAX)throw std::invalid_argument("Invalid number");
    return static_cast<int>(value);
}

Convoy DecodePlan(const JsonObject& item,bool exchange=false) {
    Convoy plan;
    plan.id=winrt::to_string(item.GetNamedString(L"id"));
    if(!ValidUuid(plan.id))throw std::invalid_argument("Invalid library record");
    plan.source_id=winrt::to_string(item.GetNamedString(L"source_id",L""));
    if(!plan.source_id.empty()&&!ValidUuid(plan.source_id))throw std::invalid_argument("Invalid source");
    plan.company=winrt::to_string(item.GetNamedString(L"company"));
    plan.date=winrt::to_string(item.GetNamedString(L"date"));
    plan.details.title=winrt::to_string(item.GetNamedString(L"title"));
    plan.details.description=winrt::to_string(item.GetNamedString(L"description"));
    plan.archived=item.GetNamedBoolean(L"archived");
    plan.revision=CheckedInt(item.GetNamedNumber(L"revision"));
    const auto jobs=item.GetNamedArray(L"jobs");
    for(unsigned j=0;j<jobs.Size();++j) {
        const auto row=jobs.GetObjectAt(j);
        const auto job=Decode(row.GetNamedObject(L"job"));
        const auto id=winrt::to_string(row.GetNamedString(L"id"));
        if(!job || !ValidUuid(id)) throw std::invalid_argument("Invalid library record");
        ConvoyJob leg{id,*job};
        leg.start=winrt::to_string(row.GetNamedString(L"start"));
        leg.end=winrt::to_string(row.GetNamedString(L"end"));
        leg.note=winrt::to_string(row.GetNamedString(L"description"));
        leg.alternate=winrt::to_string(row.GetNamedString(L"alternate"));
        leg.distance=CheckedInt(row.GetNamedNumber(L"distance"));
        leg.favorite=row.GetNamedBoolean(L"favorite");
        leg.pickup={row.GetNamedNumber(L"pickup_x",0),row.GetNamedNumber(L"pickup_y",0),
                    row.GetNamedNumber(L"pickup_z",0),row.GetNamedNumber(L"pickup_heading",-1)};
        if(exchange){
            const int count=row.HasKey(L"pickup_x")+row.HasKey(L"pickup_y")+row.HasKey(L"pickup_z")+row.HasKey(L"pickup_heading");
            if(count && (count!=4 || !leg.pickup.Valid()))throw std::invalid_argument("Invalid point");
        }
        if(!leg.pickup.Valid())leg.pickup={};
        leg.origin_label=winrt::to_string(row.GetNamedString(L"origin_label",L""));
        leg.destination_label=winrt::to_string(row.GetNamedString(L"destination_label",L""));
        leg.cargo_label=winrt::to_string(row.GetNamedString(L"cargo_label",L""));
        plan.jobs.push_back(std::move(leg));
    }
    return plan;
}

bool ReadLibraryFile(const std::filesystem::path& path,std::vector<Convoy>& plans) {
    try {
        std::ifstream input(path,std::ios::binary);
        if(!input) return false;
        const std::string json{std::istreambuf_iterator<char>(input),{}};
        const auto root=JsonObject::Parse(winrt::to_hstring(json));
        if(root.GetNamedNumber(L"version")!=1) return false;
        std::vector<Convoy> loaded;
        const auto rows=root.GetNamedArray(L"plans");
        for(unsigned i=0;i<rows.Size();++i) {
            const auto item=rows.GetObjectAt(i);
            loaded.push_back(DecodePlan(item));
        }
        plans=std::move(loaded);
        return true;
    } catch(...) {return false;}
}
}

bool LoadConvoyLibrary(std::vector<Convoy>& plans) {
    if(settings.empty()) return false;
    try {
        JsonApartment runtime;
        const auto path=settings.parent_path()/L"CargoControlConvoys.json";
        const auto backup=path.wstring()+L".bak";
        if(!std::filesystem::exists(path) && !std::filesystem::exists(backup)) {
            plans.clear();
            return true;
        }
        if(ReadLibraryFile(path,plans)) return true;
        if(!ReadLibraryFile(backup,plans)) return false;
        return CopyFileW(backup.c_str(),path.c_str(),FALSE)!=0;
    } catch(...) {return false;}
}

static std::mutex history_lock;
static JsonArray ReadOrders(){
    const auto path=settings.parent_path()/L"CargoControlHistory.json";
    if(!std::filesystem::exists(path))return JsonArray{};
    std::ifstream input(path,std::ios::binary);
    const std::string json{std::istreambuf_iterator<char>(input),{}};
    return JsonArray::Parse(winrt::to_hstring(json));
}
static HistoryOrder ReadHistoryOrder(const IJsonValue& value){
    HistoryOrder row;
    if(value.ValueType()==JsonValueType::String){
        const auto text=winrt::to_string(value.GetString());
        constexpr std::string_view separator=" · ";
        std::string_view remaining=text;
        for(auto* field:{&row.date,&row.game,&row.route}){
            const auto end=remaining.find(separator);
            if(end==std::string_view::npos){row.route=text;return row;}
            field->assign(remaining.substr(0,end));
            remaining.remove_prefix(end+separator.size());
        }
        const auto split=remaining.rfind(separator);
        if(split!=std::string_view::npos && remaining.substr(remaining.size()-3)==" km"){
            auto distance=remaining.substr(split+separator.size());
            if(distance.size()>3){
                distance.remove_suffix(3);
                const bool approximate=distance.front()=='~';
                if(approximate)distance.remove_prefix(1);
                int km=0;
                const auto parsed=std::from_chars(distance.data(),distance.data()+distance.size(),km);
                if(parsed.ec==std::errc{} && parsed.ptr==distance.data()+distance.size() && km>0 && km<=65535){
                    row.km=approximate?-km:km;
                    remaining=remaining.substr(0,split);
                }
            }
        }
        row.cargo=remaining;
        return row;
    }
    const auto item=value.GetObject();
    const auto job=Decode(item.GetNamedObject(L"job"));
    if(!job)return row;
    const auto market=item.GetNamedString(L"market");
    if(market!=L"freight" && market!=L"owned")return row;
    row.date=winrt::to_string(item.GetNamedString(L"date"));
    row.game=job->american?"ATS":"ETS2";
    row.route=winrt::to_string(item.GetNamedString(L"route"));
    row.cargo=winrt::to_string(item.GetNamedString(L"cargo_label"));
    const auto km=item.GetNamedNumber(L"km",0);
    if(std::abs(km)<=65535)row.km=static_cast<int>(km);
    const auto type=market==L"owned"?custom_jobs::Market::OwnedTrailer:custom_jobs::Market::Freight;
    row.request=custom_jobs::JobRequest{0,type,job->origin,job->cargo,job->destination,
        type==custom_jobs::Market::Freight,job->delivery_time_x4,job->all_cargos};
    return row;
}
std::vector<HistoryOrder> OrderHistory(){
    std::lock_guard<std::mutex> guard(history_lock);
    std::vector<HistoryOrder> rows;
    if(settings.empty())return rows;
    try{
        JsonApartment runtime;
        auto list=ReadOrders();
        for(unsigned i=0;i<list.Size()&&i<50;++i){
            try{
                auto row=ReadHistoryOrder(list.GetAt(i));
                if(!row.route.empty())rows.push_back(std::move(row));
            }catch(...){}
        }
    }catch(...){}
    return rows;
}
void RecordOrder(const custom_jobs::JobRequest& request,const std::string& route,const std::string& cargo,bool american,int km){
    std::lock_guard<std::mutex> guard(history_lock);
    try{
        if(settings.empty())return;
        JsonApartment runtime;
        auto list=ReadOrders();
        std::time_t now=std::time(nullptr);std::tm local{};localtime_s(&local,&now);
        char date[32]{};std::strftime(date,sizeof date,"%d.%m.%Y %H:%M",&local);
        JsonObject row;
        row.SetNamedValue(L"date",JsonValue::CreateStringValue(winrt::to_hstring(date)));
        row.SetNamedValue(L"route",JsonValue::CreateStringValue(winrt::to_hstring(route)));
        row.SetNamedValue(L"cargo_label",JsonValue::CreateStringValue(winrt::to_hstring(cargo)));
        row.SetNamedValue(L"km",JsonValue::CreateNumberValue(km));
        row.SetNamedValue(L"market",JsonValue::CreateStringValue(request.market==custom_jobs::Market::OwnedTrailer?L"owned":L"freight"));
        row.SetNamedValue(L"job",Encode({american,request.origin,request.destination,request.cargo,request.all_cargos,request.delivery_time_x4}));
        list.InsertAt(0,row);
        while(list.Size()>50)list.RemoveAtEnd();
        const auto path=settings.parent_path()/L"CargoControlHistory.json";
        const auto tmp=path.wstring()+L".tmp";
        std::ofstream out(std::filesystem::path(tmp),std::ios::binary|std::ios::trunc);
        out<<winrt::to_string(list.Stringify());out.close();
        if(out)MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
    }catch(...){}
}

bool SaveConvoyLibrary(const std::vector<Convoy>& plans) {
    if(settings.empty()) return false;
    try {
        JsonApartment runtime;
        JsonObject root;
        JsonArray rows;
        for(const auto& plan:plans)rows.Append(EncodeSchedule(plan,true));
        root.SetNamedValue(L"version",JsonValue::CreateNumberValue(1));
        root.SetNamedValue(L"plans",rows);
        const auto path=settings.parent_path()/L"CargoControlConvoys.json";
        const auto temporary=path.wstring()+L".tmp";
        const auto backup=path.wstring()+L".bak";
        std::ofstream output(std::filesystem::path(temporary),std::ios::binary|std::ios::trunc);
        output<<winrt::to_string(root.Stringify());
        output.close();
        if(!output)return false;
        if(std::filesystem::exists(path))
            return ReplaceFileW(path.c_str(),temporary.c_str(),backup.c_str(),0,nullptr,nullptr)!=0;
        return MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_WRITE_THROUGH)!=0;
    } catch(...) {return false;}
}

#include "library_exchange.inl"

bool PublishSchedule(const Convoy& plan) {
    if(!Enabled() || !ValidUuid(plan.company) || !ValidUuid(plan.id))return false;
    return Start([site=*endpoint,plan] {
        const auto token=LoadLogisticToken(site);
        if(token.empty()) return Result(Status::LogisticLoginRequired);
        const auto path=ConvoyPath(plan.company,plan.id)+L"/schedule";
        const auto response=Request(site,L"PUT",path,L"Authorization: Bearer "+token+L"\r\nContent-Type: application/json\r\n",
                                    winrt::to_string(EncodeSchedule(plan,false).Stringify()));
        return response.status==200 ? Result(Status::Ok) : LogisticFailure(response);
    });
}

bool ResetInstallation() {
    if(!Enabled() || Busy()) return false;
    return Start([path=credentials] {
        if(DeleteFileW(path.c_str()) || GetLastError()==ERROR_FILE_NOT_FOUND) {
            Result result(Status::Ok);
            result.installation_reset=true;
            return result;
        }
        return Result(Status::StorageError);
    });
}

std::optional<Result> Poll() {
    if(!pending.valid() || pending.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return {};
    auto result = pending.get();
    if(result.installation_reset || !result.code.empty()) {
        retry_job.reset();
        retry_key.clear();
    }
    return result;
}
}

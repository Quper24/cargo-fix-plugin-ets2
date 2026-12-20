#include "custom_jobs.h"
#include "company_list.h"
#include <Windows.h>
#include "game_resolver.h"
#include "custom_job_names.h"
#include "localization.h"
#ifdef CARGO_CONTROL_CUSTOM_JOBS
#include "delivery_time.h"
#include "shared_jobs.h"
#endif
#include <cstring>
#include <mutex>
#include <atomic>
#include <chrono>

namespace custom_jobs {
namespace {
std::mutex mutex;
std::shared_ptr<const View> view = std::make_shared<View>();
std::uintptr_t module = 0, pools = 0, last_economy = 0;
std::uint64_t session = 0;
bool was_ready = false;
Logger log = nullptr;
Availability availability = Availability::UnsupportedCode;
CatalogNameCode name_code{};
SkillLayout skill_layout{};
bool creation_supported=false;
bool american=false;
std::atomic<bool> trailer_connected{false};
RequestQueue creation_queue;
struct DistanceRequest {
    std::uint64_t session;
    std::string origin,destination;
    std::optional<creation::RouteDistance> result;
};
std::optional<DistanceRequest> distance_request;
// Only the simulation thread owns native addresses. UI receives km by catalog index.
std::vector<std::uintptr_t> depot_addresses;
DepotIndex depot_index;
struct OriginQuery {
    std::uint64_t session;
    std::size_t slot;
    std::shared_ptr<const DepotDistances> result;
};
std::optional<OriginQuery> origin_query;
std::atomic<bool> refresh_trailer{false};
std::unique_ptr<CatalogScan> scan;
std::shared_ptr<View> scan_view;
std::uintptr_t scan_economy=0;
std::uint64_t scan_started=0;
bool Memory(std::uintptr_t address, void* bytes, std::size_t length) {
    if (!ReadableMemory(address, length)) return false;
    std::memcpy(bytes, reinterpret_cast<const void*>(address), length); return true;
}
void Publish(std::shared_ptr<View> next) {
    std::lock_guard<std::mutex> lock(mutex); view = std::move(next);
}
void UpdateTrailerCargos(View& next,std::uintptr_t economy){
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    const auto started=GetTickCount64();
    next.trailer_cargos=creation::ReadTrailerCargos(economy,pools,next.catalog);
    if(log)log(("Owned-trailer cargo filter: status="+std::to_string(static_cast<int>(next.trailer_cargos.status))+
        ", cargos="+std::to_string(next.trailer_cargos.cargos.size())+", elapsed_ms="+std::to_string(GetTickCount64()-started)+".").c_str());
#else
    (void)next;(void)economy;
#endif
}
}
void Initialize(std::uintptr_t base, std::size_t image_size, Logger logger) {
    trailer_connected=false;
    wchar_t executable[MAX_PATH]{};
    GetModuleFileNameW(reinterpret_cast<HMODULE>(base),executable,MAX_PATH);
    american=_wcsicmp(std::filesystem::path(executable).filename().c_str(),L"amtrucks.exe")==0;
    module = base; pools = 0; last_economy = 0; log = logger;
    availability = Availability::UnsupportedCode;
    std::uint32_t rva = 0;
    std::string reason;
    if (ResolveCatalogPools(reinterpret_cast<const unsigned char*>(module), image_size, rva, reason)) {
        skill_layout=ResolveSkillLayout(reinterpret_cast<const unsigned char*>(module),image_size);
        pools = module + rva; availability = Availability::Ready;
        if (log) log("Session catalog code/flow checks passed; executable hash and patch/build version do not gate compatibility.");
    }
    if (!pools && log) {
        const auto message = "Experimental catalog unavailable: " + reason;
        log(message.c_str());
    }
    name_code = {};
    if (pools && !ResolveCatalogNames(reinterpret_cast<const unsigned char*>(module),image_size,name_code,reason) && log)
        log(("Display names unavailable; identifiers retained: " + reason).c_str());
    else if (name_code.localize && log) log("Live definition names and native localization are enabled; mod names are not mapped from a built-in dictionary.");
    Reset();
}
void Reset() {
    depot_addresses.clear();depot_index.clear();
    scan.reset();scan_view.reset();scan_economy=0;
    last_economy = 0; was_ready = false;
    refresh_trailer=false;
    auto next = std::make_shared<View>(); next->session = ++session; next->supported = pools != 0;
    next->availability = availability;next->american=american;
    next->names_supported = name_code.localize != 0;
    next->creation_supported = creation_supported;
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    next->delivery_time_supported=delivery_time::Available();
#endif
    std::lock_guard<std::mutex> lock(mutex);creation_queue.Clear();origin_query.reset();distance_request.reset();view=std::move(next);
}

std::optional<creation::RouteDistance> PreviewDistance(std::uint64_t session_token,const std::string& origin,const std::string& destination) {
    std::lock_guard<std::mutex> lock(mutex);
    if(!view->scanned || !view->creation_supported || view->session!=session_token ||
       origin.empty() || destination.empty() || origin==destination)return {};
    if(!distance_request || distance_request->session!=session_token ||
       distance_request->origin!=origin || distance_request->destination!=destination)
        distance_request=DistanceRequest{session_token,origin,destination,{}};
    return distance_request->result;
}

std::shared_ptr<const DepotDistances> DistancesFrom(std::uint64_t token,const Company& origin){
    std::lock_guard<std::mutex> lock(mutex);
    if(!view->scanned || view->session!=token || !view->creation_supported)return {};
    if(!origin_query || origin_query->session!=token || origin_query->slot!=origin.slot)
        origin_query=OriginQuery{token,origin.slot,{}};
    return origin_query->result;
}

void Observe(std::uintptr_t economy, bool ready) {
    if ((scan&&(!ready||economy!=scan_economy))||(was_ready&&(!ready||economy!=last_economy))) Reset();
    const bool became_ready = ready && !was_ready;
    was_ready = ready; last_economy = ready ? economy : 0;
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    if (!ready || !creation_supported) return;
    std::optional<OriginQuery> query;
    std::optional<DistanceRequest> route;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if(origin_query && !origin_query->result && view->scanned && view->session==origin_query->session)
            query=origin_query;
        if(distance_request && !distance_request->result && view->scanned && view->session==distance_request->session)
            route=distance_request;
    }
    if(query){
        const auto start=std::chrono::steady_clock::now();
        std::vector<std::uintptr_t> live;
        DepotDistances km;
        if(query->slot<depot_addresses.size() && PointerList(Memory,economy,0x28,1000000,live) && live==depot_addresses)
            km=ReadOutgoing(Memory,live[query->slot],depot_index);
        const auto us=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count();
        if(log)log(("Outgoing routes: known="+std::to_string(std::count_if(km.begin(),km.end(),[](auto n){return n!=0;}))+
                    ", elapsed_us="+std::to_string(us)).c_str());
        std::lock_guard<std::mutex> lock(mutex);
        if(origin_query && origin_query->session==query->session && origin_query->slot==query->slot)
            origin_query->result=std::make_shared<const DepotDistances>(std::move(km));
    }
    if(route) {
        const auto result=creation::ReadDistance(economy,pools,route->origin,route->destination);
        std::lock_guard<std::mutex> lock(mutex);
        if(distance_request && distance_request->session==route->session &&
           distance_request->origin==route->origin && distance_request->destination==route->destination)
            distance_request->result=result;
    }
    const bool refresh = refresh_trailer.exchange(false);
    if (!became_ready && !refresh) return;
    const auto current = Snapshot();
    const bool attached = OwnedTrailerAttached(economy);
    if (!current->scanned && current->owned_trailer_attached == attached) return;
    auto next = std::make_shared<View>(*current);
    if(skill_layout.driver) next->driver_skills=ReadDriverSkills(Memory,economy);
    if(skill_layout.distance) next->distance_skill=ReadDistanceSkill(Memory,economy);
    next->owned_trailer_attached = attached;
    if (next->scanned) UpdateTrailerCargos(*next,economy);
    Publish(std::move(next));
#endif
}
void RefreshTrailerCargos(){refresh_trailer=true;}
bool SetTrailerConnected(bool connected) {
    if (trailer_connected.exchange(connected) == connected) return false;
    RefreshTrailerCargos();
    return true;
}
bool OwnedTrailerAttached(std::uintptr_t economy) {
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    return trailer_connected && creation::TrailerIdentity(economy) != 0;
#else
    return false;
#endif
}
bool RoadTripOnly(std::uintptr_t company){std::vector<std::string> parts;return pools && UnitName(Memory,pools,company,parts) && parts.size()==4 && RoadTripOnlyDepot(Memory,company,parts[2]);}
void Scan(std::uintptr_t economy) {
    if (last_economy && last_economy != economy) Reset();
    last_economy = economy;
    scan.reset();scan_view.reset();
    {std::lock_guard<std::mutex> lock(mutex);creation_queue.Clear();}
    auto next = std::make_shared<View>(); next->session = ++session; next->supported = pools != 0;
    next->availability = availability;next->american=american;
    next->names_supported = name_code.localize != 0;
    next->creation_supported = creation_supported;
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    next->delivery_time_supported=delivery_time::Available();
#endif
    auto cache=std::make_shared<std::map<std::pair<LabelKind,std::uintptr_t>,std::string>>();
    LabelReader labels;
    if (name_code.localize) labels = [cache](LabelKind kind,std::uintptr_t object) -> std::string {
        if (kind == LabelKind::City || kind == LabelKind::Region || kind == LabelKind::RegionId || kind == LabelKind::CountryCode) {
            if (!object || object>UINTPTR_MAX-0x118) return {};
            std::uintptr_t city = 0;
            if (!Read(Memory,object+0x100,city)) return {};
            if (!LiveUnit(Memory,city)) {
                if (!ReadableMemory(object,0x118)) return {};
                using GetCity = std::uintptr_t(__fastcall*)(std::uintptr_t);
                city = reinterpret_cast<GetCity>(module+name_code.city_location)(object);
            }
            object = city;
            if(kind != LabelKind::City){
                std::string region_id;
                object=CityRegion(Memory,pools,city,region_id);
                if(kind==LabelKind::RegionId)return region_id;
                if(kind==LabelKind::CountryCode){
                    if(!object)return CountryCodeFromRegion(region_id);
                    const auto key=std::make_pair(kind,object);
                    const auto known=cache->find(key);
                    if(known!=cache->end()) return known->second;
                    return cache->emplace(key,DisplayCountryCode(Memory,object,region_id)).first->second;
                }
            }
        }
        if (!LiveUnit(Memory,object)) return {};
        const auto key = std::make_pair(kind,object);
        const auto known = cache->find(key);
        if (known != cache->end()) return known->second;
        unsigned offset = 0x10;
        if (kind == LabelKind::City) {
            unsigned char localized = 0;
            if (!Read(Memory,module+name_code.city_localized_flag,localized)) return {};
            if (localized) offset = 0x30;
        }
        auto raw = ReadNativeName(Memory,object,offset);
        if (raw.empty() && offset != 0x10) raw = ReadNativeName(Memory,object,0x10);
        auto text = raw;
        if (raw.find("@@") != std::string::npos) {
            NativeNameBuffer output(module+name_code.buffer_vtable);
            const char* input = raw.c_str();
            using Localize = bool(__fastcall*)(NativeNameBuffer*,const char**);
            const bool ok = reinterpret_cast<Localize>(module+name_code.localize)(&output,&input);
            if (!ok || output.data != output.bytes.data() || output.length >= output.bytes.size() || output.bytes[output.length]) text.clear();
            else text.assign(output.bytes.data(),output.length);
        }
        if (text.find("@@") != std::string::npos || (!text.empty() && !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),static_cast<int>(text.size()),nullptr,0))) text.clear();
        cache->emplace(key,text); return text;
    };
    if(!pools){next->error="The session catalog code is incompatible or ambiguous.";Publish(next);return;}
    scan=std::make_unique<CatalogScan>();scan_view=next;scan_economy=economy;scan_started=GetTickCount64();
    if(skill_layout.driver) next->driver_skills=ReadDriverSkills(Memory,economy);
    if(skill_layout.distance) next->distance_skill=ReadDistanceSkill(Memory,economy);
    if(log){
        const auto& skill=next->distance_skill;
        log(("Distance skill: rank="+(skill.count?std::to_string(skill.rank):"unknown")+
             ", limits="+std::to_string(skill.count)+", current_km="+
             (skill.rank<skill.count?std::to_string(skill.km[skill.rank]):"n/a")).c_str());
    }
    scan->Begin(Memory,economy,pools,std::move(labels),skill_layout.cargo,creation_supported);
    Publish(std::make_shared<View>(*next));
    if(log)log(("Session catalog scan started in frame batches: companies="+std::to_string(scan->Total())+".").c_str());
}
bool ScanBusy(){return scan!=nullptr;}
std::uint64_t ScanDone(){return scan?scan->Done():0;}
std::uint64_t ScanTotal(){return scan?scan->Total():0;}
void TickScan(std::uintptr_t economy){
    if(!scan)return;
    if(economy!=scan_economy){Reset();return;}
    const auto started=std::chrono::steady_clock::now();
    for(unsigned count=0;count<256&&scan->Active();++count){
        scan->Advance();
        if(std::chrono::steady_clock::now()-started>=std::chrono::milliseconds(4))break;
    }
    if(scan->Active())return;
    depot_addresses=scan->TakeAddresses();
    auto next=std::move(scan_view);next->error=scan->Error();next->scanned=next->error.empty();next->catalog=scan->Take();
    depot_index.clear();
    depot_index.reserve(next->catalog.companies.size());
    for(std::size_t i=0;i<next->catalog.companies.size();++i){
        const auto slot=next->catalog.companies[i].slot;
        if(slot<depot_addresses.size())depot_index.emplace(depot_addresses[slot],i);
    }
    if(log)log(("Session catalog unique definitions: company="+std::to_string(scan->CompanyDefinitions())+
        ", cargo="+std::to_string(scan->CargoDefinitions())+", elapsed_ms="+std::to_string(GetTickCount64()-scan_started)+".").c_str());
    scan.reset();scan_economy=0;
    if (log) {
        const auto message = "Session catalog scan: companies=" + std::to_string(next->catalog.companies.size()) +
            ", cargos=" + std::to_string(next->catalog.cargos.size()) +
            ", skipped=" + std::to_string(next->catalog.skipped) + ". " + next->error;
        log(message.c_str());
        if(next->scanned && next->creation_supported){
            const auto excluded=std::count_if(next->catalog.cargos.begin(),next->catalog.cargos.end(),
                [](const Cargo& cargo){return cargo.freight_trailer_unavailable;});
            log(("Cargo without a Freight Market trailer: "+std::to_string(excluded)+".").c_str());
        }
        if(next->catalog.excluded_road_trip)log(("Excluded Road Trip-only depots: "+std::to_string(next->catalog.excluded_road_trip)+".").c_str());
        if (next->names_supported) log(("Session display names: unresolved occurrences="+std::to_string(next->catalog.label_fallbacks)+".").c_str());
    }
    next->owned_trailer_attached = OwnedTrailerAttached(economy);
    if(next->scanned)UpdateTrailerCargos(*next,economy);
    Publish(std::move(next));
}
std::shared_ptr<const View> Snapshot() { std::lock_guard<std::mutex> lock(mutex); return view; }
void EnableCreation(const GameProfile& core,const CreationCode& code,creation::Backend backend){
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    creation_supported=creation::Initialize(module,core,code,backend,log);
#else
    (void)core;(void)code;(void)backend;creation_supported=false;
#endif
    auto next=std::make_shared<View>(*Snapshot());next->creation_supported=creation_supported;Publish(std::move(next));
}
bool QueueCreation(const JobRequest& request){
    std::lock_guard<std::mutex> lock(mutex);
    return view->creation_supported && view->scanned && request.session==view->session && ValidSelection(view->catalog,request) &&
        (request.market!=Market::OwnedTrailer || (view->owned_trailer_attached && view->trailer_cargos.Allows(request.cargo))) && creation_queue.Push(request);
}
void CancelCreation(){std::lock_guard<std::mutex> lock(mutex);creation_queue.Clear();}
CreateResult ExecuteCreation(std::uintptr_t economy,std::uint64_t* receipt){
    std::optional<JobRequest> request;
    {std::lock_guard<std::mutex> lock(mutex);request=creation_queue.Take();}
    if(!request)return {};
    if(receipt)*receipt=request->receipt;
    CreateResult result{CreateStatus::Cancelled,request->market};
    if(!was_ready || economy!=last_economy)result.status=CreateStatus::NotReady;
    else if(request->session!=session)result.status=CreateStatus::Cancelled;
    else if(!creation_supported)result.status=CreateStatus::Unsupported;
    else if(request->market==Market::OwnedTrailer && !OwnedTrailerAttached(economy))result.status=CreateStatus::TrailerRequired;
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    else result=creation::Execute(economy,pools,*request);
#endif
    const auto current=Snapshot();
    if(current->session==request->session){
#ifdef CARGO_CONTROL_CUSTOM_JOBS
        if(result.status==CreateStatus::Created){
            try{
                auto depot=[&](const std::string& id){
                    for(const auto& d:current->catalog.companies)if(d.id==id)
                        return (d.city_name.empty()?d.city:d.city_name)+" / "+(d.name.empty()?d.id:d.name);
                    return id;
                };
                auto cargo=request->cargo;
                for(const auto& c:current->catalog.cargos)if(c.id==cargo){cargo=c.name;break;}
                int km=0;
                if(auto d=PreviewDistance(request->session,request->origin,request->destination))km=d->approximate?-int(d->km):int(d->km);
                shared_jobs::RecordOrder(*request,depot(request->origin)+" → "+depot(request->destination),cargo,current->american,km);
            }catch(...){}
        }
#endif
        auto next=std::make_shared<View>(*current);
        next->has_creation_result=true;
        next->creation_result=result;
        next->creation_receipt=request->receipt;
        Publish(std::move(next));
    }
    if(log){const auto message="Custom job request completed: status="+std::to_string(static_cast<int>(result.status))+", source="+request->origin+", cargo="+request->cargo+", destination="+request->destination+".";log(message.c_str());}
    return result;
}
std::string CreationMessage(CreateResult result,bool ru){
    auto tr=[&](const char* en,const char* russian){return std::string(localization::Text(en,russian,ru));};
    switch(result.status){
    case CreateStatus::Created:{
        std::string message=result.market==Market::OwnedTrailer?
        tr("Job created. Reopen the owned-trailer cargo market and find the offer at the selected source company.","Заказ создан. Заново откройте биржу грузов для своего прицепа и найдите предложение на выбранной базе отправления."):
        tr("Job created. Reopen the Freight market and find the offer at the selected source company.","Заказ создан. Заново откройте рынок грузоперевозок и найдите предложение на выбранной базе отправления.");
        if(result.approximate_distance)message+=tr(
            " Distance is approximate; ferry data is unavailable. Check the route, payment and delivery deadline before accepting.",
            " Расстояние приблизительное, данные паромов отсутствуют. Проверьте маршрут, оплату и срок доставки перед принятием.");
        return message;
    }
    case CreateStatus::AlreadyPresent:return tr("This job is already available at the selected company.","Такой заказ уже есть на выбранной базе.");
    case CreateStatus::Unsupported:return tr("Job creation is unavailable for this game code. See game.log.txt.","Создание заказа недоступно для этого кода игры. Подробности в game.log.txt.");
    case CreateStatus::NotReady:return tr("The profile is not ready. Load the session and try again.","Профиль ещё не готов. Загрузите сессию и повторите действие.");
    case CreateStatus::Cancelled:return tr("The request was cancelled. Read the loaded session again.","Запрос отменён. Заново считайте загруженную сессию.");
    case CreateStatus::InvalidSelection:return tr("The selected source, cargo or destination is no longer available. Read the session again.","Выбранная база, груз или получатель больше недоступны. Заново считайте сессию.");
    case CreateStatus::TrailerRequired:return tr("Select an owned trailer before creating its cargo offer.","Перед созданием груза выберите свой прицеп.");
    case CreateStatus::CargoUnavailable:return tr("This cargo is not compatible with the selected owned trailer or its limits.","Этот груз не подходит выбранному собственному прицепу или его ограничениям.");
    case CreateStatus::FreightTrailerUnavailable:return tr("No Freight Market trailer fits this cargo.","На рынке грузоперевозок нет подходящего прицепа для этого груза.");
    case CreateStatus::RouteDataUnavailable:return tr("Could not read road distance data for these companies. See game.log.txt.","Не удалось прочитать данные расстояния между этими базами. Подробности в game.log.txt.");
    case CreateStatus::DestinationUnavailable:return tr("The game rejected this destination for the cargo, route or trailer.","Игра не допускает этого получателя для выбранного груза, маршрута или прицепа.");
    case CreateStatus::NoSlot:return tr("This company has no available native job slots. Open its market or choose another company.","У этой базы нет доступных штатных слотов заказов. Откройте её рынок или выберите другую базу.");
    case CreateStatus::ReplaceRequired:return tr("Enable replacement of one offer at the source company, then try again.","Разрешите замену одного предложения на базе отправления и повторите действие.");
    case CreateStatus::AllocationFailed:return tr("The game could not allocate the new offer.","Игра не смогла выделить память для нового предложения.");
    case CreateStatus::SchedulingFailed:return tr("The game could not register the offer expiry. The request was not committed.","Не удалось зарегистрировать срок предложения. Запрос не был применён.");
    case CreateStatus::GenerationFailed:return tr("The native generator did not create the exact requested job. Try another cargo or destination.","Штатный генератор не создал точно выбранный заказ. Попробуйте другой груз или получателя.");
    default:return tr("Game data failed validation. No custom offer was committed. See game.log.txt.","Данные игры не прошли проверку. Новый заказ не применён. Подробности в game.log.txt.");
    }
}
bool ContainsName(std::string_view text, std::string_view query) {
    if (query.empty()) return true;
    auto wide=[](std::string_view value) {
        const int length=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,value.data(),static_cast<int>(value.size()),nullptr,0);
        std::wstring result(length,L'\0');
        if(length)MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,value.data(),static_cast<int>(value.size()),result.data(),length);
        return result;
    };
    const auto value=wide(text), needle=wide(query);
    if (needle.empty() || value.size()<needle.size()) return false;
    for(std::size_t n=0;n+needle.size()<=value.size();++n)
        if(CompareStringOrdinal(value.data()+n,static_cast<int>(needle.size()),needle.data(),static_cast<int>(needle.size()),TRUE)==CSTR_EQUAL)return true;
    return false;
}
void Shutdown() {
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    creation::Shutdown();
#endif
    creation_supported=false;pools=module=0;name_code={};log=nullptr;availability=Availability::UnsupportedCode;Reset();
}
#ifdef CARGO_CONTROL_CATALOG_PREVIEW
void PreviewCatalog(Catalog catalog,std::string error) {
    auto next = std::make_shared<View>(); next->session = ++session;
    next->supported=true;next->scanned=error.empty();next->catalog=std::move(catalog);next->error=std::move(error);
    next->availability = Availability::Ready;
    next->names_supported = true;
    next->creation_supported = true;
    next->delivery_time_supported = true;
    Publish(std::move(next));
}
#endif
}

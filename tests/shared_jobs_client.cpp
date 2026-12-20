#include "shared_jobs.h"
#include <algorithm>
#include "convoy_schedule.h"
#include <chrono>
#include <iostream>
#include <fstream>
#include <thread>

std::optional<shared_jobs::Result> WaitForResult() {
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(15);
    while(std::chrono::steady_clock::now()<deadline) {
        if(auto result=shared_jobs::Poll()) return result;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return {};
}

bool MatchesTestJob(const shared_jobs::Job& job) {
    return !job.american && job.origin=="company.volatile.tradeaux.berlin" &&
        job.destination=="company.volatile.posped.prague" && job.cargo=="cargo.apples" &&
        !job.all_cargos && job.delivery_time_x4;
}

bool CheckConvoy(const std::string& vtc,const std::string& job_id) {
    using namespace shared_jobs;
    if(!ListCompanies()) return false;
    const auto companies=WaitForResult();
    if(!companies || companies->status!=Status::Ok ||
       std::none_of(companies->companies.begin(),companies->companies.end(),[&](const auto& c){return c.id==vtc;}))
        return false;
    if(!ListConvoys(vtc)) return false;
    const auto convoys=WaitForResult();
    if(!convoys || convoys->status!=Status::Ok) return false;
    for(const auto& convoy:convoys->convoys) {
        for(const auto& entry:convoy.jobs) {
            if(entry.id!=job_id || !MatchesTestJob(entry.job)) continue;
            if(!LookupConvoyJob(job_id)) return false;
            const auto checked=WaitForResult();
            return checked && checked->status==Status::Ok && checked->job && MatchesTestJob(*checked->job);
        }
    }
    return false;
}

bool CheckLogistic(const std::filesystem::path& directory,std::string_view company,std::string_view pairing,std::string_view code) {
    using namespace shared_jobs;
    if(!CompleteLogisticLogin(pairing,code))return false;
    const auto login=WaitForResult();
    if(!login || login->status!=Status::Ok) return false;
    if(!ListManagedCompanies())return false;
    const auto managed=WaitForResult();
    if(!managed || managed->status!=Status::Ok ||
       std::none_of(managed->companies.begin(),managed->companies.end(),[&](const auto& entry){return entry.id==company;}))
        return false;
    const Job job{false,"company.volatile.tradeaux.berlin","company.volatile.posped.prague","cargo.apples",false,true};
    Convoy plan;
    plan.id=ConvoyUuid();
    plan.company=company;
    plan.details.title="Local test";
    MoscowDateTime tomorrow;
    tomorrow.SetDate(1);
    plan.date=std::string(tomorrow.day)+"."+tomorrow.month+"."+tomorrow.year;
    ConvoyJob first{ConvoyUuid(),job};
    first.start="18:00";
    first.end="19:30";
    first.alternate="cargo.pears";
    first.favorite=true;
    first.distance=123;
    plan.jobs.push_back(first);
    auto second=first;
    second.id=ConvoyUuid();
    second.start="21:00";
    second.end="22:00";
    plan.jobs.push_back(second);
    std::vector<Convoy> saved;
    if(!SaveConvoyLibrary({plan}) || !SaveConvoyLibrary({plan}))return false;
    // Simulate an interrupted write, then reopen from the last known good backup.
    std::ofstream(directory/L"CargoControlConvoys.json",std::ios::trunc)<<"{";
    if(!LoadConvoyLibrary(saved) || saved.size()!=1 ||
       saved[0].jobs.size()!=2 || !saved[0].jobs[0].favorite || saved[0].jobs[1].distance!=123 ||
       !PublishSchedule(saved.front()))return false;
    const auto published=WaitForResult();
    if(!published || published->status!=Status::Ok || !ListConvoys(company))return false;
    const auto schedules=WaitForResult();
    if(!schedules || schedules->status!=Status::Ok ||
       std::none_of(schedules->convoys.begin(),schedules->convoys.end(),[&](const auto& event) {
           return event.id==plan.id && event.revision==1 && event.jobs.size()==2 &&
                  event.jobs[0].alternate==first.alternate && event.jobs[1].start==second.start;
       }) || !CloseConvoy(company,plan.id))return false;
    const auto closedPlan=WaitForResult();
    if(!closedPlan || closedPlan->status!=Status::Ok)return false;
    if(!CreateConvoy(company,job,"Native client convoy","Test from the Windows client.",{},{}))return false;
    const auto result=WaitForResult();
    if(!result || result->status!=Status::Ok || !ListConvoys(company))return false;
    const auto list=WaitForResult();
    if(!list || list->status!=Status::Ok)return false;
    const auto convoy=std::find_if(list->convoys.begin(),list->convoys.end(),[](const auto& entry) {
        return entry.details.title=="Native client convoy";
    });
    if(convoy==list->convoys.end() ||
       !EditConvoy(company,convoy->id,"Native client revised convoy","Updated in the Windows client.",std::nullopt))return false;
    const auto edited=WaitForResult();
    if(!edited || edited->status!=Status::Ok || convoy->jobs.empty())return false;
    for(int i=0;i<2;++i){
        if(!ReportReceived(convoy->jobs.front().id))return false;
        const auto receipt=WaitForResult();
        if(!receipt || receipt->status!=Status::Ok)return false;
    }
    if(!ListConvoys(company,true))return false;
    const auto updated=WaitForResult();
    if(!updated || std::none_of(updated->convoys.begin(),updated->convoys.end(),[&](const auto& c){
        return c.id==convoy->id && !c.jobs.empty() && c.jobs.front().received==1;
    }))return false;
    if(!updated || updated->status!=Status::Ok ||
       std::none_of(updated->convoys.begin(),updated->convoys.end(),[&](const auto& entry) {
           return entry.id==convoy->id && entry.details.title=="Native client revised convoy" &&
                  entry.details.description=="Updated in the Windows client.";
       }) || !CloseConvoy(company,convoy->id))return false;
    const auto closed=WaitForResult();
    if(!closed || closed->status!=Status::Ok || !LogoutLogistic())return false;
    const auto logout=WaitForResult();
    return logout && logout->status==Status::Ok;
}

int wmain(int argc, wchar_t** argv) {
    if(argc < 3) return 2;
    const std::wstring_view action(argv[2]);
    shared_jobs::Initialize(std::filesystem::path(argv[1]));
    if(action==L"close-publish"){
        using namespace shared_jobs;
        SetMenuVisible(true);
        if(!Publish({false,"company.volatile.tradeaux.berlin","company.volatile.posped.prague","cargo.apples",false,true}))return 1;
        std::string signal;
        std::getline(std::cin,signal);
        SetMenuVisible(false);
        std::cout<<"closed"<<std::endl;
        auto result=WaitForResult();
        Shutdown();
        return result && result->status==Status::Offline ? 0 : 1;
    }
    if(action==L"offline"){
        using namespace shared_jobs;
        if(!Enabled() || ListCompanies())return 1;
        SetMenuVisible(true);
        if(!ListCompanies())return 1;
        auto result=WaitForResult();
        SetMenuVisible(false);
        CheckUpdate();
        const bool ok=result && result->status==Status::Offline && !ListCompanies() && !Busy();
        Shutdown();
        return ok ? 0 : 1;
    }
    shared_jobs::SetMenuVisible(true);
    if(action==L"companies"){
        if(!shared_jobs::ListCompanies())return 2;
        const auto result=WaitForResult();
        shared_jobs::Shutdown();
        if(!result || result->status!=shared_jobs::Status::Ok)return 1;
        std::cout << result->companies.size() << " companies\n";
        return 0;
    }
    if(action==L"pickup"){
        using namespace shared_jobs;
        const auto dir=std::filesystem::path(argv[1])/L"pickup-test";
        if(!std::filesystem::create_directory(dir))return 2;
        Initialize(dir);
        Convoy plan;
        plan.id=ConvoyUuid();
        plan.company=ConvoyUuid();
        plan.date="01.01.2027";
        plan.details.title="Local test";
        ConvoyJob leg{ConvoyUuid(),{false,"company.volatile.tradeaux.berlin","company.volatile.posped.prague","cargo.apples",false,true}};
        leg.start="18:00";leg.end="19:00";
        plan.jobs.push_back(leg);
        leg.id=ConvoyUuid();
        leg.pickup={-250.25,8,42,0.5};
        plan.jobs.push_back(leg);
        std::vector<Convoy> saved;
        const bool ok=SaveConvoyLibrary({plan}) && LoadConvoyLibrary(saved) && saved.size()==1 &&
            saved.front().jobs.size()==2 && !saved.front().jobs.front().pickup.Valid() &&
            saved.front().jobs.back().pickup==leg.pickup;
        Shutdown();
        std::filesystem::remove(dir/L"CargoControlConvoys.json");
        std::filesystem::remove(dir);
        return ok?0:3;
    }
    if(action==L"version"){
        using namespace shared_jobs;
        if(!NewerVersion("2.10.0","2.9.9")||NewerVersion("2.0.0","2.0.0")||NewerVersion("1.99.99","2.0.0")||
           NewerVersion("3.0","2.0.0")||NewerVersion("3.0.0-dev","2.0.0"))return 3;
        CheckUpdate();
        for(int i=0;i<100;++i){
            if(UpdateInfo("2.0.0").version=="2.0.1"){Shutdown();return 0;}
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
        }
        Shutdown();return 4;
    }
    if(std::wstring_view(argv[2])==L"history"){
        shared_jobs::SelectCompany(1);
        const auto path=std::filesystem::path(argv[1])/L"CargoControlHistory.json";
        std::ofstream(path)<<"[\"19.12.2026 18:05 · ETS2 · Old route · Old cargo · ~1062 km\"]";
        const custom_jobs::JobRequest request{7,custom_jobs::Market::OwnedTrailer,"company.volatile.tradeaux.berlin",
            "cargo.apples","company.volatile.posped.prague",false,true};
        shared_jobs::RecordOrder(request,"Город → База","груз 1",true,100);
        const auto mixed=shared_jobs::OrderHistory();
        if(mixed.size()!=2 || mixed[1].request || mixed[1].route!="Old route" || mixed[1].cargo!="Old cargo" || mixed[1].km!=-1062)return 1;
        for(int i=2;i<=55;i++)shared_jobs::RecordOrder(request,"Город → База","груз "+std::to_string(i),true,100);
        auto rows=shared_jobs::OrderHistory();
        return rows.size()==50 && rows.front().cargo=="груз 55" && rows.back().cargo=="груз 6" &&
            rows.front().game=="ATS" && rows.front().request && rows.front().request->origin==request.origin &&
            rows.front().request->destination==request.destination && rows.front().request->cargo==request.cargo &&
            rows.front().request->market==request.market && rows.front().request->delivery_time_x4 &&
            !rows.front().request->allow_replace && shared_jobs::LastCompany()==1?0:1;
    }
    if(!shared_jobs::Enabled()) {
        std::cerr << "Shared jobs endpoint did not load\n";
        return 2;
    }

    if(action==L"convoy" && argc==5) {
        const std::wstring_view company(argv[3]), job(argv[4]);
        const bool ok=CheckConvoy({company.begin(),company.end()},{job.begin(),job.end()});
        shared_jobs::Shutdown();
        return ok ? 0 : 1;
    }
    if(action==L"logistic" && argc==6) {
        const auto ascii=[](std::wstring_view value){return std::string(value.begin(),value.end());};
        const bool ok=CheckLogistic(argv[1],ascii(argv[3]),ascii(argv[4]),ascii(argv[5]));
        shared_jobs::Shutdown();
        return ok ? 0 : 1;
    }

    bool started = false;
    const bool publishing=action==L"publish" || action==L"publish-point";
    const convoy_point::Point pickup{-250.25,8,42,0.5};
    if(publishing) {
        shared_jobs::Job job{false,"company.volatile.tradeaux.berlin",
            "company.volatile.posped.prague","cargo.apples",false,true};
        if(action==L"publish-point")job.pickup=pickup;
        started=shared_jobs::Publish(job);
    } else if((action==L"lookup" || action==L"lookup-point") && argc==4) {
        const std::wstring_view code(argv[3]);
        started = shared_jobs::Lookup(std::string(code.begin(),code.end()));
    }
    if(!started) return 2;

    const auto result=WaitForResult();
    shared_jobs::Shutdown();
    if(!result) return 1;
    if(result->status!=shared_jobs::Status::Ok) {
        std::cerr << "Shared jobs status " << static_cast<int>(result->status) << '\n';
        return 1;
    }
    if(publishing) {
        std::cout << result->code << '\n';
        return 0;
    }
    if(!result->job || !MatchesTestJob(*result->job))return 1;
    if(action==L"lookup-point")return result->job->pickup==pickup && result->job->pickup_expires_unix>0 ? 0 : 1;
    return result->job->pickup.Valid() ? 1 : 0;
}

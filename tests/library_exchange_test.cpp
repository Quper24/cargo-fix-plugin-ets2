#include "shared_jobs.h"
#include <fstream>
#include <iostream>
using namespace shared_jobs;
namespace fs=std::filesystem;
#define CHECK(x) do { if(!(x)){std::cerr<<"Failed line "<<__LINE__<<": " #x "\n";return 1;} }while(0)
int main(){
    const auto dir=fs::temp_directory_path()/("ccl-"+ConvoyUuid().substr(0,12));
    CHECK(fs::create_directory(dir));
    Initialize(dir);
    Convoy original;
    original.id=ConvoyUuid();original.company=ConvoyUuid();original.revision=5;
    original.archived=true;original.date="13.12.2026";original.details.title="Москва";
    ConvoyJob first{ConvoyUuid(),{false,"company.a","company.b","cargo.food",true,true}};
    first.start="23:30";first.end="01:00";first.pickup={1,2,3,.75};first.favorite=true;
    first.alternate="cargo.other";first.distance=1100;
    original.jobs.push_back(first);
    auto draft=original;draft.archived=false;draft.id=ConvoyUuid();draft.jobs[0].id=ConvoyUuid();
    auto file=dir/L"рейсы.cclib";
    LibraryPreview p;
    CHECK(ExportLibrary(file,{original,draft}));
    std::ifstream input(file,std::ios::binary);
    std::string bytes{std::istreambuf_iterator<char>(input),{}};input.close();
    CHECK(bytes.find(original.company)==std::string::npos);
    CHECK(PreviewLibrary(file,{},p)&&p.additions.size()==1);
    auto& imported=p.additions.front();
    CHECK(imported.company.empty()&&!imported.revision&&imported.id!=original.id&&imported.archived);
    CHECK(imported.jobs[0].pickup==first.pickup && imported.jobs[0].favorite && imported.jobs[0].alternate==first.alternate);
    CHECK(imported.jobs[0].end=="01:00"&&imported.jobs[0].distance==1100);
    std::vector<Convoy> local{draft};
    CHECK(SaveConvoyLibrary(local));
    CHECK(MergeLibrary(local,p,false)&&local.size()==2&&local[0].company==draft.company);
    CHECK(LibraryBackups().size()==1);
    CHECK(LoadConvoyLibrary(local)&&local.size()==2);
    CHECK(PreviewLibrary(file,local,p)&&p.duplicates==1&&p.additions.empty());
    CHECK(!MergeLibrary(local,p,true)&&local.size()==2);
    auto edited=original;edited.jobs[0].note="Изменено";
    CHECK(ExportLibrary(file,{edited})&&PreviewLibrary(file,local,p)&&p.conflicts.size()==1);
    CHECK(!MergeLibrary(local,p,false)&&MergeLibrary(local,p,true)&&local.size()==3);
    CHECK(PreviewLibrary(file,local,p)&&p.duplicates==1);
    CHECK(RestoreLibrary(local,LibraryBackups().back())&&local.size()==1&&local.front().id==draft.id);
    CHECK(ExportLibrary(file,{original,draft},true,false)&&PreviewLibrary(file,{},p)&&p.additions.size()==2);
    CHECK(!p.additions[0].jobs.front().pickup.Valid()&&!p.additions[1].archived);
    auto other=original;other.id=ConvoyUuid();other.jobs[0].id=ConvoyUuid();
    CHECK(ExportLibrary(file,{other})&&PreviewLibrary(file,{original},p)&&p.duplicates==1);
    auto full=original;
    auto onward=first;onward.id=ConvoyUuid();onward.job.cargo="cargo.vegetables";
    full.jobs.push_back(onward);
    CHECK(ExportLibrary(file,{full})&&PreviewLibrary(file,{},p));
    auto received=p.additions;
    CHECK(ExportLibrary(file,{original})&&PreviewLibrary(file,received,p));
    CHECK(p.duplicates==1 && p.duplicate_legs==1 && p.conflicts.empty() && p.additions.empty());
    auto independent=full;
    independent.details.title="Другой конвой";
    independent.id=ConvoyUuid();
    for(auto& leg:independent.jobs)leg.id=ConvoyUuid();
    CHECK(ExportLibrary(file,{independent})&&PreviewLibrary(file,received,p));
    CHECK(p.additions.size()==1 && p.additions.front().jobs.size()==2);
    auto stale=local;stale.front().details.title="Unsaved";
    CHECK(!MergeLibrary(stale,p,false));
    CHECK(LoadConvoyLibrary(local)&&local.front().details.title==draft.details.title);
    bytes.insert(bytes.find('[')+1,"{},");
    std::ofstream(file,std::ios::binary)<<bytes;
    CHECK(PreviewLibrary(file,{},p)&&p.invalid==1&&p.additions.size()==1);
    std::ofstream(file,std::ios::binary)<<"{";
    CHECK(!PreviewLibrary(file,local,p)&&p.additions.empty());
    for(int i=0;i<12;++i){
        other.details.title=std::to_string(i);
        CHECK(ExportLibrary(file,{other})&&PreviewLibrary(file,local,p)&&MergeLibrary(local,p,true));
    }
    CHECK(LibraryBackups().size()==10);
    CHECK(!ExportLibrary(dir/L"CargoControlConvoys.json",{original}));
    Shutdown();
    fs::remove_all(dir);
}

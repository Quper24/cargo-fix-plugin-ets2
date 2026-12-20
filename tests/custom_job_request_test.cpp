#include "custom_job_request.h"
#include "custom_job_events.h"
#include "custom_trailer_cargos.h"
#include <cstdio>
#include <chrono>
#include <cstdlib>
#include <cstring>
#define Check(value) do {if(!(value)){std::fprintf(stderr,"Creation check failed: %d\n",__LINE__);std::exit(1);}}while(0)
using namespace custom_jobs;
struct List {
    std::vector<unsigned char> bytes=std::vector<unsigned char>(4096);
    unsigned writes=0;
    bool Range(std::uintptr_t at,std::size_t count){return at>=0x100 && at<bytes.size() && count<=bytes.size()-at;}
    Reader read=[this](std::uintptr_t at,void* out,std::size_t size){if(!Range(at,size))return false;std::memcpy(out,bytes.data()+at,size);return true;};
    creation::WritableCheck writable=[this](std::uintptr_t at,std::size_t size){return Range(at,size);};
    creation::Writer write=[this](std::uintptr_t at,const void* data,std::size_t size){Check(Range(at,size));++writes;std::memcpy(bytes.data()+at,data,size);};
    template<class T> void Put(std::uintptr_t at,T value){Check(Range(at,sizeof(value)));std::memcpy(bytes.data()+at,&value,sizeof(value));}
    template<class T> T Get(std::uintptr_t at){T value{};Check(Read(read,at,value));return value;}
    List(){
        Put<std::uint64_t>(0x140,4);
        const std::uintptr_t nodes[]={0x148,0x200,0x240,0x280,0x2c0};
        for(unsigned n=0;n<5;++n){Put(nodes[n],nodes[(n+1)%5]);Put(nodes[n]+8,nodes[(n+4)%5]);}
        for(unsigned n=1;n<5;++n){const std::uintptr_t event=0x400+n*0x40;Put(nodes[n]+16,event);Put<std::uintptr_t>(event+0x18,n==3?0xbbb:0xaaa);Put<std::uint32_t>(event+0x20,n==2?1:0);Put<std::uint32_t>(event+0x10,100+n);}
    }
};
int main(){
    Catalog catalog;
    catalog.companies={{"company.volatile.a.x","x","Coca-Cola",{"cargo.salt"},{}},
                       {"company.volatile.b.y","y","FedEx",{},{"cargo.salt"}},
                       {"company.volatile.c.y","y","FedEx",{},{"cargo.other"}}};
    catalog.cargos={{"cargo.salt","Salt"},{"cargo.mod_tank","Mod cargo"}};
    catalog.companies[1].incoming.push_back("cargo.mod_tank");
    JobRequest request{7,Market::Freight,"company.volatile.a.x","cargo.salt","company.volatile.b.y",false};
    Check(ValidSelection(catalog,request));
    auto wrong=request;wrong.destination="FedEx";Check(!ValidSelection(catalog,wrong));
    wrong=request;wrong.destination="company.volatile.c.y";Check(!ValidSelection(catalog,wrong));
    wrong=request;wrong.destination=wrong.origin;Check(!ValidSelection(catalog,wrong));
    wrong=request;wrong.cargo="Salt";Check(!ValidSelection(catalog,wrong));
    request.market=Market::OwnedTrailer;Check(ValidSelection(catalog,request));
    auto foreign=request;foreign.cargo="cargo.mod_tank";
    Check(ValidSelection(catalog,foreign)); // Owned cargo is independent of the source's outgoing list.
    foreign.market=Market::Freight;Check(!ValidSelection(catalog,foreign));
    foreign.all_cargos=true;Check(ValidSelection(catalog,foreign));
    foreign.destination="company.volatile.c.y";Check(ValidSelection(catalog,foreign)); // Receiver assortment is optional too.
    foreign.all_cargos=false;Check(!ValidSelection(catalog,foreign));
    foreign.all_cargos=true;foreign.cargo="cargo.not_loaded";Check(!ValidSelection(catalog,foreign));
    foreign.cargo="cargo.mod_tank";foreign.destination=foreign.origin;Check(!ValidSelection(catalog,foreign));
    TrailerCargos trailer;
    {
        Catalog route=catalog;
        auto& source=route.companies[0];
        source.outgoing.push_back("cargo.mod_tank");
        source.incoming={"cargo.salt"};
        route.companies[1].incoming={"cargo.salt"};
        route.companies[2].incoming={"cargo.mod_tank"};
        route.companies[1].region=route.companies[2].region="poland";
        source.region="germany";
        Check(RouteCargos(route,nullptr,false,trailer,false,"","","")==source.outgoing);
        Check(RouteCargos(route,nullptr,false,trailer,false,"","","",{},"x","germany")==source.outgoing);
        Check(RouteCargos(route,nullptr,false,trailer,false,"","","",{},"y","poland").empty());
        Check(RouteCargos(route,nullptr,false,trailer,false,"y","poland",route.companies[2].id,{},"x","germany")==
              std::vector<std::string>{"cargo.mod_tank"});
        Check(RouteCargos(route,nullptr,false,trailer,false,"","poland","",{},"x","germany")==source.outgoing);
        route.cargos[1].freight_trailer_unavailable=true;
        Check(RouteCargos(route,nullptr,false,trailer,false,"","","")==std::vector<std::string>{"cargo.salt"});
        route.cargos[1].freight_trailer_unavailable=false;
        Check(RouteCargos(route,&source,false,trailer,false,"y","poland","")==source.outgoing);
        Check(RouteCargos(route,&source,false,trailer,false,"y","poland","",
            [&](const Company& base){return base.id==route.companies[2].id;})==std::vector<std::string>{"cargo.mod_tank"});
        Check(RouteCargos(route,&source,false,trailer,false,"y","poland",route.companies[2].id)==
              std::vector<std::string>{"cargo.mod_tank"});
        Check(RouteCargos(route,&source,false,trailer,false,"y","germany","").empty());
        Check(RouteCargos(route,&source,false,trailer,false,"x","","").empty());
        Check(RouteCargos(route,&source,false,trailer,true,"x","","").size()==2);
        TrailerCargos attached{TrailerCargoStatus::Ready,{"cargo.mod_tank"}};
        Check(RouteCargos(route,&source,true,attached,false,"y","poland",route.companies[1].id)==
              std::vector<std::string>{"cargo.mod_tank"});
    }
    Check(AvailableCargos(catalog,&catalog.companies[0],false,trailer).size()==1);
    Check(AvailableCargos(catalog,&catalog.companies[0],true,trailer).empty());
    Check(AvailableCargos(catalog,&catalog.companies[0],false,trailer,true).size()==2);
    Check(AvailableCargos(catalog,nullptr,false,trailer,true).size()==2);
    {
        Catalog filtered=catalog;
        filtered.cargos[0].freight_trailer_unavailable=true;
        Check(AvailableCargos(filtered,&filtered.companies[0],false,trailer).empty());
        Check(AvailableCargos(filtered,nullptr,false,trailer,true)==std::vector<std::string>{"cargo.mod_tank"});
        auto freight=request;
        freight.market=Market::Freight;
        Check(!ValidSelection(filtered,freight));
        Check(ValidSelection(filtered,freight,false));
        freight.all_cargos=true;
        Check(!ValidSelection(filtered,freight));
        Check(ValidSelection(filtered,request));
        TrailerCargos own{TrailerCargoStatus::Ready,{"cargo.salt"}};
        Check(AvailableCargos(filtered,&filtered.companies[0],true,own)==std::vector<std::string>{"cargo.salt"});
    }
    {
        List native;
        const std::uintptr_t cargo=0x800, rows=0x900, trailer_def=0x980;
        Check(FreightTrailerUnavailable(native.read,cargo));
        native.Put<std::uint64_t>(cargo+0xe0,1);
        native.Put(cargo+0xd8,rows);
        Check(!FreightTrailerUnavailable(native.read,cargo)); // An unreadable trailer is inconclusive.
        native.Put(rows+8,trailer_def);
        native.Put(cargo+0x98,4.f);
        native.Put(cargo+0x9c,3000.f);
        native.Put(trailer_def+0x30,20000.f);
        native.Put(trailer_def+0x34,2000.f);
        native.Put(trailer_def+0x38,10000.f);
        native.Put(trailer_def+0x40,3.f);
        Check(FreightTrailerUnavailable(native.read,cargo));
        native.Put(trailer_def+0x40,4.f);
        Check(!FreightTrailerUnavailable(native.read,cargo));
        native.Put(trailer_def+0x30,14999.f);
        Check(FreightTrailerUnavailable(native.read,cargo));
    }
    Check(AvailableCargos(catalog,&catalog.companies[0],true,trailer,true).empty()); // No trailer still means no compatible cargo.
    trailer.status=TrailerCargoStatus::Ready;
    trailer.cargos={"cargo.salt","cargo.mod_tank"};
    const auto global=AvailableCargos(catalog,&catalog.companies[0],true,trailer);
    Check(global.size()==2);
    Check(global==AvailableCargos(catalog,&catalog.companies[1],true,trailer));
    Check(global==AvailableCargos(catalog,nullptr,true,trailer));
    trailer.cargos={"cargo.mod_tank"};
    Check(!trailer.Allows(request.cargo));
    Check(AvailableCargos(catalog,&catalog.companies[0],true,trailer)==std::vector<std::string>{"cargo.mod_tank"});
    trailer.status=TrailerCargoStatus::NoTrailer;
    Check(AvailableCargos(catalog,&catalog.companies[0],true,trailer).empty());
    Check(AvailableCargos(catalog,&catalog.companies[0],false,trailer).size()==1);
    trailer.status=TrailerCargoStatus::Failed;Check(!trailer.Allows("cargo.mod_tank"));
    auto any_receiver=request;any_receiver.destination="company.volatile.c.y";
    Check(ValidSelection(catalog,any_receiver)); // Direct owned jobs ignore receiver assortment too.
    any_receiver.market=Market::Freight;Check(!ValidSelection(catalog,any_receiver));
    RequestQueue queue;Check(queue.Push(request));Check(!queue.Push(wrong));
    Check(queue.Take()->destination==request.destination);Check(!queue.Take());
    Check(queue.Push(request));queue.Clear();Check(!queue.Take());
    std::vector<OfferState> offers={{1,"b.y",200},{2,"c.z",200},{0,"",0}};
    Check(ChooseFreightSlot(offers,1,"b.y",100,false).status==CreateStatus::AlreadyPresent);
    Check(ChooseFreightSlot(offers,1,"d.z",100,false).status==CreateStatus::ReplaceRequired);
    Check(ChooseFreightSlot(offers,1,"d.z",100,true).index==0);
    Check(ChooseFreightSlot(offers,3,"d.z",100,false).index==2);
    offers[0].expires=100;Check(ChooseFreightSlot(offers,3,"d.z",100,false).index==0);
    offers.resize(2);offers[0].expires=200;
    Check(ChooseFreightSlot(offers,3,"d.z",100,false).status==CreateStatus::ReplaceRequired);
    Check(ChooseFreightSlot(offers,3,"d.z",100,true).status==CreateStatus::Created);
    Check(ChooseFreightSlot({},3,"d.z",100,true).status==CreateStatus::NoSlot);
    for(std::uint32_t count=1;count<=1024;count*=2)
        for(std::uint32_t index=0;index<count;++index)
            Check((std::uint64_t{FreightTrailerDraw(index,count)}*count>>32)==index);
    for(std::uint32_t index=0;index<7;++index)
        Check((std::uint64_t{FreightTrailerDraw(index,7)}*7>>32)==index);
    {
        List native;
        constexpr std::uintptr_t cargo=0x800,rows=0x900,first=0xa00,second=0xb00,country=0xc00,limits=0xf00;
        native.Put<std::uint64_t>(cargo+0xe0,2);native.Put(cargo+0xd8,rows);
        native.Put(rows+8,first);native.Put(rows+24,second);
        native.Put(cargo+0x98,70.f);native.Put(cargo+0x9c,21300.f);
        for(auto trailer:{first,second}){
            native.Put(trailer+0x30,50000.f);native.Put(trailer+0x34,0.f);
            native.Put(trailer+0x38,9500.f);native.Put<unsigned>(trailer+0x3c,3);
            native.Put(trailer+0x40,72.f);
        }
        native.Put(first+0x40,60.f);
        Check(FreightTrailerChoices(native.read,cargo)==std::vector<std::uint32_t>{1});
        native.Put(first+0x40,72.f);native.Put<unsigned>(first+0x3c,2);
        native.Put(country+0x298,limits);native.Put<std::uint64_t>(country+0x2a0,4);
        native.Put(limits+8,36000.f);native.Put(limits+12,40000.f);
        Check(FreightTrailerChoices(native.read,cargo,country,country,7500.f)==std::vector<std::uint32_t>{1});
        Check(FreightTrailerChoices(native.read,cargo,country,country,10000.f)->empty());
        native.Put(second+0x30,30000.f);
        Check(FreightTrailerChoices(native.read,cargo,country,country,7500.f)->empty());
    }
    std::uintptr_t candidates[]={11,22,33};Check(KeepCandidate(candidates,3,22)==1 && candidates[0]==22);
    Check(KeepCandidate(candidates,3,44)==0);
    using namespace custom_jobs::creation;
    List list;std::vector<EventNode> selected;
    list.Put<std::uintptr_t>(0x720,0x800);list.Put<std::uint64_t>(0x728,2);
    const DirectRouteRow first{0xaaa,150,3,0x1234},second{0xbbb,250,UINT16_MAX,0x4321};
    list.Put(0x800,first);list.Put(0x810,second);
    {
        const DepotIndex index{{0xaaa,1},{0xbbb,0},{0xccc,2}};
        const auto km=ReadOutgoing(list.read,0x700,index);
        Check(km==DepotDistances({250,150,0}));
        DistanceBounds bounds{150,250};
        Check(bounds.Allows(150) && bounds.Allows(250) && !bounds.Allows(0));
        Check(!bounds.Allows(149) && !bounds.Allows(251));
        Check(DisplayDistanceRounded(161,true)==100 && DisplayDistanceRounded(161,false)==161);
        const DistanceBounds miles{100,100,true};
        Check(miles.Allows(161) && !miles.Allows(160) && !miles.Allows(162));
        const DistanceBounds skill_cap{100,100,true,160};
        Check(!skill_cap.Allows(161));
        bounds.maximum=100;
        Check(!bounds.Allows(120));
        Check(ReadOutgoing(list.read,UINTPTR_MAX-8,index).empty());
        constexpr unsigned n=6490;
        List large;
        large.bytes.resize(0x800+n*sizeof(DirectRouteRow));
        large.Put<std::uintptr_t>(0x720,0x800);
        large.Put<std::uint64_t>(0x728,n);
        DepotIndex ids;
        for(unsigned i=0;i<n;++i){
            ids.emplace(0x10000+i*16,i);
            large.Put(0x800+i*sizeof(DirectRouteRow),DirectRouteRow{0x10000+i*16,std::uint16_t(i%6000+1)});
        }
        std::vector<double> samples;
        unsigned total=0;
        for(unsigned pass=0;pass<101;++pass){
            const auto start=std::chrono::steady_clock::now();
            const auto result=ReadOutgoing(large.read,0x700,ids);
            DistanceBounds filter{500,1500};
            total+=std::count_if(result.begin(),result.end(),[&](unsigned km){return filter.Allows(km);});
            samples.push_back(std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count());
        }
        Check(total==101*1001);
        std::sort(samples.begin(),samples.end());
        std::printf("6490 outgoing rows + range filter: median %.1f us, p95 %.1f us\n",samples[50],samples[95]);
    }
    DirectRouteRow route;
    Check(ReadDirectRoute(list.read,0x700,0xbbb,route));
    Check(route.destination==0xbbb && route.distance==250 && route.ferry==UINT16_MAX && route.reserved==0x4321);
    Check(!ReadDirectRoute(list.read,0x700,0xccc,route));
    bool approximate=false;
    Check(PrepareDirectRoute(list.read,0x700,0xbbb,route,approximate));
    Check(!approximate && route.distance==250 && route.reserved==0x4321);
    // Missing forward data uses only the reverse distance, never its ferry index.
    list.Put<std::uintptr_t>(0xcec,0xd00);list.Put<std::uint64_t>(0xcf4,1);
    list.Put(0xd00,DirectRouteRow{0x700,420,7,0x5678});
    Check(PrepareDirectRoute(list.read,0x700,0xccc,route,approximate));
    Check(approximate && route.destination==0xccc && route.distance==420 && route.ferry==UINT16_MAX && route.reserved==0);
    list.Put<std::uint64_t>(0xcf4,0);
    Check(PrepareDirectRoute(list.read,0x700,0xccc,route,approximate));
    Check(approximate && route.distance==250); // Upper median of existing positive distances.
    list.Put<std::uint64_t>(0x728,0);list.Put<std::uintptr_t>(0x720,0);
    Check(PrepareDirectRoute(list.read,0x700,0xccc,route,approximate));
    Check(approximate && route.distance==1000 && route.destination==0xccc);
    list.Put<std::uint64_t>(0x728,1); // A nonempty table with a null pointer stays an error.
    Check(!PrepareDirectRoute(list.read,0x700,0xccc,route,approximate));
    Check(!approximate);
    list.Put<std::uintptr_t>(0x720,0xff8);
    Check(!PrepareDirectRoute(list.read,0x700,0xccc,route,approximate));
    list.Put<std::uintptr_t>(0x720,0x800);list.Put<std::uint64_t>(0x728,2);
    Check(!ReadDirectRoute(list.read,UINTPTR_MAX-8,0xbbb,route));
    list.Put<std::uint64_t>(0x728,1000001);Check(!ReadDirectRoute(list.read,0x700,0xbbb,route));
    Check(!PrepareDirectRoute(list.read,0x700,0xccc,route,approximate));
    // Trailer countries and cargo frequency/skills do not affect physical compatibility.
    list.Put<std::uintptr_t>(0x9a8,0xb00);list.Put<std::uint64_t>(0x9b0,1);list.Put<std::uint64_t>(0xb00,17);
    list.Put<std::uint64_t>(0xa48,17);list.Put<float>(0xa40,100);list.Put<float>(0xa30,1000);
    list.Put<float>(0x998,10);list.Put<float>(0x99c,20);
    Check(CargoFitsTrailer(list.read,0x900,0xa00));
    list.Put<std::uint64_t>(0xa48,18);Check(!CargoFitsTrailer(list.read,0x900,0xa00));
    list.Put<std::uint64_t>(0xa48,17);list.Put<float>(0xa40,5);Check(!CargoFitsTrailer(list.read,0x900,0xa00));
    list.Put<float>(0xa40,100);list.Put<float>(0xa30,10);Check(!CargoFitsTrailer(list.read,0x900,0xa00));
    Check(!CargoFitsTrailer(list.read,UINTPTR_MAX-8,0xa00));
    list.Put<std::uintptr_t>(0x600,0xaaa);list.Put<std::uintptr_t>(0x610,0xbbb);
    list.Put<std::uint32_t>(0x618,0x12345678);
    std::uintptr_t rows[]={0x600,0x610};std::uint64_t row_count=2;
    Check(!KeepDestination(list.read,rows,row_count,1,0xbbb)&&row_count==0);
    row_count=2;Check(KeepDestination(list.read,rows,row_count,UINT64_MAX,0xbbb)&&row_count==1&&rows[0]==0x610);
    Check(list.Get<std::uint32_t>(rows[0]+8)==0x12345678); // Borrowed route metadata stays intact.
    Check(CollectSlotEvents(list.read,list.writable,0x100,0xaaa,0,selected));
    Check(selected.size()==2 && selected[0].node==0x200 && selected[1].node==0x2c0);
    for(const auto& event:selected)Check(UnlinkSlotEvent(list.read,list.writable,list.write,0x100,event.node));
    Check(list.Get<std::uint64_t>(0x140)==2);
    Check(CollectSlotEvents(list.read,list.writable,0x100,0xaaa,0,selected)&&selected.empty());
    Check(CollectSlotEvents(list.read,list.writable,0x100,0xaaa,1,selected)&&selected.size()==1&&selected[0].node==0x240);
    Check(CollectSlotEvents(list.read,list.writable,0x100,0xbbb,0,selected)&&selected.size()==1&&selected[0].node==0x280);
    Check(!UnlinkSlotEvent(list.read,list.writable,list.write,0x100,0x148));
    List corrupt;corrupt.Put<std::uintptr_t>(0x208,0x999);
    Check(!CollectSlotEvents(corrupt.read,corrupt.writable,0x100,0xaaa,0,selected));
    Check(!UnlinkSlotEvent(corrupt.read,corrupt.writable,corrupt.write,0x100,0x200)&&corrupt.writes==0);
    List cycle;cycle.Put<std::uintptr_t>(0x2c0,0x200);
    Check(!CollectSlotEvents(cycle.read,cycle.writable,0x100,0xaaa,0,selected));
    List count;count.Put<std::uint64_t>(0x140,3);
    Check(!CollectSlotEvents(count.read,count.writable,0x100,0xaaa,0,selected));
    std::puts("Creation selection, queue, replacement and targeted event checks passed.");
}

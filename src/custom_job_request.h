#pragma once
#include "custom_job_catalog.h"
#include <optional>
#include <unordered_map>

namespace custom_jobs {
enum class Market { Freight, OwnedTrailer };
struct JobRequest {
    std::uint64_t session=0;
    Market market=Market::Freight;
    std::string origin, cargo, destination;
    bool allow_replace=true;
    bool delivery_time_x4=false;
    bool all_cargos=false;
    std::uint64_t receipt=0;
};
enum class CreateStatus {
    Created, AlreadyPresent, Unsupported, NotReady, Cancelled, InvalidSelection,
    TrailerRequired, CargoUnavailable, DestinationUnavailable, NoSlot, ReplaceRequired,
    InvalidGameData, AllocationFailed, GenerationFailed, SchedulingFailed, RouteDataUnavailable, FreightTrailerUnavailable
};
struct CreateResult {
    CreateStatus status=CreateStatus::Cancelled;
    Market market=Market::Freight;
    bool approximate_distance=false;
    bool Success() const { return status==CreateStatus::Created || status==CreateStatus::AlreadyPresent; }
};
struct DirectRouteRow {
    std::uintptr_t destination=0;
    std::uint16_t distance=0,ferry=UINT16_MAX;
    std::uint32_t reserved=0;
};
static_assert(sizeof(DirectRouteRow)==16);
inline double DisplayDistance(double km,bool american) {
    return american ? km/1.609344 : km;
}
inline unsigned DisplayDistanceRounded(unsigned km,bool american) {
    return static_cast<unsigned>(DisplayDistance(km,american)+.5);
}
struct DistanceBounds {
    unsigned minimum=0,maximum=65535;
    bool american=false;
    unsigned skill_maximum_km=65535;
    bool Allows(unsigned km) const {
        const auto displayed=DisplayDistanceRounded(km,american);
        return km && km<=skill_maximum_km && displayed>=minimum && displayed<=maximum;
    }
};
using DepotDistances=std::vector<std::uint16_t>;
using DepotIndex=std::unordered_map<std::uintptr_t,std::size_t>;
// One outgoing table, read in batches. Reverse routes and synthetic distances
// are not reliable enough for filtering.
inline DepotDistances ReadOutgoing(const Reader& read,std::uintptr_t company,const DepotIndex& index){
    std::uintptr_t rows=0;
    std::uint64_t count=0;
    if(!company || company>UINTPTR_MAX-0x30 || !Read(read,company+0x20,rows) ||
       !Read(read,company+0x28,count) || count>1000000 || !rows ||
       rows>UINTPTR_MAX-count*sizeof(DirectRouteRow))return {};
    DepotDistances distances(index.size());
    std::array<DirectRouteRow,256> batch;
    for(std::size_t i=0;i<count;){
        const auto size=std::min<std::size_t>(batch.size(),count-i);
        if(!read(rows+i*sizeof(DirectRouteRow),batch.data(),size*sizeof(DirectRouteRow)))return {};
        for(std::size_t j=0;j<size;++j){
            const auto& row=batch[j];
            if(!row.distance || row.destination==company)continue;
            const auto it=index.find(row.destination);
            if(it!=index.end() && it->second<distances.size() && !distances[it->second])
                distances[it->second]=row.distance;
        }
        i+=size;
    }
    return distances;
}
inline bool ReadDirectRoute(const Reader& read,std::uintptr_t company,std::uintptr_t destination,DirectRouteRow& result){
    result={};
    std::uintptr_t rows=0;std::uint64_t count=0;
    if(!company || company>UINTPTR_MAX-0x30 || !destination || !Read(read,company+0x20,rows)||
       !Read(read,company+0x28,count)||count>1000000||!rows||rows>UINTPTR_MAX-count*sizeof(DirectRouteRow))return false;
    for(std::uint64_t n=0;n<count;++n){
        DirectRouteRow row;
        if(!Read(read,rows+n*sizeof(row),row))return false;
        if(row.destination==destination){result=row;return true;}
    }
    return false;
}
inline bool PrepareDirectRoute(const Reader& read,std::uintptr_t company,std::uintptr_t destination,
                               DirectRouteRow& result,bool& approximate){
    result={};approximate=false;
    std::uintptr_t rows=0;std::uint64_t count=0;
    if(!company || company>UINTPTR_MAX-0x30 || !destination ||
       !Read(read,company+0x20,rows) || !Read(read,company+0x28,count) || count>1000000 ||
       (count && (!rows || rows>UINTPTR_MAX-count*sizeof(DirectRouteRow))))return false;
    std::vector<std::uint16_t> distances;
    for(std::uint64_t n=0;n<count;++n){
        DirectRouteRow row;
        if(!Read(read,rows+n*sizeof(row),row))return false;
        if(row.destination==destination){result=row;return true;}
        if(row.destination && row.distance)distances.push_back(row.distance);
    }
    // Reverse-direction ferry metadata belongs to a different route. Only reuse
    // its distance; the approximate offer does not claim a known ferry crossing.
    DirectRouteRow reverse;
    std::uint16_t distance=1000; // Nominal kilometres when the depot has no distance data.
    if(ReadDirectRoute(read,destination,company,reverse) && reverse.distance)distance=reverse.distance;
    else if(!distances.empty()){
        const auto middle=distances.begin()+distances.size()/2;
        std::nth_element(distances.begin(),middle,distances.end());
        distance=*middle;
    }
    result={destination,distance,UINT16_MAX,0};
    approximate=true;
    return true;
}
inline bool ValidSelection(const Catalog& catalog,const JobRequest& request,bool check_freight_trailer=true) {
    if(request.origin.empty() || request.origin==request.destination || request.origin.size()>512 || request.destination.size()>512 || request.cargo.size()>512 ||
       (request.market!=Market::Freight && request.market!=Market::OwnedTrailer))return false;
    const Company *from=nullptr,*to=nullptr;
    for(const auto& company:catalog.companies){if(company.id==request.origin)from=&company;if(company.id==request.destination)to=&company;}
    const auto cargo=std::find_if(catalog.cargos.begin(),catalog.cargos.end(),[&](const auto& item){return item.id==request.cargo;});
    if(!from || !to || cargo==catalog.cargos.end())return false;
    if(request.market==Market::OwnedTrailer)return true;
    return (!check_freight_trailer || !cargo->freight_trailer_unavailable) && (request.all_cargos ||
        (std::find(from->outgoing.begin(),from->outgoing.end(),request.cargo)!=from->outgoing.end() && Accepts(*to,request.cargo)));
}
class RequestQueue {
public:
    bool Push(const JobRequest& request) { if(pending)return false;pending=request;return true; }
    std::optional<JobRequest> Take() { auto result=std::move(pending);pending.reset();return result; }
    void Clear() {pending.reset();}
private:
    std::optional<JobRequest> pending;
};
struct OfferState {
    std::uintptr_t cargo=0;
    std::string destination;
    std::uint32_t expires=0;
};
struct SlotChoice { CreateStatus status=CreateStatus::NoSlot; std::size_t index=0; };
inline SlotChoice ChooseFreightSlot(const std::vector<OfferState>& offers,std::uintptr_t cargo,const std::string& destination,
                                   std::uint32_t now,bool replace) {
    std::optional<std::size_t> free,same,first;
    for(std::size_t n=0;n<offers.size();++n){
        const auto& offer=offers[n];
        if(offer.cargo==cargo && offer.destination==destination && offer.expires>now)return {CreateStatus::AlreadyPresent,n};
        if(!first)first=n;
        if(!offer.cargo || offer.expires<=now){if(!free)free=n;}
        else if(offer.cargo==cargo && !same)same=n;
    }
    // The ordinary native generator forbids another offer for the same cargo.
    if(same)return {replace?CreateStatus::Created:CreateStatus::ReplaceRequired,*same};
    if(free)return {CreateStatus::Created,*free};
    if(first)return {replace?CreateStatus::Created:CreateStatus::ReplaceRequired,*first};
    return {};
}
// Native temporary candidate vectors contain borrowed pointers. Filter without
// releasing objects or changing permanent company/cargo definitions.
inline std::uint64_t KeepCandidate(std::uintptr_t* data,std::uint64_t count,std::uintptr_t wanted) {
    for(std::uint64_t n=0;n<count;++n)if(data[n]==wanted){data[0]=wanted;return 1;}
    return 0;
}
// Inverse of the game's (random * row_count) >> 32 selection.
inline std::uint32_t FreightTrailerDraw(std::uint32_t index,std::uint32_t count) {
    return static_cast<std::uint32_t>(((std::uint64_t{2}*index+1)<<31)/count);
}
inline bool KeepDestination(const Reader& read,std::uintptr_t* rows,std::uint64_t& count,
                            std::uint64_t cutoff,std::uintptr_t wanted) {
    for(std::uint64_t n=0;n<count;++n){
        std::uintptr_t company=0;
        if((cutoff==UINT64_MAX || n<cutoff) && Read(read,rows[n],company) && company==wanted){
            rows[0]=rows[n];count=1;return true;
        }
    }
    count=0;return false;
}
}

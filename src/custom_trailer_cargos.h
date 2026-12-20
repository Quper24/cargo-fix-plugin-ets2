#pragma once
#include "custom_job_catalog.h"
#include <cmath>
#include <optional>
#include <string_view>
#include <unordered_set>

namespace custom_jobs {
enum class TrailerCargoStatus { Unsupported, NoTrailer, Ready, Failed };
struct TrailerCargos {
    TrailerCargoStatus status=TrailerCargoStatus::Unsupported;
    std::vector<std::string> cargos;
    bool Allows(const std::string& cargo) const {
        return status==TrailerCargoStatus::Ready && std::find(cargos.begin(),cargos.end(),cargo)!=cargos.end();
    }
};
inline std::vector<std::string> AvailableCargos(const Catalog& catalog,const Company* company,bool owned,const TrailerCargos& filter,bool all_cargos=false){
    std::vector<std::string> result;
    if(owned){for(const auto& cargo:catalog.cargos)if(filter.Allows(cargo.id))result.push_back(cargo.id);}
    else if(all_cargos){for(const auto& cargo:catalog.cargos)if(!cargo.freight_trailer_unavailable)result.push_back(cargo.id);}
    else if(company){
        const std::unordered_set<std::string_view> outgoing(company->outgoing.begin(),company->outgoing.end());
        for(const auto& cargo:catalog.cargos)
            if(!cargo.freight_trailer_unavailable && outgoing.count(cargo.id))result.push_back(cargo.id);
    }
    return result;
}

inline std::vector<std::string> RouteCargos(const Catalog& catalog,const Company* origin,bool owned,
                                           const TrailerCargos& filter,bool all_cargos,
                                           const std::string& city,const std::string& region,
                                           const std::string& destination,const std::function<bool(const Company&)>& eligible={},
                                           const std::string& origin_city={},const std::string& origin_region={}) {
    auto cargos=AvailableCargos(catalog,origin,owned,filter,all_cargos || !origin);
    if(owned || all_cargos || cargos.empty())return cargos;
    if(!origin){
        std::unordered_set<std::string_view> outgoing;
        for(const auto& base:catalog.companies){
            if((!origin_city.empty() && base.city!=origin_city) || !InRegion(base,origin_region) || base.id==destination)continue;
            outgoing.insert(base.outgoing.begin(),base.outgoing.end());
        }
        cargos.erase(std::remove_if(cargos.begin(),cargos.end(),[&](const auto& cargo){return !outgoing.count(cargo);}),cargos.end());
    }
    if(city.empty() && region.empty() && destination.empty())return cargos;
    std::set<std::string_view> accepted;
    for(const auto& base:catalog.companies) {
        if(&base==origin || (eligible && !eligible(base)) || (!city.empty() && base.city!=city) || !InRegion(base,region) ||
           (!destination.empty() && base.id!=destination)) continue;
        accepted.insert(base.incoming.begin(),base.incoming.end());
    }
    cargos.erase(std::remove_if(cargos.begin(),cargos.end(),[&](const auto& cargo){
        return accepted.count(cargo)==0;
    }),cargos.end());
    return cargos;
}
// Same physical body/load checks as the validated native candidate routine.
// Random-market probability, skills and trailer country lists are not inputs.
// Native country mass limits are indexed by total axle count, starting at two.
inline std::optional<float> FreightCountryLimit(const Reader& read,std::uintptr_t country,unsigned axles){
    std::uintptr_t data=0;std::uint64_t count=0;float limit=0;
    if(!country || !Read(read,country+0x2a0,count) || !count || count>64 ||
       !Read(read,country+0x298,data) || !data ||
       !Read(read,data+std::min<std::uint64_t>(axles>2?axles-2:0,count-1)*sizeof(float),limit) ||
       !std::isfinite(limit) || limit<=0.f)return {};
    return limit;
}
inline std::optional<std::vector<std::uint32_t>> FreightTrailerChoices(const Reader& read,std::uintptr_t cargo,
        std::uintptr_t from_country=0,std::uintptr_t to_country=0,float truck_mass=0.f) {
    std::uint64_t count=0;std::uintptr_t rows=0;float cargo_mass=0,cargo_volume=0;unsigned char exceptional=0;
    if(!cargo || !Read(read,cargo+0xe0,count) || count>1024 ||
       !Read(read,cargo+0xd8,rows) || (count && (!rows || rows>UINTPTR_MAX-count*16)) ||
       !Read(read,cargo+0x98,cargo_volume) || !Read(read,cargo+0x9c,cargo_mass) ||
       !Read(read,cargo+0xcc,exceptional) || !std::isfinite(cargo_volume) || !std::isfinite(cargo_mass))return {};
    cargo_volume=cargo_volume>0.f?cargo_volume:1.f;
    cargo_mass=cargo_mass>0.f?cargo_mass:1.f;
    std::vector<std::uint32_t> result;
    for(std::uint32_t i=0;i<count;++i){
        std::uintptr_t trailer=0;unsigned axles=0;float limit=0,body=0,chassis=0,volume=0;
        if(!Read(read,rows+i*16+8,trailer) || !trailer ||
           !Read(read,trailer+0x30,limit) || !Read(read,trailer+0x34,body) ||
           !Read(read,trailer+0x38,chassis) || !Read(read,trailer+0x3c,axles) ||
           !Read(read,trailer+0x40,volume) || !std::isfinite(limit) || !std::isfinite(body) ||
           !std::isfinite(chassis) || !std::isfinite(volume) || axles>64)return {};
        if(volume<cargo_volume || limit-chassis-body<cargo_mass)continue;
        if(!exceptional && truck_mass>0.f){
            const auto from=FreightCountryLimit(read,from_country,axles+2);
            const auto to=FreightCountryLimit(read,to_country,axles+2);
            const float gross=truck_mass+chassis+body+cargo_mass;
            if((from && gross>*from) || (to && gross>*to))continue;
        }
        result.push_back(i);
    }
    return result;
}
inline bool CargoFitsTrailer(const Reader& read,std::uintptr_t cargo,std::uintptr_t trailer){
    if(!cargo || cargo>UINTPTR_MAX-0xb8 || !trailer || trailer>UINTPTR_MAX-0x50)return false;
    std::uintptr_t types=0;std::uint64_t count=0,body=0;
    if(!Read(read,cargo+0xa8,types)||!Read(read,cargo+0xb0,count)||!count||count>10000||
       !types||types>UINTPTR_MAX-count*8||!Read(read,trailer+0x48,body))return false;
    bool matches=false;
    for(std::uint64_t n=0;n<count;++n){std::uint64_t type=0;if(!Read(read,types+n*8,type))return false;if(type==body)matches=true;}
    if(!matches)return false;
    float volume=0,unit_volume=0,limit=0,chassis=0,body_mass=0,unit_mass=0;
    if(!Read(read,trailer+0x40,volume)||!Read(read,cargo+0x98,unit_volume)||!Read(read,trailer+0x30,limit)||
       !Read(read,trailer+0x38,chassis)||!Read(read,trailer+0x34,body_mass)||!Read(read,cargo+0x9c,unit_mass))return false;
    return std::isfinite(volume)&&std::isfinite(unit_volume)&&std::isfinite(limit)&&std::isfinite(chassis)&&
        std::isfinite(body_mass)&&std::isfinite(unit_mass)&&volume>=unit_volume&&chassis+body_mass+unit_mass<=limit;
}
}

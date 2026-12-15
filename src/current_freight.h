#pragma once
#include "shared_jobs.h"
#include "scssdk_value.h"
#include "common/scssdk_telemetry_common_configs.h"

namespace shared_jobs {
namespace current_freight {
inline bool StripPrefix(std::string_view& value,std::string_view prefix) {
    if(value.substr(0,prefix.size())!=prefix) return false;
    value.remove_prefix(prefix.size());
    return true;
}

inline bool UnitToken(std::string_view value) {
    return !value.empty() && value.size()<=13 &&
        value.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyz_")==std::string_view::npos;
}

inline std::string DepotId(std::string_view company,std::string_view city) {
    StripPrefix(city,"city.");
    if(!StripPrefix(company,"company.volatile.")) StripPrefix(company,"company.");
    const auto separator=company.find('.');
    if(separator!=std::string_view::npos) {
        if(company.substr(separator+1)!=city) return {};
        company=company.substr(0,separator);
    }
    if(!UnitToken(company) || !UnitToken(city)) return {};
    return "company.volatile."+std::string(company)+"."+std::string(city);
}
}

inline CurrentJob ReadCurrentFreight(const scs_named_value_t* attributes,bool american) {
    if(!attributes || !attributes->name) return {};
    std::string_view market,origin_company,origin_city,destination_company,destination_city,cargo;
    bool special=false;
    for(auto field=attributes; field->name; ++field) {
        const std::string_view name=field->name;
        if(name==SCS_TELEMETRY_CONFIG_ATTRIBUTE_special_job && field->value.type==SCS_VALUE_TYPE_bool)
            special=field->value.value_bool.value!=0;
        if(field->value.type!=SCS_VALUE_TYPE_string || !field->value.value_string.value) continue;
        const std::string_view value=field->value.value_string.value;
        if(name==SCS_TELEMETRY_CONFIG_ATTRIBUTE_job_market) market=value;
        else if(name==SCS_TELEMETRY_CONFIG_ATTRIBUTE_source_company_id) origin_company=value;
        else if(name==SCS_TELEMETRY_CONFIG_ATTRIBUTE_source_city_id) origin_city=value;
        else if(name==SCS_TELEMETRY_CONFIG_ATTRIBUTE_destination_company_id) destination_company=value;
        else if(name==SCS_TELEMETRY_CONFIG_ATTRIBUTE_destination_city_id) destination_city=value;
        else if(name==SCS_TELEMETRY_CONFIG_ATTRIBUTE_cargo_id) cargo=value;
    }
    const bool shareable_market=market=="freight_market" || market=="cargo_market" || market=="quick_job";
    if(special || (!market.empty() && !shareable_market))
        return {CurrentStatus::Unsupported,{}};
    using namespace current_freight;
    StripPrefix(cargo,"cargo.");
    auto origin=DepotId(origin_company,origin_city);
    auto destination=DepotId(destination_company,destination_city);
    if(market.empty() || !UnitToken(cargo) || origin.empty() || destination.empty() || origin==destination)
        return {CurrentStatus::Incomplete,{}};

    // The active job may have been created with all cargos enabled. Preserve
    // its route even when the depots' normal assortments would rule it out.
    return {CurrentStatus::Shareable,{american,std::move(origin),std::move(destination),
                                   "cargo."+std::string(cargo),true,false}};
}
}

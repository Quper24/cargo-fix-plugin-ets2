#include "current_freight.h"
#include <cstdlib>
#include <cstdio>

#define Check(ok) do { if(!(ok)) { std::fprintf(stderr,"Current freight check failed at line %d\n",__LINE__);return 1; } }while(0)

scs_named_value_t StringField(const char* name,const char* value) {
    scs_named_value_t field{};
    field.name=name;
    field.index=SCS_U32_NIL;
    field.value.type=SCS_VALUE_TYPE_string;
    field.value.value_string.value=value;
    return field;
}

int main() {
    using namespace shared_jobs;
    scs_named_value_t fields[]={
        StringField(SCS_TELEMETRY_CONFIG_ATTRIBUTE_job_market,"freight_market"),
        StringField(SCS_TELEMETRY_CONFIG_ATTRIBUTE_source_company_id,"m0d_depot"),
        StringField(SCS_TELEMETRY_CONFIG_ATTRIBUTE_source_city_id,"berlin"),
        StringField(SCS_TELEMETRY_CONFIG_ATTRIBUTE_destination_company_id,"company.volatile.posped.prague"),
        StringField(SCS_TELEMETRY_CONFIG_ATTRIBUTE_destination_city_id,"city.prague"),
        StringField(SCS_TELEMETRY_CONFIG_ATTRIBUTE_cargo_id,"apples"),
        {},
        {}
    };
    auto active=ReadCurrentFreight(fields,false);
    Check(active.status==CurrentStatus::Shareable && !active.job.american);
    Check(active.job.origin=="company.volatile.m0d_depot.berlin");
    Check(active.job.destination=="company.volatile.posped.prague");
    Check(active.job.cargo=="cargo.apples" && active.job.all_cargos && !active.job.delivery_time_x4);

    fields[5].value.value_string.value="cargo.apples";
    active=ReadCurrentFreight(fields,true);
    Check(active.status==CurrentStatus::Shareable && active.job.american && active.job.cargo=="cargo.apples");
    fields[0].value.value_string.value="cargo_market";
    for(bool american:{false,true}) {
        const auto owned=ReadCurrentFreight(fields,american);
        Check(owned.status==CurrentStatus::Shareable && owned.job.american==american);
        Check(owned.job.origin==active.job.origin && owned.job.destination==active.job.destination);
        Check(owned.job.cargo==active.job.cargo && owned.job.all_cargos);
    }
    fields[0].value.value_string.value="quick_job";
    for(bool american:{false,true}) {
        const auto agency=ReadCurrentFreight(fields,american);
        Check(agency.status==CurrentStatus::Shareable && agency.job.american==american);
        Check(agency.job.origin==active.job.origin && agency.job.destination==active.job.destination);
        Check(agency.job.cargo==active.job.cargo && agency.job.all_cargos);
    }
    fields[1].value.value_string.value=nullptr;
    Check(ReadCurrentFreight(fields,false).status==CurrentStatus::Incomplete);
    fields[1].value.value_string.value="m0d_depot";

    for(auto market:{"external_contracts","external_market"}) {
        fields[0].value.value_string.value=market;
        Check(ReadCurrentFreight(fields,false).status==CurrentStatus::Unsupported);
    }

    fields[0].value.value_string.value="cargo_market";
    fields[0].value.value_string.value="quick_job";
    fields[6].name=SCS_TELEMETRY_CONFIG_ATTRIBUTE_special_job;
    fields[6].value.type=SCS_VALUE_TYPE_bool;
    fields[6].value.value_bool.value=1;
    Check(ReadCurrentFreight(fields,false).status==CurrentStatus::Unsupported);
    fields[6].value.value_bool.value=0;
    fields[4].value.value_string.value="berlin";
    Check(ReadCurrentFreight(fields,false).status==CurrentStatus::Incomplete);
    fields[4].value.value_string.value="prague";
    fields[5].value.value_string.value=nullptr;
    Check(ReadCurrentFreight(fields,false).status==CurrentStatus::Incomplete);
    Check(ReadCurrentFreight(fields+7,false).status==CurrentStatus::None);
}

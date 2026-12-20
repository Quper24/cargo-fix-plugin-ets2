#pragma once
#include "custom_jobs.h"
#include "brand_palette.h"
#include "ui_controls.h"
#include "search_combo.h"
#include "shared_jobs_ui.h"
#include <imgui.h>
#include <array>
#include <set>
#include <tuple>

namespace custom_jobs {
// UI owns strings only; native pointers never cross the render/game boundary.
inline void DrawCatalog(float scale, bool russian, const std::function<void()>& scan,const std::function<void()>& create) {
    const auto state = Snapshot();
    auto tr = [&](const char* en, const char* ru) { return localization::Text(en,ru,russian); };
    auto& history=shared_jobs::ui::state;
    ImGui::SetWindowFontScale(scale*.5f);
    if(history.history_open){
        if(ImGui::Button(tr("Back to creation","К созданию заказа"),{0,40*scale}))history.history_open=false;
        if(!state->scanned && state->supported){
            ImGui::SameLine();
            if(ImGui::Button(tr("Read loaded session","Считать загруженную сессию"),{0,40*scale}))scan();
        }
        ImGui::TextDisabled(tr("Saved locally: %d / 50","Сохранено на этом ПК: %d из 50"),int(history.history.size()));
        const auto repeat=tr("Repeat","Повторить");
        const auto flags=ImGuiTableFlags_RowBg|ImGuiTableFlags_BordersInner|ImGuiTableFlags_SizingStretchProp;
        if(ImGui::BeginTable("##order_history",5,flags)){
            ImGui::TableSetupColumn(tr("Date","Дата"),ImGuiTableColumnFlags_WidthFixed,112*scale);
            ImGui::TableSetupColumn(tr("Route","Маршрут"),ImGuiTableColumnFlags_WidthStretch,2.f);
            ImGui::TableSetupColumn(tr("Cargo","Груз"),ImGuiTableColumnFlags_WidthStretch,1.f);
            ImGui::TableSetupColumn(tr("Distance:","Расстояние:"),ImGuiTableColumnFlags_WidthFixed,
                std::max(70*scale,ImGui::CalcTextSize(tr("Distance:","Расстояние:")).x));
            ImGui::TableSetupColumn("##action",ImGuiTableColumnFlags_WidthFixed,ImGui::CalcTextSize(repeat).x+2*ImGui::GetStyle().FramePadding.x);
            ImGui::TableHeadersRow();
            int index=0;
            for(const auto& row:history.history){
                ImGui::PushID(index++);
                ImGui::TableNextRow();
                ImGui::TableNextColumn();ImGui::TextWrapped("%s",row.date.c_str());ImGui::TextDisabled("%s",row.game.c_str());
                ImGui::TableNextColumn();ImGui::TextWrapped("%s",row.route.c_str());
                ImGui::TableNextColumn();ImGui::TextWrapped("%s",row.cargo.c_str());
                ImGui::TableNextColumn();
                if(row.km){
                    const bool american=row.game=="ATS";
                    ImGui::TextWrapped("%s%u %s",row.km<0?"~":"",DisplayDistanceRounded(std::abs(row.km),american),
                        shared_jobs::ui::DistanceUnit(american,russian));
                }
                ImGui::TableNextColumn();
                const char* reason=nullptr;
                if(!row.request)reason=tr("This history entry has no saved route identifiers.","В старой записи нет данных для повтора заказа.");
                else if(row.game!=(state->american?"ATS":"ETS2"))reason=tr("This job is for the other game.","Этот заказ для другой игры.");
                else if(!state->creation_supported)reason=tr("Native job creation is unavailable for this game code.","Создание заказа недоступно для этого кода игры.");
                else if(!state->scanned)reason=tr("Read loaded session","Считать загруженную сессию");
                else if(row.request->delivery_time_x4 && !state->delivery_time_supported)
                    reason=tr("Extended delivery time is unavailable in this build.","Эта сборка игры не поддерживает увеличение срока доставки.");
                else if(!ValidSelection(state->catalog,*row.request))
                    reason=tr("Job unavailable. A city, depot or cargo is missing.","Заказ недоступен. Отсутствует город, база или груз.");
                else if(row.request->market==Market::OwnedTrailer &&
                        (!state->owned_trailer_attached || !state->trailer_cargos.Allows(row.request->cargo)))
                    reason=tr("This cargo does not fit the attached trailer.","Этот груз не подходит для подключённого прицепа.");
                ImGui::BeginDisabled(reason!=nullptr);
                if(ImGui::Button(repeat)){
                    auto request=*row.request;
                    request.session=state->session;
                    if(QueueCreation(request)){
                        history.history_open=false;
                        create();
                    }
                }
                ImGui::EndDisabled();
                if(reason)controls::Hint(reason);
                else if(row.request->market==Market::Freight)
                    controls::Hint(tr("One existing offer may be replaced automatically.","Одно существующее предложение может быть заменено автоматически."));
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        return;
    }
    static std::uint64_t session = UINT64_MAX;
    static std::string origin_city, origin_id, cargo_id, destination_city, destination_id;
    static std::string origin_region,destination_region;
    static std::mt19937 random{std::random_device{}()};
    static int market = 0;
    static bool delivery_time_x4=false;
    static bool all_cargos=false;
    static bool filter=false,skill_filter=false;
    static char low[6]{},high[6]{};
    struct RangeCache {
        std::shared_ptr<const DepotDistances> distances;
        std::string region,cargo;
        unsigned low=0,high=0,skill_maximum_km=0,count=0;
        bool filtered=false;
        std::unordered_map<std::string,std::pair<unsigned,unsigned>> cities;
    };
    static RangeCache cache;
    static std::string request_error;
    if (session != state->session) {
        session = state->session;
        cache={};filter=skill_filter=false;low[0]=high[0]=0;
        origin_city.clear(); origin_id.clear(); cargo_id.clear(); destination_city.clear(); destination_id.clear();
        origin_region.clear();destination_region.clear();
        delivery_time_x4=false;all_cargos=false;request_error.clear();
    }
    ImGui::SetWindowFontScale(scale * .5f);
    const auto read=tr("Read loaded session","Считать загруженную сессию");
    if(state->scanned?ImGui::Button(read,{300*scale,40*scale}):controls::PrimaryButton(read,{300*scale,40*scale}))scan();
    ImGui::SameLine();
    if(shared_jobs::Enabled())shared_jobs::ui::DrawCurrentJob(scale,russian);
    else ImGui::TextDisabled("%s", tr("Data from your game", "Данные из вашей игры"));
    if(ImGui::GetContentRegionAvail().x>0 && ImGui::GetItemRectMax().x+195*scale<ImGui::GetWindowPos().x+ImGui::GetWindowWidth())ImGui::SameLine();
    if(ImGui::Button(tr("Order history","История заказов"),{0,40*scale})){
        history.history_open=true;
        history.history=shared_jobs::OrderHistory();
    }
    if(shared_jobs::Enabled()){
        shared_jobs::ui::DrawSharePickupOption(russian);
        shared_jobs::ui::DrawPublicationResult(russian,shared_jobs::ui::State::Publication::Current);
    }
    ImGui::Spacing();
    if (!state->supported) {
        ImGui::TextWrapped("%s", tr("Session catalog is unavailable for this game build.",
                                  "Для этой сборки игры чтение каталога пока недоступно."));
        const char* reason = tr("The catalog code or data references differ. See game.log.txt.",
                               "Код чтения или связи данных отличаются. Подробности в game.log.txt.");
        ImGui::TextWrapped("%s",reason);
        return;
    }
    if (!state->error.empty()) {
        ImGui::TextWrapped("%s", tr("Could not read the session catalog. See game.log.txt.",
                                  "Не удалось прочитать каталог сессии. Подробности в game.log.txt."));
        ImGui::TextWrapped("%s",tr("Click Read loaded session to retry. If it fails again, share game.log.txt with the developer.",
            "Нажмите «Считать загруженную сессию», чтобы повторить. Если ошибка повторится, передайте game.log.txt разработчику."));
        return;
    }
    if (!state->scanned) {
        ImGui::TextWrapped("%s",tr("The window is temporarily hidden while reading. It reopens automatically when the data is ready.",
            "Во время чтения окно временно скроется и откроется автоматически, когда данные будут готовы."));
        ImGui::TextWrapped("%s", tr("Load your profile, then read the session. Lists include its map and cargo mods.",
                                  "Загрузите профиль и считайте сессию. Списки учитывают её карты и моды грузов."));
        return;
    }
    const auto& catalog = state->catalog;
    ImGui::Text(tr("Data ready. Companies: %llu   Cargos: %llu", "Данные загружены. Баз: %llu   Грузов: %llu"),
                static_cast<unsigned long long>(catalog.companies.size()),
                static_cast<unsigned long long>(catalog.cargos.size()));
    if(catalog.skipped){
        ImGui::SameLine();ImGui::TextDisabled("%s",tr("Some entries unavailable","Есть пропущенные записи"));
        if(ImGui::IsItemHovered())ImGui::SetTooltip(tr("Unreadable entries skipped: %llu","Пропущено нечитаемых записей: %llu"),static_cast<unsigned long long>(catalog.skipped));
    }
    if(!state->names_supported)ImGui::TextDisabled("%s",tr("Display names unavailable; identifiers shown.","Названия пока недоступны; показаны идентификаторы."));
    else if(catalog.label_fallbacks)ImGui::TextDisabled("%s",tr("Some missing names use identifiers.","Для части ненайденных названий показаны идентификаторы."));
    if(!state->owned_trailer_attached && market==1)market=0;
    ImGui::RadioButton(tr("Freight market", "Грузоперевозки"), &market, 0); ImGui::SameLine();
    ImGui::BeginDisabled(!state->owned_trailer_attached);
    if(ImGui::RadioButton(tr("Owned trailer", "Собственный прицеп"), &market, 1))RefreshTrailerCargos();
    if(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && !state->owned_trailer_attached)
        ImGui::SetTooltip("%s",tr("Attach your own trailer to use this market.","Прицепите собственный прицеп, чтобы пользоваться этим рынком."));
    ImGui::EndDisabled();
    if(market==0){ImGui::SameLine(0,16*scale);ImGui::Checkbox(tr("Show all cargo","Показывать все грузы"),&all_cargos);
        if(ImGui::IsItemHovered()){
            ImGui::BeginTooltip();ImGui::PushTextWrapPos(460*scale);
            ImGui::TextUnformatted(tr("Any loaded cargo can depart from any freight company and be received by any freight company in the selected city, regardless of their usual assortments. The game supplies a suitable trailer.","Любой загруженный груз можно отправить с любой грузовой базы и принять на любой грузовой базе выбранного города независимо от ассортимента компаний. Подходящий прицеп подбирает игра."));
            ImGui::PopTextWrapPos();ImGui::EndTooltip();
        }}
    if(market==1){
        const auto status=state->trailer_cargos.status;
        if(status==TrailerCargoStatus::Ready)
            ImGui::TextWrapped("%s",tr("Cargo is filtered for your trailer. The list is shared by all origin companies.","Грузы отфильтрованы по вашему прицепу. Список общий для всех баз отправления."));
        else if(status==TrailerCargoStatus::NoTrailer)
            ImGui::TextWrapped("%s",tr("Select an owned trailer in the game to see its cargo.","Выберите собственный прицеп в игре, чтобы увидеть подходящие грузы."));
        else
            ImGui::TextWrapped("%s",tr("Trailer cargo list unavailable. Read the loaded session again.","Не удалось получить грузы для прицепа. Считайте загруженную сессию заново."));
    }
    static std::map<std::string,std::string> cargo_names;
    static std::uint64_t label_session=UINT64_MAX;
    static auto label_language=interface_language::Choice::Auto;
    static bool label_russian=false;
    const auto language=localization::active.load();
    if(label_session!=state->session || label_language!=language || label_russian!=russian ||
       cargo_names.size()!=catalog.cargos.size()){
        cargo_names=cargo_info::CargoLabels(catalog.cargos,russian);
        label_session=state->session;
        label_language=language;
        label_russian=russian;
    }
    auto cargo_label=[&](const std::string& id) -> const std::string& {
        const auto found=cargo_names.find(id);return found==cargo_names.end()?id:found->second;
    };
    auto find_company = [&](const std::string& id) -> const Company* {
        for (const auto& company : catalog.companies) if (company.id == id) return &company;
        return nullptr;
    };
    if(!find_company(origin_id))origin_id.clear();
    const auto selected_cargo=std::find_if(catalog.cargos.begin(),catalog.cargos.end(),[&](const Cargo& cargo){return cargo.id==cargo_id;});
    if(selected_cargo==catalog.cargos.end() || (market==1?!state->trailer_cargos.Allows(cargo_id):selected_cargo->freight_trailer_unavailable))cargo_id.clear();
    auto& planner=shared_jobs::ui::state;
    if(planner.picking_route && !planner.suggested_city.empty()) {
        origin_city=std::exchange(planner.suggested_city,{});
        origin_region.clear();
        origin_id.clear();
        destination_city.clear();
        destination_region.clear();
        destination_id.clear();
        cargo_id.clear();
    }
    std::shared_ptr<const DepotDistances> distances;
    DistanceBounds bounds;
    bounds.american=state->american;
    const auto unit=shared_jobs::ui::DistanceUnit(state->american,russian);
    bool filtering=false;
    auto kmFor=[&](const Company& company)->unsigned{
        const auto i=static_cast<std::size_t>(&company-catalog.companies.data());
        return distances && i<distances->size()?(*distances)[i]:0;
    };
    auto receiver_allowed=[&](const Company& company){
        return company.id!=origin_id && (!filtering || bounds.Allows(kmFor(company)));
    };
    const auto filter_cargo=market==0 && !all_cargos?cargo_id:std::string{};
    static std::uint64_t depot_filter_session=UINT64_MAX;
    static std::string depot_filter_cargo;
    static std::vector<bool> sends,accepts;
    if(!filter_cargo.empty() && (depot_filter_session!=state->session || depot_filter_cargo!=filter_cargo || sends.size()!=catalog.companies.size())){
        sends.clear();accepts.clear();
        for(const auto& company:catalog.companies){
            sends.push_back(std::find(company.outgoing.begin(),company.outgoing.end(),filter_cargo)!=company.outgoing.end());
            accepts.push_back(Accepts(company,filter_cargo));
        }
        depot_filter_session=state->session;depot_filter_cargo=filter_cargo;
    }
    auto source_matches=[&](const Company& company){
        return filter_cargo.empty() || sends[&company-catalog.companies.data()];
    };
    auto receiver_matches=[&](const Company& company){
        return receiver_allowed(company) && (filter_cargo.empty() || accepts[&company-catalog.companies.data()]);
    };
    auto random_combo=[&](const char* id,std::string& selected,const std::vector<controls::Choice>& choices){
        ImGui::PushID(id);
        const float size=ImGui::GetFrameHeight(),spacing=ImGui::GetStyle().ItemSpacing.x;
        ImGui::SetNextItemWidth(std::max(1.f,ImGui::GetContentRegionAvail().x-size-spacing));
        bool changed=controls::SearchCombo("choice",selected,choices,russian,ContainsName,std::strcmp(id,"cargo")==0 || std::strcmp(id,"destination")==0);
        const auto choice_count=choices.size()-(!choices.empty() && choices.back().id.empty());
        ImGui::SameLine(0,spacing);ImGui::BeginDisabled(choice_count==0);
        if(ImGui::Button("##random",{size,size})){
            std::uniform_int_distribution<std::size_t> pick(0,choice_count-1);
            const auto& id=choices[pick(random)].id;
            changed=selected!=id || changed;
            selected=id;
        }
        const auto p=ImGui::GetItemRectMin();auto* draw=ImGui::GetWindowDrawList();
        const ImU32 color=ImGui::GetColorU32(ImGuiCol_Text);
        draw->AddRect({p.x+size*.22f,p.y+size*.22f},{p.x+size*.78f,p.y+size*.78f},color,size*.08f);
        for(const auto dot:std::array<ImVec2,5>{{{.35f,.35f},{.65f,.35f},{.5f,.5f},{.35f,.65f},{.65f,.65f}}})
            draw->AddCircleFilled({p.x+size*dot.x,p.y+size*dot.y},size*.045f,color);
        if(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))ImGui::SetTooltip("%s",tr("Random choice from this list","Случайный выбор из этого списка"));
        ImGui::EndDisabled();ImGui::PopID();return changed;
    };
    auto region_select=[&](const char* id,std::string& selected,bool destination){
        std::map<std::string,const Company*> regions;
        for(const auto& company:catalog.companies)if(destination?receiver_matches(company):source_matches(company)){
            const auto key=company.region.empty()?"#unknown":company.region;
            auto [entry,inserted]=regions.emplace(key,&company);
            if(!inserted && entry->second->region_name.empty() && !company.region_name.empty()) entry->second=&company;
        }
        std::vector<controls::Choice> choices;
        for(const auto& [id,company]:regions)choices.push_back({id,company->region.empty()?tr("Unknown","Не определено"):
            controls::RenderableName(company->region_name,company->region)});
        std::sort(choices.begin(),choices.end(),[](const auto& a,const auto& b){return a.name<b.name;});
        if(!selected.empty() && !regions.count(selected))selected.clear();
        choices.insert(choices.begin(),{"",tr("All","Все")});
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(state->american?tr("State / province","Штат / провинция"):tr("Country","Страна"));
        ImGui::SetNextItemWidth(-FLT_MIN);
        return controls::SearchCombo(id,selected,choices,russian,ContainsName);
    };
    auto city_select = [&](const char* label, std::string& selected, bool destination) {
        if(destination && distances && (cache.distances!=distances || cache.region!=destination_region ||
           cache.cargo!=filter_cargo || cache.low!=bounds.minimum || cache.high!=bounds.maximum || cache.skill_maximum_km!=bounds.skill_maximum_km || cache.filtered!=filtering)){
            cache={distances,destination_region,filter_cargo,bounds.minimum,bounds.maximum,bounds.skill_maximum_km,0,filtering,{}};
            for(const auto& base:catalog.companies){
                if(!receiver_matches(base) || !InRegion(base,destination_region))continue;
                ++cache.count;
                auto& range=cache.cities[base.city];
                const auto km=kmFor(base);
                if(km && (!range.first || km<range.first))range.first=km;
                range.second=std::max(range.second,km);
            }
        }
        std::map<std::string,const Company*> cities;
        for (const auto& company : catalog.companies)
            if (InRegion(company,destination?destination_region:origin_region) && (destination?receiver_matches(company):source_matches(company))) {
                auto [entry,inserted]=cities.emplace(company.city,&company);
                if(!inserted && entry->second->country_code.empty() && !company.country_code.empty()) entry->second=&company;
            }
        ImGui::AlignTextToFramePadding();ImGui::TextUnformatted(label);ImGui::PushID(label);
        std::vector<controls::Choice> choices;
        for(const auto& [id,company]:cities) {
            std::string name=controls::RenderableName(company->city_name,id);
            if(!company->country_code.empty()) name+=" ("+company->country_code+")";
            if(destination && distances){
                const auto it=cache.cities.find(id);
                if(it!=cache.cities.end() && it->second.first){
                    const auto [nearKm,farKm]=it->second;
                    name+=" — "+std::to_string(DisplayDistanceRounded(nearKm,state->american));
                    if(DisplayDistanceRounded(farKm,state->american)!=DisplayDistanceRounded(nearKm,state->american))
                        name+="–"+std::to_string(DisplayDistanceRounded(farKm,state->american));
                    name+=" ";name+=unit;
                }
            }
            choices.push_back({id,std::move(name)});
        }
        std::sort(choices.begin(),choices.end(),[](const auto& a,const auto& b){return a.name==b.name?a.id<b.id:a.name<b.name;});
        if(!selected.empty() && !cities.count(selected)){selected.clear();(destination?destination_id:origin_id).clear();}
        const bool changed=random_combo(destination?"destination":"city",selected,choices);
        ImGui::PopID();return changed;
    };
    auto base_select = [&](const char* label,const std::string& city,const std::string& region,
                          std::string& selected,bool destination) {
        ImGui::AlignTextToFramePadding();ImGui::TextUnformatted(label);ImGui::PushID(label);
        std::vector<controls::Choice> choices;
        for(const auto& base:catalog.companies)
            if(base.city==city && InRegion(base,region) && (destination?receiver_matches(base):source_matches(base)))
                choices.push_back({base.id,destination && kmFor(base)?
                    base.name+" — "+std::to_string(DisplayDistanceRounded(kmFor(base),state->american))+" "+unit:base.name});
        std::sort(choices.begin(),choices.end(),[](const auto& a,const auto& b){return a.name==b.name?a.id<b.id:a.name<b.name;});
        if(destination && !choices.empty())
            choices.push_back({"",tr("Any receiving company","Любая база назначения")});
        if(!selected.empty() && std::none_of(choices.begin(),choices.end(),
            [&](const auto& c){return c.id==selected;}))selected.clear();
        random_combo(destination?"destination":"company",selected,choices);
        ImGui::PopID();
    };
    if(ImGui::BeginTable("origin-fields",3,ImGuiTableFlags_SizingStretchSame)){
        ImGui::TableNextColumn();
        if(region_select("origin-region",origin_region,false)){
            origin_city.clear();origin_id.clear();
        }
        ImGui::TableNextColumn();
        if(city_select(tr("Origin city","Город отправления"),origin_city,false))origin_id.clear();
        ImGui::TableNextColumn();
        base_select(tr("Origin company","База отправления"),origin_city,origin_region,origin_id,false);
        ImGui::EndTable();
    }
    const auto* origin=find_company(origin_id);
    if(origin && state->creation_supported){
        distances=DistancesFrom(state->session,*origin);
        ImGui::Checkbox(tr("Distance filter","Фильтр по расстоянию"),&filter);
        if(filter){
            auto field=[&](const char* label,const char* id,char* value){
                ImGui::SameLine();ImGui::TextUnformatted(label);ImGui::SameLine();
                ImGui::SetNextItemWidth(72*scale);
                ImGui::InputText(id,value,6,ImGuiInputTextFlags_CallbackCharFilter,
                    [](ImGuiInputTextCallbackData* d){return d->EventChar>='0' && d->EventChar<='9'?0:1;});
            };
            field(state->american?tr("Min mi","От, ми"):tr("Min km","От, км"),"##min-km",low);
            field(state->american?tr("Max mi","До, ми"):tr("Max km","До, км"),"##max-km",high);
            ImGui::SameLine();
            if(ImGui::Button(tr("Reset##distance","Сбросить##distance"))){
                low[0]=high[0]=0;filter=skill_filter=false;
            }
            const auto& skill=state->distance_skill;
            ImGui::BeginDisabled(!skill.count);
            ImGui::Checkbox(tr("Use my Long Distance limit","Учитывать мой навык дальних перевозок"),&skill_filter);
            ImGui::EndDisabled();
            if(!skill.count)controls::Hint(tr("Distance limit unavailable.","Лимит навыка недоступен."));
            bounds.minimum=std::atoi(low);
            bounds.maximum=high[0]?static_cast<unsigned>(std::atoi(high)):65535u;
            if(skill_filter && skill.rank<skill.count && skill.km[skill.rank]<65536.f){
                const auto limit=static_cast<unsigned>(skill.km[skill.rank]);
                bounds.skill_maximum_km=limit;
                ImGui::SameLine();ImGui::TextDisabled("(%u %s)",DisplayDistanceRounded(limit,state->american),unit);
            }
            filtering=filter && bool(distances);
        }
        if(!distances)ImGui::TextDisabled("%s",tr("Reading distances…","Читаем расстояния…"));
    }
    if(filter && origin && state->creation_supported && !distances)return;
    if(destination_id==origin_id)destination_id.clear();
    if(ImGui::BeginTable("destination-fields",3,ImGuiTableFlags_SizingStretchSame)){
        ImGui::TableNextColumn();
        if(region_select("destination-region",destination_region,true)){destination_city.clear();destination_id.clear();}
        ImGui::TableNextColumn();
        if(city_select(tr("Destination city","Город назначения"),destination_city,true))destination_id.clear();
        ImGui::TableNextColumn();
        base_select(tr("Destination company","База назначения"),destination_city,destination_region,destination_id,true);
        ImGui::EndTable();
    }
    if(filtering){
        if(bounds.minimum>bounds.maximum || !cache.count)
            ImGui::TextColored(shared_jobs::ui::ConvoyColor(shared_jobs::ui::ConvoyTone::Warning),"%s",
                tr("No matching depots. Check the range.","Нет подходящих баз. Проверьте диапазон."));
        else ImGui::TextDisabled(tr("Cities: %u · Depots: %u","Городов: %u · Баз: %u"),unsigned(cache.cities.size()),cache.count);
    }
    // The union of depot cargo lists is computed only when route constraints change.
    auto cargo_key=std::make_tuple(state->session,market,all_cargos,origin_id,origin_city,origin_region,
        destination_id,destination_city,destination_region,filtering,bounds.minimum,bounds.maximum,bounds.skill_maximum_km,distances);
    static std::optional<decltype(cargo_key)> previous_cargo_key;
    static std::vector<std::string> available;
    if(market==1 || !previous_cargo_key || *previous_cargo_key!=cargo_key){
        available=RouteCargos(catalog,origin,market==1,state->trailer_cargos,all_cargos,
            destination_city,destination_region,destination_id,receiver_allowed,origin_city,origin_region);
        previous_cargo_key.emplace(std::move(cargo_key));
    }
    if(std::find(available.begin(),available.end(),cargo_id)==available.end())cargo_id.clear();
    ImGui::TextUnformatted(tr("Cargo","Груз"));
    std::vector<controls::Choice> cargo_choices;
    for(const auto& id:available)cargo_choices.push_back({id,cargo_label(id)});
    std::sort(cargo_choices.begin(),cargo_choices.end(),[](const auto& a,const auto& b){return a.name==b.name?a.id<b.id:a.name<b.name;});
    if(!cargo_id.empty())cargo_choices.push_back({"",tr("All","Все")});
    random_combo("cargo",cargo_id,cargo_choices);
    if(!cargo_id.empty()){
        const auto selected=std::find_if(catalog.cargos.begin(),catalog.cargos.end(),
            [&](const auto& cargo){return cargo.id==cargo_id;});
        if(selected!=catalog.cargos.end())shared_jobs::ui::CargoInfo(*selected,*state,russian);
    }
    if(market==0 && !all_cargos && origin && !destination_city.empty() && available.empty())
        controls::Hint(tr("No cargo for this route. Choose another depot or city.","Для этого маршрута нет грузов. Выберите другую базу или город."));
    std::string resolved_destination=destination_id;
    if(resolved_destination.empty() && !destination_city.empty() && !cargo_id.empty()) {
        for(const auto& base:catalog.companies)
            if(base.city==destination_city && InRegion(base,destination_region) && receiver_allowed(base) &&
               (market==1 || all_cargos || Accepts(base,cargo_id))) {
                resolved_destination=base.id;
                break;
            }
    }
    if(destination_id.empty() && !resolved_destination.empty()) {
        const auto* receiver=find_company(resolved_destination);
        if(receiver)ImGui::TextDisabled("%s %s",tr("Automatically selected depot:","База выбрана автоматически:"),receiver->name.c_str());
    }
    if(state->creation_supported && origin && !resolved_destination.empty()){
        shared_jobs::ui::RouteSkillInfo(*state,origin_id,resolved_destination,russian);
    }
    ImGui::BeginDisabled(!state->delivery_time_supported);
    ImGui::Checkbox(tr("Delivery time x4","Время на доставку ×4"),&delivery_time_x4);
    if(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))ImGui::SetTooltip("%s",state->delivery_time_supported?
        tr("Applies to this created job, with a supplied or your own trailer. Offer availability remains 48 hours.","Применяется к создаваемому заказу с игровым или своим прицепом. Доступность заказа на рынке остаётся 48 часов."):
        tr("Extended delivery time is unavailable for this game code.","Увеличение срока доставки недоступно для этого кода игры."));
    ImGui::EndDisabled();
    if(market==1)ImGui::TextWrapped("%s",tr("Accept the created offer from the cargo market for your trailer.","Готовое предложение примите на бирже грузов для своего прицепа."));
    else if(all_cargos)ImGui::TextWrapped("%s",tr("Only cargo with a Freight Market trailer is shown.","В списке только грузы с подходящим прицепом рынка грузоперевозок."));
    else ImGui::TextWrapped("%s",tr("Accept the created job from its market. One freight offer may be replaced automatically.","Готовый заказ примите на соответствующем рынке. Одно предложение грузоперевозок может быть заменено автоматически."));
    JobRequest request{state->session,market==1?Market::OwnedTrailer:Market::Freight,origin_id,cargo_id,resolved_destination,true};
    request.delivery_time_x4=state->delivery_time_supported&&delivery_time_x4;
    request.all_cargos=market==0&&all_cargos;
    const bool can_create=state->creation_supported && ValidSelection(catalog,request);
    const char* blocked=nullptr;
    if(!state->creation_supported)blocked=tr("Native job creation is unavailable for this game code.","Создание заказа недоступно для этого кода игры.");
    else if(!origin)blocked=tr("Choose the city and depot you will drive from.","Выберите город и базу отправления.");
    else if(destination_city.empty())blocked=tr("Choose the destination city.","Выберите город назначения.");
    else if(!can_create && available.empty() && market==1 && state->trailer_cargos.status==TrailerCargoStatus::NoTrailer)
        blocked=tr("Attach your trailer.","Подцепите свой прицеп.");
    else if(!can_create && available.empty())blocked=tr("No cargo for this route. Choose another depot or city.","Для этого маршрута нет грузов. Выберите другую базу или город.");
    else if(cargo_id.empty())blocked=tr("Choose a cargo for this route.","Выберите груз для этого маршрута.");
    else if(!can_create)blocked=tr("Choose a different destination depot.","Выберите другую базу назначения.");
    if(blocked){
        ImGui::PushStyleColor(ImGuiCol_Text,shared_jobs::ui::ConvoyColor(shared_jobs::ui::ConvoyTone::Warning));
        ImGui::TextWrapped("%s",blocked);
        ImGui::PopStyleColor();
    }
    const auto actionHint=[&]{
        if(blocked)controls::Hint(blocked);
        else if(shared_jobs::Busy())controls::Hint(tr("Contacting service…","Запрос к сервису…"));
    };
    ImGui::BeginDisabled(!can_create);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{12*scale,9*scale});
    ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign,{.5f,.5f});
    if(can_create){
        const ImVec4 color(brand_palette::Red/255.f,brand_palette::Green/255.f,brand_palette::Blue/255.f,1);
        ImGui::PushStyleColor(ImGuiCol_Button,color);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,ImVec4(std::min(1.f,color.x*1.08f),std::min(1.f,color.y*1.08f),std::min(1.f,color.z*1.08f),1));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,ImVec4(color.x*.85f,color.y*.85f,color.z*.85f,1));
        ImGui::PushStyleColor(ImGuiCol_Text,ImVec4(0,0,0,1));
    }
    {controls::PrimaryFont weight;
    if(ImGui::Button(tr("Create job", "Создать заказ"),{180*scale,36*scale})){
        if(QueueCreation(request)){request_error.clear();create();}
        else request_error=tr("Request not queued. Read the session and try again.","Запрос не поставлен в очередь. Считайте сессию и повторите действие.");
    }
    }
    if(can_create)ImGui::PopStyleColor(4);
    ImGui::EndDisabled();
    if(blocked)controls::Hint(blocked);
    const bool show_share=shared_jobs::Enabled() && request.market==Market::Freight;
    if(show_share){
        ImGui::SameLine();
        controls::PrimaryFont weight;
        shared_jobs::ui::DrawPublishButton(request,state->american,can_create,russian,36*scale);
        actionHint();
    }
    ImGui::PopStyleVar(2);
    if(shared_jobs::Enabled()){
        ImGui::SameLine();
        if(shared_jobs::ui::ActionButton(tr("Add to convoy","В конвой"),scale,0,can_create && !shared_jobs::Busy()))
            shared_jobs::ui::UseRouteForConvoy(request,state->american);
        actionHint();
    }
    if(market==1 && origin && available.empty() && state->trailer_cargos.status==TrailerCargoStatus::Ready)
        ImGui::TextWrapped("%s",tr("No cargo compatible with your trailer was found in the loaded session.","В загруженной сессии не найдено грузов для вашего прицепа."));
    if(!request_error.empty())ImGui::TextWrapped("%s",request_error.c_str());
    if(show_share)shared_jobs::ui::DrawPublishStatus(russian);
    if(state->has_creation_result)ImGui::TextWrapped("%s",CreationMessage(state->creation_result,russian).c_str());
}
}

#pragma once
#include "custom_jobs.h"
#include "cargo_info.h"
#include "direct_pickup.h"
#include "convoy_schedule.h"
#include "shared_jobs.h"
#include "ui_controls.h"
#include <imgui.h>
#include <ctime>
#include <utility>

namespace shared_jobs::ui {
struct ConvoyEditor {
    std::string id;
    char title[481]{}, description[8001]{};
    MoscowDateTime start, end;
    std::optional<std::pair<std::string,std::string>> original_window;
};

struct State {
    enum class Action { None, Badge, Publish, Preview, Import, Reset, ListCompanies, ListConvoys,
                        LoadLogistic, BeginLogin, CompleteLogin, Logout, PublishConvoy,
                        LoadManagedConvoys, EditConvoy, CloseConvoy };
    enum class Publication { Draft, Current };
    enum class Page { Manual, Code, Convoys, Logistic };
    Action action = Action::None;
    Page page = Page::Manual;
    Publication publication = Publication::Draft;
    Publication published_source = Publication::Draft;
    std::optional<Status> publication_error, import_error;
    std::string published;
    char input[24]{};
    std::optional<Job> preview;
    std::string preview_code;
    std::string convoy_job_id, company_id;
    ConvoyDetails selected_convoy;
    ConvoyJob selected_leg;
    std::vector<Company> companies;
    std::vector<Convoy> convoys;
    bool companies_loaded = false, convoys_loaded = false;
    double next_convoy_refresh = 0, next_managed_refresh=0;
    bool newest=true;
    bool share_pickup=false;
    std::string received_leg,badge_key,badge_pixels;
    bool history_open=false;
    std::vector<HistoryOrder> history;
    std::optional<Status> convoy_error;
    std::optional<Status> logistic_error;
    std::vector<Company> managed_companies;
    std::vector<Convoy> managed_convoys;
    std::optional<ConvoyEditor> editor;
    std::string closing_convoy, closing_leg;
    bool managing_convoys=false, managed_loaded=false;
    Action managed_success=Action::None;
    enum class Section { Home, Plan, Drafts, Library };
    Section section=Section::Home;
    std::vector<Convoy> library;
    bool move_schedule_failed=false;
    int active=-1, replace_leg=-1, filter_game=0, library_mode=0;
    bool library_loaded=false, save_failed=false, alternate=false;
    std::string suggested_city, delete_id;
    char search[160]{};
    bool picking_route=false;
    std::string pairing, managed_company;
    bool logistic_checked = false, logistic_signed_in = false, convoy_published = false;
    char login_code[24]{};
    custom_jobs::Market import_market = custom_jobs::Market::Freight;
    bool replace = false;
    bool rechecked = false;
    bool reset_done = false;
    std::uint64_t session = UINT64_MAX;
    std::uint64_t next_receipt = 0, pending_receipt = 0;
    std::optional<custom_jobs::CreateResult> creation_result;
};
inline State state;

inline std::string confirm_point;
#ifdef CARGO_CONTROL_DIRECT_PICKUP
inline bool reset_rest_on_pickup=true;
#endif
inline void TravelButton(const ConvoyJob& leg,const custom_jobs::View& view,bool russian,double until,bool show_unavailable=false){
#ifdef CARGO_CONTROL_DIRECT_PICKUP
    if(!show_unavailable && (!leg.pickup.Valid() || leg.job.american!=view.american))return;
    auto tr=[&](const char* en,const char* ru){return localization::Text(en,ru,russian);};
    const char* unavailable=nullptr;
    if(until>0 && std::time(nullptr)>=until)unavailable=tr("The access window has ended.","Время доступа уже истекло.");
    else if(!leg.pickup.Valid())unavailable=tr("The logistician has not saved a pickup point.","Логист не сохранил точку сбора.");
    else if(leg.job.american!=view.american)unavailable=tr("This job is for the other game.","Этот заказ для другой игры.");
    else if(!direct_pickup::supported)unavailable=tr("Unsupported game build","Перемещение недоступно в этой версии игры.");
    else {
        using TruckState=convoy_point::Tracker::State;
        switch(convoy_point::truck.Status()){
        case TruckState::Paused:unavailable=tr("Resume the game briefly to read truck position and speed.","Снимите игру с паузы, чтобы плагин получил положение и скорость тягача.");break;
        case TruckState::Missing:unavailable=tr("Waiting for truck telemetry.","Ожидаем данные о положении и скорости тягача.");break;
        case TruckState::Moving:unavailable=tr("Stop the truck first.","Сначала остановите тягач.");break;
        case TruckState::Parked:break;
        }
    }
    const bool ready=!unavailable;
    static convoy_point::Point target;
    static std::uint64_t session=0;
    ImGui::BeginDisabled(!ready);
    if(ImGui::Button(tr("Move to pickup","Переместиться на базу"))){
        confirm_point=leg.id;
        target=leg.pickup;
        session=view.session;
    }
    ImGui::SameLine();
    ImGui::Checkbox(tr("Reset fatigue and break timer","Сбросить усталость и таймер перерыва"),&reset_rest_on_pickup);
    ImGui::EndDisabled();
    if(unavailable)ImGui::TextWrapped("%s",unavailable);
    if(confirm_point.empty() || confirm_point!=leg.id)return;
    if(!ready || session!=view.session || !(target==leg.pickup)){confirm_point.clear();return;}
    ImGui::TextWrapped("%s",tr("Move your truck to the saved point? Check the map and parking space first.",
        "Переместить тягач в сохранённую точку? Убедитесь, что сборка карты совпадает и место свободно."));
    if(ImGui::Button(tr("Confirm move","Подтвердить перемещение"))){
        direct_pickup::confirmed=direct_pickup::Request{
            target,session,direct_pickup::Clock::now()+std::chrono::seconds(1),until,reset_rest_on_pickup};
        confirm_point.clear();
    }
    ImGui::SameLine();
    if(ImGui::Button(tr("Cancel","Отмена")))confirm_point.clear();
#endif
}
inline void CancelConfirmation() {
    confirm_point.clear();
#ifdef CARGO_CONTROL_DIRECT_PICKUP
    reset_rest_on_pickup=true;
#endif
    if(state.action==State::Action::Import) state.action=State::Action::None;
    state.rechecked=false;
    state.next_convoy_refresh=0;
    state.next_managed_refresh=0;
}

inline const char* Message(Status value, bool russian) {
    auto tr = [&](const char* en,const char* ru){return localization::Text(en,ru,russian);};
    switch(value) {
    case Status::Offline: return tr("Service unavailable. Try again.","Сервис недоступен. Повторите попытку.");
    case Status::InvalidCode: return tr("Enter an eight-character job code.","Введите восьмисимвольный код заказа.");
    case Status::CodeUnavailable: return tr("Code not found, expired or replaced.","Код не найден, истёк или заменён.");
    case Status::ConvoysUnavailable: return tr("The server has not enabled convoy orders.","На этом сервере ещё не включены заказы ВТК.");
    case Status::ConvoyJobUnavailable: return tr("This convoy job is no longer available.","Этот рейс конвоя больше недоступен.");
    case Status::ConvoyUnavailable: return tr("This convoy has closed or expired.","Этот конвой уже закрыт или истёк.");
    case Status::ConvoyNotStarted: return tr("This convoy is not open yet.","Время доступа к конвою ещё не наступило.");
    case Status::LogisticLoginRequired: return tr("Sign in with Steam to manage convoys.","Войдите через Steam, чтобы управлять конвоями.");
    case Status::LogisticPermissionRequired: return tr("This account cannot manage this VTC.","У этого аккаунта нет прав логиста выбранной ВТК.");
    case Status::InvalidPairing: return tr("The sign-in code is incorrect or expired.","Код входа неверен или истёк.");
    case Status::InvalidConvoyWindow: return tr("Enter both dates in Moscow time. The end must be after the start and within fourteen days.",
                                               "Укажите обе даты по МСК. Конец окна должен быть после начала и в пределах 14 дней.");
    case Status::InvalidConvoyDetails: return tr("Check the convoy name and description.","Проверьте название и описание конвоя.");
    case Status::ConvoyLimit: return tr("Seven convoys already published for this VTC.","У этой ВТК уже опубликовано 7 конвоев.");
    case Status::ScheduleChanged: return tr("Schedule changed. Reload the convoy before editing.","Расписание изменилось. Откройте свежую версию в «Моих конвоях».");
    case Status::ActiveJobLimit: return tr("Up to six legs per convoy.","В одном конвое может быть до 6 рейсов.");
    case Status::BrowserUnavailable: return tr("Could not open the browser.","Не удалось открыть браузер.");
    case Status::Cooldown: return tr("You can share one job every five minutes.","Можно отправить один заказ за пять минут.");
    case Status::RateLimited: return tr("Too many requests. Try again in a minute.","Слишком много запросов. Повторите через минуту.");
    case Status::StorageError: return tr("Could not save or remove the installation token.","Не удалось сохранить или удалить токен установки.");
    default: return tr("Could not process the shared job.","Не удалось обработать обмен заказом.");
    }
}

inline void ResetManagedConvoys() {
    state.managing_convoys=false;
    state.managed_loaded=false;
    state.managed_convoys.clear();
    state.editor.reset();
    state.closing_convoy.clear();
    state.closing_leg.clear();
    state.managed_success=State::Action::None;
}

inline void StartLogistic(bool started,State::Action action) {
    state.logistic_error.reset();
    if(started) state.action=action;
    else state.logistic_error=Status::InvalidResponse;
}

inline void PersistPlans() {
    state.save_failed=!state.library_loaded || !SaveConvoyLibrary(state.library);
}

inline bool CanSwitchPage(){return !Busy() && !state.rechecked && !state.pending_receipt;}
inline void SelectPage(State::Page page){
    if(!CanSwitchPage()||page==state.page)return;
    state.page=page;
    state.preview.reset();
    state.replace=false;
    state.import_error.reset();
    state.creation_result.reset();
    state.next_convoy_refresh=0;
}
inline State::Page DrawMode(const custom_jobs::View& view,bool russian) {
    auto tr = [&](const char* en,const char* ru){return localization::Text(en,ru,russian);};
    if(state.session!=view.session) {
        state.session=view.session;
        state.replace=false;
        state.pending_receipt=0;
        state.creation_result.reset();
        CancelConfirmation();
    }
    if(auto result=Poll()) {
        const bool logistic_action=state.action==State::Action::LoadLogistic || state.action==State::Action::BeginLogin ||
            state.action==State::Action::CompleteLogin || state.action==State::Action::Logout || state.action==State::Action::PublishConvoy ||
            state.action==State::Action::LoadManagedConvoys || state.action==State::Action::EditConvoy ||
            state.action==State::Action::CloseConvoy;
        if(state.action==State::Action::Badge){
            state.badge_pixels=std::move(result->code);
        } else if(logistic_action) {
            if(result->status!=Status::Ok) {
                if(state.action!=State::Action::LoadLogistic || result->status!=Status::LogisticLoginRequired)
                    state.logistic_error=result->status;
                if(result->status==Status::LogisticLoginRequired) {
                    state.logistic_signed_in=false;
                    state.managed_companies.clear();
                    ResetManagedConvoys();
                }
            } else if(state.action==State::Action::LoadLogistic || state.action==State::Action::CompleteLogin) {
                state.managed_companies=std::move(result->companies);
                state.managed_loaded=false;
                state.logistic_signed_in=true;
                state.pairing.clear();
                state.login_code[0]='\0';
            } else if(state.action==State::Action::BeginLogin) {
                state.pairing=std::move(result->pairing);
                state.login_code[0]='\0';
            } else if(state.action==State::Action::Logout) {
                state.logistic_signed_in=false;
                state.managed_companies.clear();
                state.managed_company.clear();
                state.pairing.clear();
                ResetManagedConvoys();
            } else if(state.action==State::Action::LoadManagedConvoys) {
                state.managed_convoys=std::move(result->convoys);
                state.managed_loaded=true;
                state.next_managed_refresh=ImGui::GetTime()+30;
            } else if(state.action==State::Action::EditConvoy || state.action==State::Action::CloseConvoy) {
                state.editor.reset();
                state.closing_convoy.clear();
                state.closing_leg.clear();
                state.managed_success=state.action;
                state.managed_loaded=false;
                state.managed_convoys.clear();
                state.next_convoy_refresh=0;
            } else if(state.action==State::Action::PublishConvoy) {
                state.convoy_published=true;
                if(state.active>=0) {
                    auto& plan=state.library[state.active];
                    plan.archived=true;
                    ++plan.revision;
                    PersistPlans();
                    state.active=-1;
                }
                state.section=State::Section::Home;
                state.managed_loaded=false;
                state.next_convoy_refresh=0;
            }
        } else if(state.action!=State::Action::None && result->status!=Status::Ok) {
            if(state.action==State::Action::Publish || state.action==State::Action::Reset)
                state.publication_error=result->status;
            else if(state.action==State::Action::ListCompanies || state.action==State::Action::ListConvoys)
                state.convoy_error=result->status;
            else state.import_error=result->status;
            if(state.action==State::Action::Import &&
                (result->status==Status::CodeUnavailable || result->status==Status::ConvoyJobUnavailable)) {
                state.preview.reset();
                state.replace=false;
                state.next_convoy_refresh=0;
            }
        } else if(state.action==State::Action::Publish) {
            state.published=std::move(result->code);
            state.published_source=state.publication;
        } else if(state.action==State::Action::Preview) {
            state.preview=std::move(result->job);
        } else if(state.action==State::Action::ListCompanies) {
            state.companies=std::move(result->companies);
            state.companies_loaded=true;
            if(state.company_id.empty()){
                const int number=LastCompany();
                for(const auto& c:state.companies)if(number>0&&c.number==number)state.company_id=c.id;
            }
            if(std::none_of(state.companies.begin(),state.companies.end(),[](const auto& company){
                return company.id==state.company_id;
            })) {
                state.company_id.clear();
                state.convoys.clear();
                state.convoys_loaded=false;
            }
            if(!state.company_id.empty())state.next_convoy_refresh=0;
        } else if(state.action==State::Action::ListConvoys) {
            state.convoys=std::move(result->convoys);
            state.convoys_loaded=true;
        } else if(state.action==State::Action::Import) {
            const auto& job=result->job;
            const auto& prior=state.preview;
            state.rechecked=job && prior && job->american==prior->american &&
                job->origin==prior->origin && job->destination==prior->destination && job->cargo==prior->cargo &&
                job->all_cargos==prior->all_cargos && job->delivery_time_x4==prior->delivery_time_x4;
            if(!state.rechecked) {
                state.import_error=state.page==State::Page::Convoys ? Status::ConvoyJobUnavailable : Status::CodeUnavailable;
                state.preview.reset();
                state.replace=false;
            }
        } else if(state.action==State::Action::Reset) {
            state.published.clear();
            state.reset_done=true;
        }
        state.action=State::Action::None;
    }
    if(view.has_creation_result && state.pending_receipt && view.creation_receipt==state.pending_receipt) {
        state.pending_receipt=0;
        state.replace=view.creation_result.status==custom_jobs::CreateStatus::ReplaceRequired;
        if(!state.replace) state.creation_result=view.creation_result;
        if(view.creation_result.Success() && state.page==State::Page::Convoys && !state.convoy_job_id.empty()){
            state.received_leg=state.convoy_job_id;
            ReportReceived(state.convoy_job_id);
        }
    }
    return state.page;
}

inline void StartPublication(const Job& job,State::Publication source) {
    state.publication=source;
    state.publication_error.reset();
    state.reset_done=false;
    state.action=Publish(job) ? State::Action::Publish : State::Action::None;
    if(state.action==State::Action::None) state.publication_error=Status::InvalidResponse;
}

inline bool ActionButton(const char* label,float scale,float width,bool enabled) {
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{12*scale,5*scale});
    if(width>0){
        controls::PrimaryFont weight;
        width=std::max(width,ImGui::CalcTextSize(label,nullptr,true).x/scale+26);
    }
    const bool clicked=controls::PrimaryButton(label,{width*scale,36*scale},enabled);
    ImGui::PopStyleVar();
    return clicked;
}

inline const custom_jobs::Company* FindDepot(const custom_jobs::View& view,const Job& job,const std::string& id);
inline std::string DepotLabel(const custom_jobs::Company* depot,const std::string& id);

inline std::string PlanDate(int days=0) {
    MoscowDateTime today;
    today.SetDate(days);
    return std::string(today.day)+"."+today.month+"."+today.year;
}

inline void BeginPlan(Convoy plan={},bool edit=false) {
    if(!edit) {
        plan.id=ConvoyUuid();
        plan.source_id.clear();
        plan.date=PlanDate();
        plan.company=state.managed_company;
        plan.revision=0;
        for(auto& leg:plan.jobs) {
            leg.id=ConvoyUuid();
            leg.number=0;
            if(leg.start.empty() && plan.details.starts_msk.size()==16 && plan.details.ends_msk.size()==16) {
                leg.start=plan.details.starts_msk.substr(11);
                leg.end=plan.details.ends_msk.substr(11);
            }
        }
    }
    plan.archived=false;
    state.library.push_back(std::move(plan));
    state.active=static_cast<int>(state.library.size())-1;
    state.section=State::Section::Plan;
    state.convoy_published=false;
    state.logistic_error.reset();
    state.replace_leg=-1;
    state.picking_route=false;
    PersistPlans();
}

inline void UseRouteForConvoy(const custom_jobs::JobRequest& request,bool american) {
    if(state.managing_convoys) ResetManagedConvoys();
    if(!state.library_loaded) state.library_loaded=LoadConvoyLibrary(state.library);
    state.page=State::Page::Logistic;
    if(!state.library_loaded) {state.save_failed=true;return;}
    if(state.active<0) BeginPlan();
    auto& plan=state.library[state.active];
    state.section=State::Section::Plan;
    const bool replacing=state.picking_route && state.replace_leg>=0 &&
                         state.replace_leg<static_cast<int>(plan.jobs.size());
    if(!replacing && plan.jobs.size()>=6) {state.logistic_error=Status::ActiveJobLimit;return;}
    if(!replacing){
        plan.jobs.emplace_back();
        if(plan.jobs.size()>1)SetFollowingStart(plan.jobs.back(),plan.jobs[plan.jobs.size()-2]);
    }
    auto& leg=replacing ? plan.jobs[state.replace_leg] : plan.jobs.back();
    if(leg.job.origin!=request.origin || leg.job.american!=american)leg.pickup={};
    leg.id=ConvoyUuid();
    leg.job={american,request.origin,request.destination,request.cargo,
             request.all_cargos || request.market==custom_jobs::Market::OwnedTrailer,request.delivery_time_x4};
    leg.alternate.clear();
    leg.distance=0;
    const auto view=custom_jobs::Snapshot();
    const auto label=[&](const std::string& id) {
        const auto* depot=FindDepot(*view,leg.job,id);
        if(!depot)return id;
        std::string city=depot->city_name.empty()?depot->city:depot->city_name;
        if(!depot->country_code.empty())city+=" ("+depot->country_code+")";
        return city+" · "+depot->name;
    };
    leg.origin_label=label(request.origin);
    leg.destination_label=label(request.destination);
    leg.cargo_label=request.cargo;
    for(const auto& cargo:view->catalog.cargos) if(cargo.id==request.cargo) leg.cargo_label=cargo.name;
    if(const auto distance=custom_jobs::PreviewDistance(request.session,request.origin,request.destination))
        leg.distance=distance->approximate ? -int(distance->km) : int(distance->km);
    state.replace_leg=-1;
    state.picking_route=false;
    state.suggested_city.clear();
    PersistPlans();
}

template<class Draw>
inline void LogisticCard(const char* id,float scale,Draw draw) {
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding,10*scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{16*scale,13*scale});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{10*scale,8*scale});
    ImGui::PushStyleColor(ImGuiCol_ChildBg,ImGui::GetStyleColorVec4(ImGuiCol_FrameBgHovered));
    if(ImGui::BeginChild(id,{0,0},ImGuiChildFlags_Borders|ImGuiChildFlags_AutoResizeY,
                         ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse)) draw();
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
}

inline void LogisticHeading(const char* title) {
    controls::PrimaryFont weight;
    ImGui::TextUnformatted(title);
}

inline bool LogisticButton(const char* label,float scale,bool enabled=true) {
    ImGui::BeginDisabled(!enabled);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{12*scale,5*scale});
    const bool clicked=ImGui::Button(label,{0,36*scale});
    ImGui::PopStyleVar();
    ImGui::EndDisabled();
    return clicked;
}

inline void DrawMoscowDateTimes(MoscowDateTime& start,MoscowDateTime& end,float scale,bool russian) {
    const auto tr=[&](const char* en,const char* ru){return localization::Text(en,ru,russian);};
    if(!ImGui::BeginTable("moscow-dates",7,ImGuiTableFlags_SizingFixedFit)) return;
    const auto column=[&](const char* text,float minimum){
        ImGui::TableSetupColumn(text,ImGuiTableColumnFlags_WidthFixed,
            std::max(minimum*scale,ImGui::CalcTextSize(text).x+6*scale));
    };
    const float rangeLabel=std::max(ImGui::CalcTextSize(tr("Starts","Начало")).x,ImGui::CalcTextSize(tr("Ends","Окончание")).x);
    ImGui::TableSetupColumn("",ImGuiTableColumnFlags_WidthFixed,rangeLabel+8*scale);
    column(tr("Day","День"),45);
    column(tr("Month","Месяц"),52);
    column(tr("Year","Год"),65);
    column(tr("Hours","Часы"),48);
    column(tr("Minutes","Минуты"),58);
    const auto& style=ImGui::GetStyle();
    const float buttons=ImGui::CalcTextSize(tr("Today","Сегодня")).x+ImGui::CalcTextSize(tr("Tomorrow","Завтра")).x+
        style.FramePadding.x*4+style.ItemSpacing.x+6*scale;
    ImGui::TableSetupColumn("",ImGuiTableColumnFlags_WidthFixed,buttons);
    ImGui::TableHeadersRow();
    auto field=[](const char* id,const char* hint,auto& buffer) {
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint(id,hint,buffer,sizeof(buffer),ImGuiInputTextFlags_CharsDecimal);
    };
    auto row=[&](const char* label,MoscowDateTime& value) {
        ImGui::PushID(label);
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        field("##day",tr("DD","ДД"),value.day);
        field("##month",tr("MM","ММ"),value.month);
        field("##year",tr("YYYY","ГГГГ"),value.year);
        field("##hour",tr("hh","чч"),value.hour);
        field("##minute",tr("mm","мм"),value.minute);
        ImGui::TableNextColumn();
        if(ImGui::Button(tr("Today","Сегодня"))) value.SetDate(0);
        ImGui::SameLine();
        if(ImGui::Button(tr("Tomorrow","Завтра"))) value.SetDate(1);
        ImGui::PopID();
    };
    row(tr("Starts","Начало"),start);
    row(tr("Ends","Окончание"),end);
    ImGui::EndTable();
    if((start.HasTime() || end.HasTime()) && ImGui::Button(tr("Clear times","Очистить время"))) {
        start.ClearTime();
        end.ClearTime();
    }
}

inline void DrawManagedConvoys(const custom_jobs::View& view,float scale,bool russian);

inline void DrawPlanner(const custom_jobs::View& view,float scale,bool russian);
inline void DrawLogistic(const custom_jobs::View& view,float scale,bool russian) {
    const auto tr=[&](const char* en,const char* ru){return localization::Text(en,ru,russian);};
    const auto start=StartLogistic;
    if(!state.logistic_checked && !Busy()) {
        state.logistic_checked=true;
        start(ListManagedCompanies(),State::Action::LoadLogistic);
    }
    const bool waiting=Busy();
    if(waiting) ImGui::TextDisabled("%s",tr("Contacting service…","Запрос к сервису…"));
    if(state.logistic_error) ImGui::TextWrapped("%s",Message(*state.logistic_error,russian));

    if(!state.logistic_signed_in) {
        LogisticCard("steam-access",scale,[&] {
            LogisticHeading(tr("Logistician sign-in","Вход для логиста"));
            ImGui::TextWrapped("%s",tr("Sign in with the Steam account appointed as a logistician by your VTC.",
                                       "Войдите через Steam с аккаунта, которому ВТК выдала права логиста."));
            if(ActionButton(state.pairing.empty() ? tr("Sign in with Steam","Войти через Steam") :
                            tr("Request a new code","Запросить новый код"),scale,0,!waiting))
                start(BeginLogisticLogin(),State::Action::BeginLogin);
            if(state.pairing.empty()) return;
            ImGui::TextWrapped("%s",tr("Enter the one-time code shown in your browser. The request expires after 10 minutes.",
                                       "Введите одноразовый код из браузера. Запрос действует 10 минут."));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{10*scale,std::max(0.f,(36*scale-ImGui::GetTextLineHeight())*.5f)});
            ImGui::BeginDisabled(waiting);
            ImGui::SetNextItemWidth(200*scale);
            const bool submitted=ImGui::InputTextWithHint("##logistic-code","K7M4-P9X2",state.login_code,
                                                          sizeof(state.login_code),ImGuiInputTextFlags_EnterReturnsTrue);
            ImGui::EndDisabled();
            ImGui::PopStyleVar();
            if(ImGui::GetContentRegionAvail().x>430*scale) ImGui::SameLine();
            const bool can_confirm=!waiting && state.login_code[0];
            if(ActionButton(tr("Confirm sign-in","Подтвердить вход"),scale,0,can_confirm) || (submitted && can_confirm))
                start(CompleteLogisticLogin(state.pairing,state.login_code),State::Action::CompleteLogin);
        });
        return;
    }

    auto selected=std::find_if(state.managed_companies.begin(),state.managed_companies.end(),[](const auto& company){
        return company.id==state.managed_company;
    });
    if(selected==state.managed_companies.end()) {
        ResetManagedConvoys();
        state.managed_company.clear();
        if(state.managed_companies.size()==1) {
            selected=state.managed_companies.begin();
            state.managed_company=selected->id;
        }
    }
    if(state.managing_convoys) {
        DrawManagedConvoys(view,scale,russian);
        return;
    }

    const auto draw_company=[&] {
        if(state.managed_companies.size()==1) {
            ImGui::TextWrapped("%s  %s",tr("VTC","ВТК"),selected->name.c_str());
            return;
        }
        ImGui::Text(tr("Available VTCs  %zu","Доступные ВТК  %zu"),state.managed_companies.size());
        ImGui::BeginDisabled(waiting);
        ImGui::SetNextItemWidth(std::min(350*scale,ImGui::GetContentRegionAvail().x));
        if(ImGui::BeginCombo("##manage-vtc",selected==state.managed_companies.end() ?
                            tr("Choose a VTC","Выберите ВТК") : selected->name.c_str())) {
            for(auto company=state.managed_companies.begin(); company!=state.managed_companies.end(); ++company) {
                ImGui::PushID(company->id.c_str());
                if(ImGui::Selectable(company->name.c_str(),company==selected)) {
                    selected=company;
                    state.managed_loaded=false;
                    state.managed_company=company->id;
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        ImGui::EndDisabled();
    };
    const auto draw_access=[&] {
        LogisticCard("logistic-access",scale,[&] {
            LogisticHeading(tr("Logistician access","Доступ логиста"));
            ImGui::TextDisabled("%s",tr("Signed in through Steam","Вход через Steam подтверждён"));
            if(state.managed_companies.empty())
                ImGui::TextWrapped("%s",tr("No VTC has granted this account logistician access. If access was just granted, refresh the list.",
                                           "У аккаунта нет действующих назначений логистом ВТК. Если права только что выдали, обновите список."));
            else draw_company();
            if(LogisticButton(tr("Refresh my VTCs","Обновить мои ВТК"),scale,!waiting))
                start(ListManagedCompanies(),State::Action::LoadLogistic);
            ImGui::SameLine();
            if(LogisticButton(tr("Sign out","Выйти"),scale,!waiting))
                start(LogoutLogistic(),State::Action::Logout);
        });
    };
    if(!state.library_loaded)state.library_loaded=LoadConvoyLibrary(state.library);
    if(!state.library_loaded) {
        ImGui::TextWrapped("%s",tr("Cannot read CargoControlConvoys.json or its backup.","Не удалось прочитать CargoControlConvoys.json и резервную копию."));
        return;
    }
    if(state.save_failed) {
        ImGui::TextWrapped("%s",tr("Local save failed.","Не удалось записать библиотеку на диск."));
        if(ImGui::Button(tr("Retry save","Повторить сохранение"))) PersistPlans();
    }
    if(state.section==State::Section::Home) draw_access();

    if(state.managed_companies.empty())return;
    if(state.section==State::Section::Home && selected!=state.managed_companies.end()) {
        if(!Busy() && (!state.managed_loaded || ImGui::GetTime()>=state.next_managed_refresh) && !state.logistic_error)
            StartLogistic(ListConvoys(state.managed_company,true),State::Action::LoadManagedConvoys);
        if(state.managed_loaded)
            ImGui::Text(tr("Published convoys: %zu / 7","Опубликовано конвоев: %zu из 7"),state.managed_convoys.size());
    }
    ImGui::BeginDisabled(Busy());
    DrawPlanner(view,scale,russian);
    ImGui::EndDisabled();
    if(state.section==State::Section::Home && state.managed_loaded && !state.managing_convoys){
        for(const auto& convoy:state.managed_convoys){
            ImGui::PushID(convoy.id.c_str());
            LogisticCard("plan-summary",scale,[&]{
                LogisticHeading(convoy.details.title.c_str());
                if(!convoy.date.empty())ImGui::TextDisabled("%s",convoy.date.c_str());
                else if(!convoy.details.starts_msk.empty())ImGui::TextDisabled("%s — %s %s",convoy.details.starts_msk.c_str(),convoy.details.ends_msk.c_str(),tr("MSK","МСК"));
                for(const auto& leg:convoy.jobs){
                    if(leg.ends_unix && leg.ends_unix<=std::time(nullptr))continue;
                    if(leg.number)ImGui::Text("%s %d   ·   %s — %s %s",tr("Leg","Рейс"),leg.number,leg.start.c_str(),leg.end.c_str(),tr("MSK","МСК"));
                    if(!leg.number)ImGui::TextWrapped("%s → %s",DepotLabel(FindDepot(view,leg.job,leg.job.origin),leg.job.origin).c_str(),DepotLabel(FindDepot(view,leg.job,leg.job.destination),leg.job.destination).c_str());
                    if(leg.received>=0)ImGui::TextDisabled(tr("Received order: %d","Получили заказ: %d"),leg.received);
                }
            });
            ImGui::PopID();
        }
    }
    if(selected!=state.managed_companies.end()&&selected->number>0&&!Busy()){
        const auto key=selected->id+":"+std::to_string(selected->logo_version);
        if(state.badge_key!=key&&LoadBadge(*selected)){
            state.badge_key=key;state.badge_pixels.clear();state.action=State::Action::Badge;
        }
    }
}
inline void DrawSharePickupOption(bool russian){
    ImGui::Checkbox(localization::Text("Include current position in the code","Передать текущую позицию по коду",russian),&state.share_pickup);
    if(state.share_pickup && !convoy_point::truck.Snapshot())
        ImGui::TextDisabled("%s",localization::Text("Stop the truck first.","Сначала остановите тягач.",russian));
}
inline void DrawPublishButton(const custom_jobs::JobRequest& request,bool american,bool compatible,bool russian,float height) {
    auto tr = [&](const char* en,const char* ru){return localization::Text(en,ru,russian);};
    const auto position=state.share_pickup?convoy_point::truck.Snapshot():std::nullopt;
    ImGui::BeginDisabled(Busy() || !compatible || (state.share_pickup && !position));
    if(ImGui::Button(tr("Get code for this route","Получить код для этого маршрута"),{0,height})) {
        StartPublication({american,request.origin,request.destination,request.cargo,
                          request.all_cargos,request.delivery_time_x4,position.value_or(convoy_point::Point{})},State::Publication::Draft);
    }
    ImGui::EndDisabled();
}

inline void DrawPublicationResult(bool russian,State::Publication source) {
    auto tr = [&](const char* en,const char* ru){return localization::Text(en,ru,russian);};
    if(!state.published.empty() && state.published_source==source) {
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%s %s",tr("Code to send:","Код для отправки:"),state.published.c_str());
        ImGui::SameLine();
        if(controls::PrimaryButton(tr("Copy code","Копировать код"),{0,0}))
            ImGui::SetClipboardText(state.published.c_str());
    }
    if(state.publication==source) {
        if(Busy()) ImGui::TextUnformatted(tr("Contacting service…","Запрос к сервису…"));
        if(state.publication_error) ImGui::TextWrapped("%s",Message(*state.publication_error,russian));
    }
}

inline void DrawCurrentJob(float scale,bool russian) {
    auto tr = [&](const char* en,const char* ru){return localization::Text(en,ru,russian);};
    const auto current=CurrentJobSnapshot();
    const bool ready=current->status==CurrentStatus::Shareable;
    const auto position=state.share_pickup?convoy_point::truck.Snapshot():std::nullopt;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{14*scale,8*scale});
    if(controls::PrimaryButton(tr("Share current job","Поделиться текущим заказом"),{0,40*scale},
                               ready && !Busy() && (!state.share_pickup || position))){
        Job job=current->job;
        job.pickup=position.value_or(convoy_point::Point{});
        StartPublication(job,State::Publication::Current);
    }
    ImGui::PopStyleVar();
    if(!ready && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)){
        const char* hint=tr("Accept a job first.","Сначала возьмите заказ.");
        if(current->status==CurrentStatus::Unsupported)
            hint=tr("This type of job cannot be shared.","Этим типом заказа нельзя поделиться.");
        else if(current->status==CurrentStatus::Incomplete)
            hint=tr("The game did not provide the depot or cargo IDs.","Игра не передала идентификаторы баз или груза.");
        ImGui::SetTooltip("%s",hint);
    }

}

inline void DrawPublishStatus(bool russian) {
    auto tr = [&](const char* en,const char* ru){return localization::Text(en,ru,russian);};
    DrawPublicationResult(russian,State::Publication::Draft);
    if(ImGui::TreeNode(tr("Connection settings","Настройки подключения"))) {
        ImGui::BeginDisabled(Busy());
        if(ImGui::SmallButton(tr("Reset installation token","Сбросить токен установки"))) {
            state.publication=State::Publication::Draft;
            state.publication_error.reset();
            state.reset_done=false;
            if(ResetInstallation()) state.action=State::Action::Reset;
            else state.publication_error=Status::StorageError;
        }
        ImGui::EndDisabled();
        if(state.reset_done) ImGui::TextUnformatted(tr("Installation token cleared.","Токен установки сброшен."));
        ImGui::TreePop();
    }
}

inline void DrawCodeSearch(float scale,bool russian) {
    auto tr = [&](const char* en,const char* ru){return localization::Text(en,ru,russian);};
    const bool waiting=Busy() || state.rechecked || state.pending_receipt!=0;
    ImGui::TextUnformatted(tr("Code from a friend","Код от друга"));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{10*scale,std::max(0.f,(36*scale-ImGui::GetTextLineHeight())*.5f)});
    ImGui::BeginDisabled(waiting);
    ImGui::SetNextItemWidth(std::min(540*scale,ImGui::GetContentRegionAvail().x-270*scale));
    const bool enter=ImGui::InputTextWithHint("##job-code","K7M4-P9X2",state.input,sizeof(state.input),
                                              ImGuiInputTextFlags_EnterReturnsTrue);
    if(ImGui::IsItemEdited()) {
        state.preview.reset();
        state.replace=false;
        state.import_error.reset();
        state.creation_result.reset();
    }
    ImGui::EndDisabled();
    ImGui::PopStyleVar();
    ImGui::SameLine();
    const bool can_find=!waiting && state.input[0]!='\0';
    if(ActionButton(tr("Find job","Найти заказ"),scale,250,can_find) || (enter && can_find)) {
        state.preview.reset();
        state.replace=false;
        state.import_error.reset();
        state.creation_result.reset();
        state.preview_code=state.input;
        if(Lookup(state.preview_code)) state.action=State::Action::Preview;
        else state.import_error=Status::InvalidResponse;
    }
}

inline const char* ConvoyAvailability(const ConvoyDetails& details,bool russian) {
    const auto now=std::time(nullptr);
    if(details.ends_unix>0 && now>=details.ends_unix)
        return Message(Status::ConvoyJobUnavailable,russian);
    if(details.starts_unix>0 && now<details.starts_unix)
        return Message(Status::ConvoyNotStarted,russian);
    return nullptr;
}

inline const custom_jobs::Company* FindDepot(const custom_jobs::View& view,const Job& job,const std::string& id) {
    if(view.american!=job.american) return nullptr;
    const auto& companies=view.catalog.companies;
    const auto depot=std::find_if(companies.begin(),companies.end(),[&](const auto& entry){return entry.id==id;});
    return depot!=companies.end() ? &*depot : nullptr;
}

inline std::string DepotLabel(const custom_jobs::Company* depot,const std::string& id) {
    if(depot && !depot->name.empty() && !depot->city_name.empty()) {
        std::string city=controls::RenderableName(depot->city_name,depot->city);
        if(!depot->country_code.empty()) city+=" ("+depot->country_code+")";
        return city+" · "+depot->name;
    }
    constexpr std::string_view prefix="company.volatile.";
    const std::string_view value=id;
    if(value.substr(0,prefix.size())==prefix) {
        const auto split=value.find('.',prefix.size());
        if(split!=std::string_view::npos && split+1<value.size())
            return std::string(value.substr(split+1))+" · "+std::string(value.substr(prefix.size(),split-prefix.size()));
    }
    return id;
}

enum class ConvoyTone { Title, Time, Route, Warning };
inline ImVec4 ConvoyColor(ConvoyTone tone) {
    const bool light=ImGui::GetStyleColorVec4(ImGuiCol_Text).x<.5f;
    switch(tone) {
    case ConvoyTone::Title: return light ? ImVec4(.14f,.38f,.10f,1) : ImVec4(.68f,.92f,.59f,1);
    case ConvoyTone::Time: return light ? ImVec4(.16f,.34f,.53f,1) : ImVec4(.62f,.81f,1.f,1);
    case ConvoyTone::Route: return light ? ImVec4(.14f,.36f,.42f,1) : ImVec4(.67f,.88f,.91f,1);
    case ConvoyTone::Warning: return light ? ImVec4(.58f,.24f,.11f,1) : ImVec4(1.f,.72f,.47f,1);
    }
    return ImGui::GetStyleColorVec4(ImGuiCol_Text);
}

inline void DrawConvoyDetails(const ConvoyDetails& details,bool russian,bool availability=true) {
    auto tr = [&](const char* en,const char* ru){return localization::Text(en,ru,russian);};
    ImGui::PushStyleColor(ImGuiCol_Text,ConvoyColor(ConvoyTone::Title));
    { controls::PrimaryFont weight; ImGui::TextWrapped("%s",details.title.c_str()); }
    ImGui::PopStyleColor();
    if(!details.starts_msk.empty() && !details.ends_msk.empty()) {
        const char* end=details.ends_msk.c_str();
        if(details.starts_msk.size()==16 && details.ends_msk.size()==16 &&
           details.starts_msk.compare(0,10,details.ends_msk,0,10)==0) end+=11;
        ImGui::PushStyleColor(ImGuiCol_Text,ConvoyColor(ConvoyTone::Time));
        ImGui::TextWrapped("%s %s — %s %s",tr("Available:","Доступ:"),details.starts_msk.c_str(),end,tr("MSK","МСК"));
        ImGui::PopStyleColor();
    }
    if(!details.description.empty())ImGui::TextWrapped("%s",details.description.c_str());
    if(const auto* unavailable=availability?ConvoyAvailability(details,russian):nullptr) {
        ImGui::PushStyleColor(ImGuiCol_Text,ConvoyColor(ConvoyTone::Warning));
        ImGui::TextWrapped("%s",unavailable);
        ImGui::PopStyleColor();
    }
}

inline void CargoInfo(const custom_jobs::Cargo& cargo,const custom_jobs::View& view,bool russian) {
    using cargo_info::Key;
    auto line=[&](ImVec4 color,Key label,const std::string& value){
        ImGui::PushStyleColor(ImGuiCol_Text,color);
        ImGui::TextWrapped("%s%s%s",cargo_info::Label(label,russian),value.empty()?"":": ",value.c_str());
        ImGui::PopStyleColor();
    };
    if(!cargo.bodies.empty())line(controls::TrailerColor(),Key::Trailer,cargo_info::Bodies(cargo.bodies,russian));
    if(!cargo.requirements.known)return;
    const auto needed=cargo_info::Skills(cargo.requirements,russian,view.american);
    if(needed.empty())return;
    line(ConvoyColor(ConvoyTone::Time),Key::Skills,needed);
    const auto missing=custom_jobs::MissingSkills(cargo.requirements,view.driver_skills);
    if(!missing.known)return;
    const auto absent=cargo_info::Skills(missing,russian,view.american);
    if(absent.empty())line(ConvoyColor(ConvoyTone::Title),Key::Met,{});
    else line(controls::MissingSkillColor(),Key::Missing,absent);
}
inline const char* DistanceUnit(bool american,bool russian){
    return american ? localization::Text("mi","ми",russian) : localization::Text("km","км",russian);
}
inline void RouteSkillInfo(const custom_jobs::View& view,const std::string& origin,const std::string& destination,bool russian){
    const auto distance=custom_jobs::PreviewDistance(view.session,origin,destination);
    if(!distance)return;
    const auto tr=[&](const char* en,const char* ru){return localization::Text(en,ru,russian);};
    if(!distance->km){
        ImGui::TextDisabled("%s",tr("Route distance unavailable.","Расстояние между базами недоступно."));
        return;
    }
    const auto unit=DistanceUnit(view.american,russian);
    ImGui::TextColored(ConvoyColor(ConvoyTone::Time),"%s %s%u %s",tr("Distance:","Расстояние:"),
                       distance->approximate?"~":"",custom_jobs::DisplayDistanceRounded(distance->km,view.american),unit);
    const auto& skill=view.distance_skill;
    if(!skill.Exceeded(distance->km))return;
    controls::PrimaryFont weight;
    ImGui::PushStyleColor(ImGuiCol_Text,controls::MissingSkillColor());
    ImGui::TextWrapped(tr("Long Distance · level %u · limit %.0f %s","Дальние перевозки · уровень %u · лимит %.0f %s"),skill.rank,custom_jobs::DisplayDistance(skill.km[skill.rank],view.american),unit);
    ImGui::TextWrapped("%s",tr("The route may exceed your limit. The game may not create the job.",
                               "Маршрут может превышать ваш лимит. Игра может не создать заказ."));
    ImGui::PopStyleColor();
}
inline void DrawConvoyRoute(const custom_jobs::View& view,const Job& job,bool russian) {
    const auto cargo=std::find_if(view.catalog.cargos.begin(),view.catalog.cargos.end(),
                                 [&](const auto& entry){return entry.id==job.cargo;});
    const auto& name=view.american==job.american && cargo!=view.catalog.cargos.end()
        ? controls::RenderableName(cargo->name,job.cargo) : job.cargo;
    const auto origin=DepotLabel(FindDepot(view,job,job.origin),job.origin);
    const auto destination=DepotLabel(FindDepot(view,job,job.destination),job.destination);
    {controls::PrimaryFont weight;ImGui::TextWrapped("%s → %s",origin.c_str(),destination.c_str());}
    ImGui::PushStyleColor(ImGuiCol_Text,ConvoyColor(ConvoyTone::Time));
    ImGui::TextWrapped("%s · %s",job.american ? "ATS" : "ETS2",name.c_str());
    ImGui::PopStyleColor();
    if(view.american==job.american && cargo!=view.catalog.cargos.end())CargoInfo(*cargo,view,russian);
}

#include "library_exchange_ui.inl"

inline void DrawPlanner(const custom_jobs::View& view,float scale,bool russian) {
    const auto tr=[&](const char* en,const char* ru){return localization::Text(en,ru,russian);};
    using Section=State::Section;
    const auto choose=[&](Section section) {
        exchangeUI={};
        state.section=section;
        state.delete_id.clear();
        state.logistic_error.reset();
        state.picking_route=false;
        state.replace_leg=-1;
        state.suggested_city.clear();
    };
    const auto company=std::find_if(state.managed_companies.begin(),state.managed_companies.end(),
        [](const auto& item){return item.id==state.managed_company;});
    const bool managed=company!=state.managed_companies.end();
    if(state.section!=Section::Library && !exchangeUI.pick)exchangeUI={};
    if(state.section==Section::Library && (exchangeUI.mode!=ExchangeUI::Mode::Home || exchangeUI.pick || !exchangeUI.file.empty())){
        LibraryTransfer(scale,russian);return;
    }
    if(state.section!=Section::Home) {
        if(LogisticButton(tr("Back","Кабинет"),scale)) choose(Section::Home);
        ImGui::SameLine();
    }
    if(LogisticButton(tr("My convoys","Мои конвои"),scale,managed)) {
        ResetManagedConvoys();
        state.managing_convoys=true;
        StartLogistic(ListConvoys(state.managed_company,true),State::Action::LoadManagedConvoys);
        return;
    }
    ImGui::SameLine();
    const auto plan_action=state.active<0 ? tr("Create convoy","Создать конвой") :
        state.section==Section::Plan ? tr("Timetable","Расписание") : tr("Resume","Продолжить");
    if(ActionButton(plan_action,scale,0,managed)) {
        if(state.active<0) BeginPlan();
        else choose(Section::Plan);
    }
    if(!managed)controls::Hint(tr("Choose a VTC to publish.","Выберите ВТК для публикации."));
    ImGui::SameLine();
    if(LogisticButton(tr("Drafts","Черновики"),scale)) choose(Section::Drafts);
    ImGui::SameLine();
    if(LogisticButton(tr("Library","Библиотека"),scale)) choose(Section::Library);
    ImGui::Spacing();
    if(state.section==Section::Home) {
        if(state.convoy_published) ImGui::TextWrapped("%s",tr("Published. A copy is in your local library.",
            "Конвой опубликован. Копия сохранена в библиотеке на этом компьютере."));
        if(!managed) ImGui::TextUnformatted(tr("Choose a VTC to publish.","Выберите ВТК для публикации."));
        if(state.active>=0 && LogisticButton(tr("New draft","Новый черновик"),scale,managed)) BeginPlan();
        return;
    }

    auto draw_leg=[&](const ConvoyJob& leg) {
        if(leg.origin_label.empty()) DrawConvoyRoute(view,leg.job,russian);
        else {
            ImGui::PushStyleColor(ImGuiCol_Text,ConvoyColor(ConvoyTone::Route));
            ImGui::TextWrapped("%s → %s",leg.origin_label.c_str(),leg.destination_label.c_str());
            ImGui::PopStyleColor();
            ImGui::TextWrapped("%s · %s",leg.job.american?"ATS":"ETS2",leg.cargo_label.c_str());
        }
        if(leg.distance) ImGui::Text("%s%u %s",leg.distance<0?"~":"",custom_jobs::DisplayDistanceRounded(std::abs(leg.distance),leg.job.american),DistanceUnit(leg.job.american,russian));
    };
    if(state.section==Section::Drafts || state.section==Section::Library) {
        const bool archive=state.section==Section::Library;
        if(!archive && LogisticButton(tr("New draft","Новый черновик"),scale,managed)) {BeginPlan();return;}
        if(archive) {
            LibraryTransfer(scale,russian);
            if(exchangeUI.mode!=ExchangeUI::Mode::Home || exchangeUI.pick)return;
            ImGui::RadioButton(tr("Convoys","Конвои"),&state.library_mode,0);
            ImGui::SameLine();
            ImGui::RadioButton(tr("Legs","Рейсы"),&state.library_mode,1);
            ImGui::SameLine();
            ImGui::RadioButton(tr("Favorites","Избранное"),&state.library_mode,2);
        }
        ImGui::SetNextItemWidth(300*scale);
        ImGui::InputTextWithHint("##find",tr("Name, city, depot or cargo","Название, город, база или груз"),state.search,sizeof(state.search));
        ImGui::SameLine();
        ImGui::RadioButton(tr("All","Все"),&state.filter_game,0);
        ImGui::SameLine();ImGui::RadioButton("ETS2",&state.filter_game,1);
        ImGui::SameLine();ImGui::RadioButton("ATS",&state.filter_game,2);
        if(ImGui::SmallButton(state.newest?tr("Newest first","Сначала новые"):tr("Oldest first","Сначала старые")))state.newest=!state.newest;
        if(state.search[0] || state.filter_game){
            ImGui::SameLine();
            if(ImGui::SmallButton(tr("Clear filters","Сбросить фильтры"))){state.search[0]=0;state.filter_game=0;}
        }
        bool shown=false;
        const auto matches=[&](const std::string& value){return !state.search[0] || custom_jobs::ContainsName(value,state.search);};
        for(int offset=0;offset<static_cast<int>(state.library.size());++offset) {
            const int i=state.newest?static_cast<int>(state.library.size())-1-offset:offset;
            auto& saved=state.library[i];
            if(saved.archived!=archive) continue;
            const auto leg_matches=[&](const ConvoyJob& leg) {
                if(state.filter_game && state.filter_game!=(leg.job.american?2:1)) return false;
                return matches(saved.date) || matches(saved.details.description) || matches(leg.note) || matches(saved.details.title) || matches(leg.origin_label) || matches(leg.destination_label) ||
                       matches(leg.cargo_label) || matches(leg.job.origin) || matches(leg.job.destination) ||
                       matches(leg.job.cargo) || matches(leg.alternate);
            };
            if(saved.jobs.empty() ? (state.filter_game || !matches(saved.details.title)) :
               std::none_of(saved.jobs.begin(),saved.jobs.end(),leg_matches)) continue;
            ImGui::PushID(i);
            if(archive && state.library_mode!=0) {
                for(auto& leg:saved.jobs) {
                    if(!leg_matches(leg) || (state.library_mode==2 && !leg.favorite))continue;
                    shown=true;
                    ImGui::PushID(leg.id.c_str());
                    ImGui::Separator();
                    draw_leg(leg);
                    if(ImGui::Checkbox(tr("Favorite","В избранном"),&leg.favorite))PersistPlans();
                    ImGui::SameLine();
                    if(LogisticButton(tr("Add to draft","Добавить в черновик"),scale,
                        state.active<0 || state.library[state.active].jobs.size()<6)) {
                        auto copy=leg;
                        copy.id=ConvoyUuid();
                        if(state.active<0)BeginPlan();
                        auto& legs=state.library[state.active].jobs;
                        if(!legs.empty())AppendCopiedSchedule(copy,legs.back());
                        legs.push_back(std::move(copy));
                        choose(Section::Plan);
                        PersistPlans();
                        ImGui::PopID();ImGui::PopID();
                        return;
                    }
                    ImGui::PopID();
                }
                ImGui::PopID();
                continue;
            }
            shown=true;
            ImGui::Separator();
            ImGui::TextWrapped("%s · %s",saved.date.c_str(),saved.details.title.empty()?tr("Untitled","Без названия"):saved.details.title.c_str());
            ImGui::Text(tr("Legs: %zu","Рейсов: %zu"),saved.jobs.size());
            if(ActionButton(archive?tr("Repeat","Повторить"):tr("Open draft","Открыть черновик"),scale,0,true)) {
                if(archive) BeginPlan(saved);
                else {state.active=i;choose(Section::Plan);}
                ImGui::PopID();
                return;
            }
            ImGui::SameLine();
            if(LogisticButton(tr("Delete","Удалить"),scale)) state.delete_id=std::to_string(i);
            if(state.delete_id==std::to_string(i)) {
                ImGui::SameLine();
                if(LogisticButton(tr("Confirm deletion","Подтвердить удаление"),scale)) {
                    state.library.erase(state.library.begin()+i);
                    if(state.active==i)state.active=-1;
                    else if(state.active>i)--state.active;
                    state.delete_id.clear();
                    PersistPlans();
                    ImGui::PopID();
                    return;
                }
                ImGui::SameLine();
                if(ImGui::Button(tr("Cancel","Отмена")))state.delete_id.clear();
            }
            if(ImGui::TreeNode(tr("Details","Подробнее"))) {
                ImGui::TextWrapped("%s",saved.details.description.c_str());
                for(const auto& leg:saved.jobs) {
                    ImGui::Text("%s — %s",leg.start.c_str(),leg.end.c_str());
                    draw_leg(leg);
                    ImGui::TextWrapped("%s",leg.note.c_str());
                }
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
        if(!shown) ImGui::TextDisabled("%s",tr("No entries.","Записей пока нет."));
        return;
    }
    if(state.active<0) return;
    auto& plan=state.library[state.active];
    bool dirty=false;
    auto input=[&](const char* id,std::string& value,float width,int capacity,bool multiline=false) {
        std::vector<char> buffer(capacity);
        std::snprintf(buffer.data(),buffer.size(),"%s",value.c_str());
        ImGui::SetNextItemWidth(width*scale);
        const bool changed=multiline ?
            ImGui::InputTextMultiline(id,buffer.data(),buffer.size(),{width*scale,58*scale}) :
            ImGui::InputText(id,buffer.data(),buffer.size());
        if(changed) {value=buffer.data();dirty=true;}
    };
    if(plan.company.empty() && managed) {plan.company=state.managed_company;dirty=true;}
    if(managed) ImGui::TextWrapped("%s · %s",company->name.c_str(),plan.revision?tr("Editing","Редактирование"):tr("Draft","Черновик"));
    if(managed && plan.company!=state.managed_company && !plan.revision &&
        ImGui::Button(tr("Use selected VTC","Назначить выбранную ВТК"))) {
        plan.company=state.managed_company;
        dirty=true;
    }
    ImGui::TextUnformatted(tr("Name","Название конвоя"));
    input("##name",plan.details.title,790,481);
    ImGui::TextUnformatted(tr("Convoy date · Moscow time","Дата конвоя · МСК"));
    auto numericPart=[&](std::string& field,int length,float width){
        input("##value",field,width,length+1);
        if(ImGui::IsItemDeactivated() && length==2 && field.size()==1 && field[0]>='0' && field[0]<='9'){
            field="0"+field;
            dirty=true;
        }
    };
    // Each group has one row for labels and one for the controls.
    const auto fieldWidth=[&](const char* label){return std::max(66*scale,ImGui::CalcTextSize(label).x);};
    auto parts=[&](std::string& value,char separator,int column,const std::vector<std::pair<float,int>>& fields){
        size_t position=0;
        std::string joined;
        const int first=column;
        for(const auto& [width,length]:fields){
            const auto next=value.find(separator,position);
            std::string field=value.substr(position,next-position);
            position=next==std::string::npos?value.size():next+1;
            ImGui::TableSetColumnIndex(column);
            ImGui::PushID(column++);
            numericPart(field,length,width/scale);
            ImGui::PopID();
            if(column>first+1)joined+=separator;
            joined+=field;
        }
        if(joined.find_first_not_of(separator)==std::string::npos)joined.clear();
        value=joined;
    };
    if(ImGui::BeginTable("convoy-date",5,ImGuiTableFlags_SizingFixedFit)){
        const char* labels[]={tr("Day","День"),tr("Month","Месяц"),tr("Year","Год")};
        const char* today=tr("Today","Сегодня");
        const char* tomorrow=tr("Tomorrow","Завтра");
        for(auto label:labels)ImGui::TableSetupColumn("",ImGuiTableColumnFlags_WidthFixed,fieldWidth(label));
        for(auto label:{today,tomorrow})
            ImGui::TableSetupColumn("",ImGuiTableColumnFlags_WidthFixed,ImGui::CalcTextSize(label).x+2*ImGui::GetStyle().FramePadding.x+2);
        ImGui::TableNextRow();
        for(int i=0;i<3;i++){ImGui::TableSetColumnIndex(i);ImGui::TextUnformatted(labels[i]);}
        ImGui::TableNextRow();
        parts(plan.date,'.',0,{{fieldWidth(labels[0]),2},{fieldWidth(labels[1]),2},{fieldWidth(labels[2]),4}});
        ImGui::TableSetColumnIndex(3);
        if(ImGui::Button(today)){plan.date=PlanDate();dirty=true;}
        ImGui::TableSetColumnIndex(4);
        if(ImGui::Button(tomorrow)){plan.date=PlanDate(1);dirty=true;}
        ImGui::EndTable();
    }
    ImGui::TextUnformatted(tr("General comment","Общий комментарий"));
    input("##description",plan.details.description,790,8001,true);
    std::string reason;
    if(!managed)reason=tr("Choose a VTC to publish.","Выберите ВТК для публикации.");
    else if(plan.company!=state.managed_company)reason=tr("Use selected VTC","Назначить выбранную ВТК");
    else if(plan.details.title.find_first_not_of(" \t\n\r")==std::string::npos)
        reason=tr("Enter a convoy name.","Введите название конвоя.");
    else if(MultiByteToWideChar(CP_UTF8,0,plan.details.title.c_str(),-1,nullptr,0)>121)
        reason=std::string(tr("Name","Название конвоя"))+" · "+tr("Maximum 120 characters.","Не более 120 символов.");
    else if(plan.jobs.empty())reason=tr("Add at least one leg.","Добавьте хотя бы один рейс.");
    const auto check_time=std::time(nullptr);
    auto pick=[&](int index) {
        state.picking_route=true;
        state.replace_leg=index;
        if(index<0 && !plan.jobs.empty()) {
            const auto& id=plan.jobs.back().job.destination;
            state.suggested_city=id.substr(id.rfind('.')+1);
        }
        state.page=State::Page::Manual;
    };
    for(int i=0;i<static_cast<int>(plan.jobs.size());++i) {
        auto& leg=plan.jobs[i];
        ImGui::PushID(leg.id.c_str());
        ImGui::Spacing();
        bool duplicate=false,remove=false;
        int move_to=-1;
        LogisticCard("timetable-leg",scale,[&]{
        ImGui::TextColored(ConvoyColor(ConvoyTone::Title),tr("Leg %d","Рейс №%d"),i+1);
        ImGui::SameLine();
        ImGui::BeginDisabled(i==0);
        if(ImGui::ArrowButton("move-up",ImGuiDir_Up))move_to=i-1;
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(i+1==static_cast<int>(plan.jobs.size()));
        if(ImGui::ArrowButton("move-down",ImGuiDir_Down))move_to=i+1;
        ImGui::EndDisabled();
        draw_leg(leg);
        ImGui::TextDisabled("%s",tr("Pickup point","Точка сбора"));
        const auto parked=convoy_point::truck.Snapshot();
        const bool can_save=parked && view.american==leg.job.american;
        ImGui::BeginDisabled(!can_save);
        if(ImGui::Button(leg.pickup.Valid()?tr("Update position","Обновить позицию"):tr("Save position","Сохранить позицию")) && can_save){
            leg.pickup=*parked;
            dirty=true;
        }
        ImGui::EndDisabled();
        if(!can_save)ImGui::TextDisabled("%s",tr("Stop the truck in the correct game first.","Остановите тягач в игре этого рейса."));
        if(leg.pickup.Valid()){
            ImGui::TextDisabled("X %.1f   Y %.1f   Z %.1f",leg.pickup.x,leg.pickup.y,leg.pickup.z);
            if(ImGui::Button(tr("Remove point","Убрать точку"))){leg.pickup={};dirty=true;}
            ImGui::TextWrapped("%s",tr("The point is shared when publishing. Check that the area is clear.",
                "При публикации точка передаётся водителям. Проверьте, что площадка свободна."));
        }
        TravelButton(leg,view,russian,0);
        ImGui::TextUnformatted(tr("Access · HH:MM MSK","Доступ · ЧЧ:ММ МСК"));
        // Keep the labels and inputs on shared baselines regardless of font scale.
        if(i>0 && leg.start.empty()){
            SetFollowingStart(leg,plan.jobs[i-1]);
            if(!leg.start.empty())dirty=true;
        }
        if(ImGui::BeginTable("leg-time",5,ImGuiTableFlags_SizingFixedFit)){
            const char* hours=tr("Hours","Часы");
            const char* minutes=tr("Minutes","Минуты");
            const float width=std::max({66*scale,ImGui::CalcTextSize(hours).x,ImGui::CalcTextSize(minutes).x,
                ImGui::CalcTextSize(tr("Starts","Начало")).x,ImGui::CalcTextSize(tr("Ends","Окончание")).x});
            for(int col=0;col<5;++col)
                ImGui::TableSetupColumn("",ImGuiTableColumnFlags_WidthFixed,col==2?16*scale:width);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);ImGui::TextUnformatted(tr("Starts","Начало"));
            ImGui::TableSetColumnIndex(3);ImGui::TextUnformatted(tr("Ends","Окончание"));
            ImGui::TableNextRow();
            for(int col:{0,1,3,4}){
                ImGui::TableSetColumnIndex(col);
                ImGui::TextUnformatted(col==0||col==3?hours:minutes);
            }
            ImGui::TableNextRow();
            parts(leg.start,':',0,{{width,2},{width,2}});
            parts(leg.end,':',3,{{width,2},{width,2}});
            ImGui::EndTable();
        }
        const auto legProblem=[&](const std::string& message){
            if(!reason.empty())return;
            char label[96]{};
            std::snprintf(label,sizeof(label),tr("Leg %d","Рейс №%d"),i+1);
            reason=std::string(label)+" · "+message;
        };
        const auto issue=CheckLegWindow(plan.date,leg.start,leg.end,check_time);
        if(issue==WindowIssue::Date){
            if(reason.empty())reason=tr("Check the date (DD.MM.YYYY).","Проверьте дату конвоя (ДД.ММ.ГГГГ).");
        }else if(issue==WindowIssue::Start || issue==WindowIssue::End){
            const auto part=issue==WindowIssue::Start?tr("Starts","Начало"):tr("Ends","Окончание");
            legProblem(std::string(part)+" · "+tr("Enter a valid time (00:00–23:59).","Введите время от 00:00 до 23:59."));
        }else if(issue==WindowIssue::Equal)legProblem(tr("Start and end times must differ.","Время начала и окончания должно различаться."));
        else if(issue==WindowIssue::Expired)legProblem(tr("The access window has ended.","Время доступа уже истекло. Измените дату или время окончания."));
        else if(issue==WindowIssue::TooLate)legProblem(tr("The leg must end within 14 days.","Рейс должен завершиться в пределах 14 дней по МСК."));
        else if(leg.end<leg.start) {ImGui::TextUnformatted(tr("Next day","Следующий день"));}
        const auto allowed=[&](const std::string& cargo) {
            custom_jobs::JobRequest req{view.session,custom_jobs::Market::Freight,leg.job.origin,cargo,leg.job.destination};
            req.all_cargos=leg.job.all_cargos;
            // Publishing a leg also supports drivers with a suitable owned trailer.
            return custom_jobs::ValidSelection(view.catalog,req,false);
        };
        if(view.scanned && (view.american!=leg.job.american || !allowed(leg.job.cargo) ||
           (!leg.alternate.empty() && !allowed(leg.alternate)))) {
            ImGui::TextWrapped("%s",tr("Check the route and cargo in this profile.","Проверьте базы и груз в этом профиле."));
            legProblem(tr("Check the route and cargo in this profile.","Проверьте базы и груз в этом профиле."));
        }
        if(leg.job.american!=plan.jobs.front().job.american) {
            ImGui::TextUnformatted(tr("Use one game per convoy.","Все рейсы должны быть из одной игры."));
            legProblem(tr("Use one game per convoy.","Все рейсы должны быть из одной игры."));
        }
        ImGui::TextUnformatted(tr("Alternative cargo","Второй груз"));
        const char* alternative=leg.alternate.empty()?tr("None","Без второго груза"):leg.alternate.c_str();
        for(const auto& cargo:view.catalog.cargos)if(cargo.id==leg.alternate)alternative=cargo.name.c_str();
        ImGui::SetNextItemWidth(350*scale);
        if(ImGui::BeginCombo("##alternate",alternative)) {
            if(ImGui::Selectable(tr("None","Без второго груза"),leg.alternate.empty())) {leg.alternate.clear();dirty=true;}
            for(const auto& cargo:view.catalog.cargos) {
                if(cargo.id==leg.job.cargo || !allowed(cargo.id))continue;
                ImGui::PushID(cargo.id.c_str());
                if(ImGui::Selectable(cargo.name.c_str(),cargo.id==leg.alternate)){leg.alternate=cargo.id;dirty=true;}
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        ImGui::TextUnformatted(tr("Leg comment","Комментарий к рейсу"));
        input("##note",leg.note,740,8001,true);
        if(ImGui::Button(tr("Change route","Изменить маршрут"))) pick(i);
        ImGui::SameLine();
        ImGui::BeginDisabled(plan.jobs.size()>=6);
        duplicate=ImGui::Button(tr("Duplicate","Дублировать")) && plan.jobs.size()<6;
        ImGui::EndDisabled();
        ImGui::SameLine();
        remove=ImGui::Button(tr("Remove leg","Убрать рейс"));
        ImGui::SameLine();
        if(ImGui::Checkbox(tr("Favorite","В избранное"),&leg.favorite)) dirty=true;
        });
        ImGui::PopID();
        if(move_to>=0){
            state.move_schedule_failed=!MoveScheduledLeg(plan.jobs,i,move_to);
            dirty|=!state.move_schedule_failed;
            break;
        }
        if(duplicate){
            auto copy=leg;
            copy.id=ConvoyUuid();
            copy.number=0;
            AppendCopiedSchedule(copy,plan.jobs.back());
            plan.jobs.push_back(std::move(copy));
            dirty=true;
            break;
        }
        if(remove) {
            plan.jobs.erase(plan.jobs.begin()+i);
            dirty=true;
            break;
        }
    }
    if(dirty){
        state.move_schedule_failed=false;
        PersistPlans();
    }
    if(state.move_schedule_failed)
        ImGui::TextWrapped("%s",tr("Set valid times for all legs. All legs must start on the convoy date.",
                                    "Укажите время каждого рейса. Все рейсы должны начинаться в дату конвоя."));
    if(plan.jobs.size()<6) {
        if(LogisticButton(tr("Add next leg","Добавить следующий рейс"),scale)) pick(-1);
        ImGui::SameLine();
        if(LogisticButton(tr("From library","Из библиотеки"),scale)) {
            state.library_mode=1;
            choose(Section::Library);
        }
    }
    if(reason.empty() && state.save_failed)reason=tr("Local save failed.","Не удалось записать библиотеку на диск.");
    if(reason.empty() && !view.scanned)reason=tr("Read the loaded session to verify depots and cargo.","Для проверки баз и грузов считайте сессию в «Создать вручную».");
    if(reason.empty() && Busy())reason=tr("Contacting service…","Запрос к сервису…");
    if(!reason.empty()){
        ImGui::PushStyleColor(ImGuiCol_Text,ConvoyColor(ConvoyTone::Warning));
        ImGui::TextWrapped("%s",reason.c_str());
        ImGui::PopStyleColor();
    }
    if(LogisticButton(tr("Save draft","Сохранить черновик"),scale)) {
        PersistPlans();
        if(!state.save_failed){state.active=-1;choose(Section::Drafts);}
        return;
    }
    ImGui::SameLine();
    if(ActionButton(plan.revision?tr("Save changes","Сохранить изменения"):tr("Publish convoy","Опубликовать конвой"),
                    scale,0,reason.empty() && !dirty)) {

        StartLogistic(PublishSchedule(plan),State::Action::PublishConvoy);
    }
    if(!reason.empty())controls::Hint(reason.c_str());
}

inline void DrawManagedConvoys(const custom_jobs::View& view,float scale,bool russian) {
    const auto tr=[&](const char* en,const char* ru){return localization::Text(en,ru,russian);};
    const bool waiting=Busy();
    if(LogisticButton(tr("Back to logistician","Назад к кабинету логиста"),scale,!waiting)) {
        ResetManagedConvoys();
        state.logistic_error.reset();
        return;
    }
    if(state.editor) {
        auto& edit=*state.editor;
        LogisticCard("edit-convoy",scale,[&] {
            LogisticHeading(tr("Edit convoy","Редактирование конвоя"));
            ImGui::BeginDisabled(waiting);
            ImGui::TextUnformatted(tr("Convoy name","Название конвоя"));
            ImGui::SetNextItemWidth(std::min(560*scale,ImGui::GetContentRegionAvail().x));
            ImGui::InputText("##edited-title",edit.title,sizeof(edit.title));
            ImGui::TextUnformatted(tr("Access window · Moscow time","Время доступа · МСК"));
            ImGui::TextWrapped("%s",tr("Clear both times to open access immediately until the current expiry.",
                                       "Очистите время, чтобы открыть доступ сразу до текущей даты окончания."));
            DrawMoscowDateTimes(edit.start,edit.end,scale,russian);
            ImGui::TextUnformatted(tr("Description for drivers","Описание для водителей"));
            ImGui::InputTextMultiline("##edited-description",edit.description,sizeof(edit.description),
                                      {std::min(560*scale,ImGui::GetContentRegionAvail().x),86*scale});
            ImGui::EndDisabled();
            const auto window=MoscowAccessWindow(edit.start,edit.end);
            if(!window) ImGui::TextWrapped("%s",tr("Enter both dates and times. The end must be after the start.",
                                                  "Заполните обе даты и время. Окончание должно быть позже начала."));
            if(ActionButton(tr("Save changes","Сохранить изменения"),scale,0,!waiting && edit.title[0] && window))
                StartLogistic(EditConvoy(state.managed_company,edit.id,edit.title,edit.description,
                                         window==edit.original_window ? std::nullopt : window),State::Action::EditConvoy);
            ImGui::SameLine();
            if(LogisticButton(tr("Cancel","Отмена"),scale,!waiting)) {
                state.editor.reset();
                state.logistic_error.reset();
            }
        });
        return;
    }

    ImGui::SameLine();
    if(LogisticButton(tr("Refresh","Обновить"),scale,!waiting) ||
       (!waiting && (!state.managed_loaded || ImGui::GetTime()>=state.next_managed_refresh) && !state.logistic_error && state.closing_leg.empty() && state.closing_convoy.empty()))
        StartLogistic(ListConvoys(state.managed_company,true),State::Action::LoadManagedConvoys);
    if(state.managed_success==State::Action::EditConvoy)
        ImGui::TextUnformatted(tr("Changes saved.","Изменения сохранены."));
    if(state.managed_success==State::Action::CloseConvoy)
        ImGui::TextUnformatted(tr("Convoy closed.","Конвой закрыт."));
    if(state.managed_loaded && state.managed_convoys.empty())
        ImGui::TextUnformatted(tr("No active or scheduled convoys.","Нет активных или запланированных конвоев."));
    for(const auto& convoy:state.managed_convoys) {
        ImGui::Spacing();
        ImGui::PushID(convoy.id.c_str());
        LogisticCard("managed-convoy",scale,[&] {
            DrawConvoyDetails(convoy.details,russian);
            for(const auto& entry:convoy.jobs) {
                if(entry.number)ImGui::Text("%s %d · %s — %s",tr("Leg","Рейс"),entry.number,entry.start.c_str(),entry.end.c_str());
                if(entry.received>=0)ImGui::TextColored(ImVec4(.58f,.92f,.45f,1),tr("Received order: %d","Получили заказ: %d"),entry.received);
                if(entry.distance)ImGui::TextDisabled("%s%u %s",entry.distance<0?"~":"",custom_jobs::DisplayDistanceRounded(std::abs(entry.distance),entry.job.american),DistanceUnit(entry.job.american,russian));
                DrawConvoyRoute(view,entry.job,russian);
                if(!entry.note.empty())ImGui::TextWrapped("%s",entry.note.c_str());
                if(convoy.revision && convoy.jobs.size()>1) {
                    ImGui::PushID(entry.id.c_str());
                    if(state.closing_leg==entry.id) {
                        if(LogisticButton(tr("Confirm closing this leg","Подтвердить закрытие рейса"),scale,!waiting)) {
                            auto revised=convoy;
                            revised.jobs.erase(std::remove_if(revised.jobs.begin(),revised.jobs.end(),
                                [&](const auto& leg){return leg.id==entry.id;}),revised.jobs.end());
                            StartLogistic(PublishSchedule(revised),State::Action::EditConvoy);
                        }
                        ImGui::SameLine();
                        if(LogisticButton(tr("Cancel","Отмена"),scale,!waiting))state.closing_leg.clear();
                    } else if(LogisticButton(tr("Close leg","Закрыть рейс"),scale,!waiting)) {
                        state.closing_leg=entry.id;
                        state.closing_convoy.clear();
                    }
                    ImGui::PopID();
                }
            }
            if(LogisticButton(tr("Repeat","Повторить"),scale,!waiting)) {
                BeginPlan(convoy);
                state.managing_convoys=false;
            }
            ImGui::SameLine();
            if(state.closing_convoy==convoy.id) {
                ImGui::TextWrapped("%s",tr("Close this convoy? Drivers will no longer be able to receive its jobs.",
                                           "Закрыть конвой? Водители больше не смогут получить его заказы."));
                if(LogisticButton(tr("Confirm closure","Подтвердить закрытие"),scale,!waiting))
                    StartLogistic(CloseConvoy(state.managed_company,convoy.id),State::Action::CloseConvoy);
                ImGui::SameLine();
                if(LogisticButton(tr("Cancel","Отмена"),scale,!waiting)) state.closing_convoy.clear();
                return;
            }
            if(convoy.revision>0 && ActionButton(tr("Edit timetable","Редактировать рейсы"),scale,0,!waiting)) {
                BeginPlan(convoy,true);
                state.managing_convoys=false;
            }
            if(!convoy.revision && ActionButton(tr("Edit","Редактировать"),scale,0,!waiting)) {
                auto& edit=state.editor.emplace();
                edit.id=convoy.id;
                std::snprintf(edit.title,sizeof(edit.title),"%s",convoy.details.title.c_str());
                std::snprintf(edit.description,sizeof(edit.description),"%s",convoy.details.description.c_str());
                edit.start=MoscowDateTime::FromDisplay(convoy.details.starts_msk);
                edit.end=MoscowDateTime::FromDisplay(convoy.details.ends_msk);
                edit.original_window=MoscowAccessWindow(edit.start,edit.end);
                if(!edit.start.HasTime() && !edit.end.HasTime()) {
                    edit.start.SetDate(0);
                    edit.end=edit.start;
                }
                state.closing_convoy.clear();
                state.logistic_error.reset();
                state.managed_success=State::Action::None;
            }
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Text,ConvoyColor(ConvoyTone::Warning));
            if(LogisticButton(tr("Close convoy","Закрыть конвой"),scale,!waiting)) {
                state.closing_leg.clear();
                state.closing_convoy=convoy.id;
                state.logistic_error.reset();
                state.managed_success=State::Action::None;
            }
            ImGui::PopStyleColor();
        });
        ImGui::PopID();
    }
}


inline void DrawConvoyList(const custom_jobs::View& view,float scale,bool russian) {
    auto tr = [&](const char* en,const char* ru){return localization::Text(en,ru,russian);};
    if(state.preview) {
        if(ActionButton(tr("Back to convoys","К списку конвоев"),scale,0,!Busy() && !state.rechecked && !state.pending_receipt)) {
            state.preview.reset();
            state.replace=false;
            state.import_error.reset();
            state.creation_result.reset();
            state.next_convoy_refresh=0;
        }
        if(state.preview){
            DrawConvoyDetails(state.selected_convoy,russian);
            TravelButton(state.selected_leg,view,russian,state.selected_convoy.ends_unix,true);
        }
        return;
    }

    auto refresh=[&](bool companies) {
        state.next_convoy_refresh=ImGui::GetTime()+30;
        state.convoy_error.reset();
        if(companies ? ListCompanies() : ListConvoys(state.company_id))
            state.action=companies ? State::Action::ListCompanies : State::Action::ListConvoys;
        else state.convoy_error=Status::InvalidResponse;
    };
    const auto selected=std::find_if(state.companies.begin(),state.companies.end(),[](const auto& company){
        return company.id==state.company_id;
    });
    if(selected!=state.companies.end()&&selected->number>0){
        const auto key=selected->id+":"+std::to_string(selected->logo_version);
        if(!Busy()&&state.badge_key!=key&&LoadBadge(*selected)){
            state.badge_key=key;state.badge_pixels.clear();state.action=State::Action::Badge;
        }

    }
    ImGui::BeginDisabled(Busy() || state.companies.empty());
    ImGui::SetNextItemWidth(402*scale);
    if(ImGui::BeginCombo("##vtc",selected==state.companies.end() ?
                        tr("Choose a VTC","Выберите ВТК") : selected->name.c_str())) {
        for(const auto& company:state.companies) {
            ImGui::PushID(company.id.c_str());
            if(ImGui::Selectable(company.name.c_str(),company.id==state.company_id) && company.id!=state.company_id) {
                state.company_id=company.id;
                SelectCompany(company.number);
                state.convoys.clear();
                state.convoys_loaded=false;
                state.import_error.reset();
                state.next_convoy_refresh=0;
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if(LogisticButton(tr("Refresh","Обновить"),scale,!Busy()))refresh(true);
    else if(!Busy() && ImGui::GetTime()>=state.next_convoy_refresh) {
        if(!state.companies_loaded || state.company_id.empty()) refresh(true);
        else refresh(false);
    }
    if(selected!=state.companies.end()&&!selected->website.empty()){
        ImGui::SameLine();
        if(LogisticButton(tr("VTC page","Страница ВТК"),scale))OpenWebsite(selected->website);
    }
    if(state.convoy_error)ImGui::TextWrapped("%s",Message(*state.convoy_error,russian));
    if(state.companies_loaded && state.companies.empty())
        ImGui::TextUnformatted(tr("No VTCs available yet.","Доступных ВТК пока нет."));
    if(!state.company_id.empty() && state.convoys_loaded && state.convoys.empty())
        ImGui::TextUnformatted(tr("This VTC has no active convoys.","У этой ВТК нет активных конвоев."));
    for(const auto& convoy:state.convoys) {
        if(convoy.details.ends_unix && convoy.details.ends_unix<=std::time(nullptr))continue;
        ImGui::Dummy({0,5*scale});
        ImGui::PushID(convoy.id.c_str());
        if(convoy.revision){
            {controls::PrimaryFont weight;ImGui::TextWrapped("%s · %s",convoy.date.c_str(),convoy.details.title.c_str());}
            if(!convoy.details.description.empty())ImGui::TextWrapped("%s",convoy.details.description.c_str());
        }
        for(const auto& entry:convoy.jobs){
            if(entry.ends_unix && entry.ends_unix<=std::time(nullptr))continue;
            ImGui::PushID(entry.id.c_str());
            LogisticCard("convoy-card",scale,[&]{
                if(!convoy.revision)DrawConvoyDetails(convoy.details,russian);
                auto details=convoy.details;
                if(entry.number) {
                    details.starts_unix=entry.starts_unix;
                    details.ends_unix=entry.ends_unix;
                    details.starts_msk=convoy.date+" "+entry.start;
                    details.ends_msk=convoy.date+" "+entry.end;
                    if(entry.end<entry.start) {
                        MoscowDateTime next;
                        next.SetDate(0,static_cast<std::time_t>(entry.ends_unix));
                        details.ends_msk=std::string(next.day)+"."+next.month+"."+next.year+" "+entry.end;
                    }
                    details.description=entry.note;
                    details.title=std::string(tr("Leg ","Рейс №"))+std::to_string(entry.number);
                    DrawConvoyDetails(details,russian,false);
                    if(entry.starts_unix>std::time(nullptr)) {
                        const int minutes=static_cast<int>(entry.starts_unix-std::time(nullptr)+59)/60;
                        ImGui::TextColored(ConvoyColor(ConvoyTone::Warning),tr("Opens in %d h %d min","До открытия %d ч %d мин"),minutes/60,minutes%60);
                    } else ImGui::TextColored(ConvoyColor(ConvoyTone::Title),"%s",tr("Available","Доступен"));
                }
                if(state.received_leg==entry.id) ImGui::TextColored(ImVec4(.42f,.82f,1,1),"%s",tr("Added to market","Добавлен на рынок"));
                if(entry.distance) ImGui::TextColored(ConvoyColor(ConvoyTone::Time),"%s%u %s",entry.distance<0?"~":"",custom_jobs::DisplayDistanceRounded(std::abs(entry.distance),entry.job.american),DistanceUnit(entry.job.american,russian));
                const auto now=std::time(nullptr);
                if(entry.pickup.Valid() && entry.job.american==view.american &&
                   now<details.ends_unix){
                    TravelButton(entry,view,russian,details.ends_unix);
                }
                const auto variant=[&](bool alternate) {
                    Job job=entry.job;
                    if(alternate) job.cargo=entry.alternate;
                    DrawConvoyRoute(view,job,russian);
                    const auto action=alternate ? tr("Second cargo","Второй груз") : tr("Open job","Открыть рейс");
                    const bool future=entry.starts_unix>now;
                    if(future?LogisticButton(action,scale,!Busy()):ActionButton(action,scale,0,!Busy())) {
                        state.preview=job;
                        state.alternate=alternate;
                        state.convoy_job_id=entry.id;
                        state.selected_convoy=details;
                        state.selected_leg=entry;
                        state.import_error.reset();
                        state.creation_result.reset();
                        state.replace=false;
                    }
                };
                variant(false);
                if(!entry.alternate.empty())variant(true);
            });
            ImGui::PopID();
        }
        ImGui::PopID();
    }
}

inline void DrawImport(const custom_jobs::View& view,float scale,bool russian,
                       const std::function<void()>& scan,const std::function<void()>& create) {
    const auto tr = [&](const char* en,const char* ru){return localization::Text(en,ru,russian);};
    if(state.page==State::Page::Convoys)DrawConvoyList(view,scale,russian);
    else DrawCodeSearch(scale,russian);
    const bool confirmed=std::exchange(state.rechecked,false);
    const bool waiting=Busy() || confirmed || state.pending_receipt!=0;
    if(Busy()) ImGui::TextUnformatted(tr("Contacting service…","Запрос к сервису…"));
    if(state.import_error) ImGui::TextWrapped("%s",Message(*state.import_error,russian));
    if(!state.preview) return;
    const auto* window_reason=state.page==State::Page::Convoys?ConvoyAvailability(state.selected_convoy,russian):nullptr;
    const bool within_window=!window_reason;

    const auto& job=*state.preview;
    const auto origin=FindDepot(view,job,job.origin), destination=FindDepot(view,job,job.destination);
    const auto cargo=std::find_if(view.catalog.cargos.begin(),view.catalog.cargos.end(),
                                 [&](const auto& entry){return entry.id==job.cargo;});
    const auto label = [&](const auto& entry,const auto& end,const std::string& id) {
        return entry==end || entry->name.empty() || view.american!=job.american ? id : entry->name;
    };
    ImGui::Spacing();
    LogisticCard("route-overview",scale,[&]{
    ImGui::TextDisabled("%s",job.american ? "ATS" : "ETS2");
    const auto origin_name=DepotLabel(origin,job.origin);
    const auto destination_name=DepotLabel(destination,job.destination);
    {controls::PrimaryFont weight;ImGui::TextWrapped("%s → %s",origin_name.c_str(),destination_name.c_str());}
    ImGui::PushStyleColor(ImGuiCol_Text,ConvoyColor(ConvoyTone::Time));
    ImGui::TextWrapped("%s %s",tr("Cargo:","Груз:"),label(cargo,view.catalog.cargos.end(),job.cargo).c_str());
    ImGui::PopStyleColor();
    if(job.delivery_time_x4) ImGui::TextUnformatted(tr("Delivery time ×4","Время на доставку ×4"));
    });
    if(view.american!=job.american) {
        ImGui::TextWrapped("%s",tr("This job is for the other game.","Этот заказ для другой игры."));
        return;
    }
    if(state.page==State::Page::Code && job.pickup.Valid()){
        ConvoyJob shared_point;
        shared_point.id="code:"+state.preview_code;
        shared_point.job.american=job.american;
        shared_point.pickup=job.pickup;
        TravelButton(shared_point,view,russian,job.pickup_expires_unix,true);
    }
    if(!view.supported || !view.creation_supported) {
        ImGui::TextWrapped("%s",tr("Job creation is unavailable for this game build.","Создание заказов недоступно для этой сборки игры."));
        return;
    }
    if(!view.scanned) {
        ImGui::TextWrapped("%s",tr("Read the loaded session to check the depots and your trailer.",
                                   "Считайте сессию, чтобы проверить базы и совместимость прицепа."));
        if(ActionButton(tr("Read loaded session","Считать загруженную сессию"),scale,0,!waiting)) scan();
        return;
    }

    if(!origin || !destination || cargo==view.catalog.cargos.end()){
        ImGui::TextWrapped("%s",tr("Job unavailable. A city, depot or cargo is missing.","Заказ недоступен. Отсутствует город, база или груз."));
        return;
    }
    CargoInfo(*cargo,view,russian);
    RouteSkillInfo(view,job.origin,job.destination,russian);
    if(job.delivery_time_x4 && !view.delivery_time_supported) {
        ImGui::TextWrapped("%s",tr("Extended delivery time is unavailable in this build.","Эта сборка игры не поддерживает увеличение срока доставки."));
        return;
    }
    using custom_jobs::Market;
    const bool from_convoy=state.page==State::Page::Convoys;
    custom_jobs::JobRequest freight{view.session,Market::Freight,job.origin,job.cargo,job.destination,from_convoy || state.replace};
    freight.all_cargos=job.all_cargos;
    freight.delivery_time_x4=job.delivery_time_x4;
    auto owned=freight;
    owned.market=Market::OwnedTrailer;
    owned.allow_replace=false;
    owned.all_cargos=false;

    const bool freight_ready=custom_jobs::ValidSelection(view.catalog,freight);
    const bool owned_ready=view.owned_trailer_attached && view.trailer_cargos.Allows(job.cargo);
    const auto freight_reason=cargo->freight_trailer_unavailable?
        tr("No Freight Market trailer fits this cargo.","На рынке грузоперевозок нет подходящего прицепа для этого груза."):
        tr("The local depots cannot send or receive this cargo on the Freight Market.",
           "На рынке грузоперевозок эти базы не могут отправить или принять этот груз.");
    if(!freight_ready)
        ImGui::TextWrapped("%s",freight_reason);
    if(freight_ready && from_convoy)
        ImGui::TextWrapped("%s",tr("One existing offer may be replaced automatically.","Одно существующее предложение может быть заменено автоматически."));
    else if(freight_ready && state.replace)
        ImGui::TextWrapped("%s",tr("Adding to the Freight Market requires replacing one offer at the origin.",
                                   "Для добавления на рынок грузоперевозок потребуется заменить одно предложение на базе отправления."));

    ImGui::Spacing();
    auto import_button=[&](const char* caption,Market market,bool available) {
        if(ActionButton(caption,scale,385,!waiting && available && within_window)) {
            state.import_error.reset();
            state.creation_result.reset();
            if(state.page==State::Page::Convoys ? LookupConvoyJob(state.convoy_job_id,state.alternate) : Lookup(state.preview_code)) {
                state.import_market=market;
                state.action=State::Action::Import;
            } else state.import_error=Status::InvalidResponse;
        }
        if(window_reason)controls::Hint(window_reason);
        else if(waiting)controls::Hint(tr("Contacting service…","Запрос к сервису…"));
        else if(!available){
            if(market==Market::Freight)controls::Hint(freight_reason);
            else if(!view.owned_trailer_attached)controls::Hint(tr("Attach your own trailer to add this job to its cargo market.","Подцепите свой прицеп, чтобы добавить заказ на биржу грузов."));
            else if(view.trailer_cargos.status!=custom_jobs::TrailerCargoStatus::Ready)controls::Hint(tr("Trailer compatibility has not been determined.","Не удалось определить совместимость груза с прицепом."));
            else controls::Hint(tr("This cargo does not fit the attached trailer.","Этот груз не подходит для подключённого прицепа."));
        }
    };
    import_button(!from_convoy && state.replace ? tr("Replace and add to Freight Market","Заменить и добавить в грузоперевозки")
                                : tr("Add to Freight Market","Добавить в грузоперевозки"),Market::Freight,freight_ready);
    {
        controls::PrimaryFont weight;
        const float needed=std::max(385*scale,ImGui::CalcTextSize(tr("Add to Cargo Market","Добавить на биржу грузов")).x+26*scale);
        if(ImGui::GetContentRegionAvail().x>ImGui::GetItemRectSize().x+needed+ImGui::GetStyle().ItemSpacing.x)ImGui::SameLine();
    }
    import_button(tr("Add to Cargo Market","Добавить на биржу грузов"),Market::OwnedTrailer,owned_ready);
    if(!view.owned_trailer_attached)
        ImGui::TextWrapped("%s",tr("Attach your own trailer to add this job to its cargo market.",
                                   "Подцепите свой прицеп, чтобы добавить заказ на биржу грузов."));
    else if(view.trailer_cargos.status!=custom_jobs::TrailerCargoStatus::Ready) {
        ImGui::TextWrapped("%s",tr("Trailer compatibility has not been determined.","Не удалось определить совместимость груза с прицепом."));
        ImGui::BeginDisabled(waiting);
        if(ImGui::SmallButton(tr("Check trailer again","Проверить прицеп ещё раз"))) custom_jobs::RefreshTrailerCargos();
        ImGui::EndDisabled();
    } else if(!owned_ready)
        ImGui::TextWrapped("%s",tr("This cargo does not fit the attached trailer.","Этот груз не подходит для подключённого прицепа."));

    if(confirmed && (state.import_market==Market::OwnedTrailer ? owned_ready : freight_ready)) {
        auto& request=state.import_market==Market::OwnedTrailer ? owned : freight;
        request.receipt=++state.next_receipt;
        if(custom_jobs::QueueCreation(request)) {
            state.pending_receipt=request.receipt;
            create();
        } else state.import_error=Status::InvalidResponse;
    }
    if(state.creation_result) ImGui::TextWrapped("%s",custom_jobs::CreationMessage(*state.creation_result,russian).c_str());
}
}

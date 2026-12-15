#pragma once
#include <charconv>
#include <cstdio>
#include <ctime>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace shared_jobs {
struct MoscowDateTime {
    char day[3]{}, month[3]{}, year[5]{}, hour[3]{}, minute[3]{};

    bool HasTime() const { return hour[0] || minute[0]; }
    void ClearTime() { hour[0]=minute[0]='\0'; }

    static MoscowDateTime FromDisplay(std::string_view text) {
        MoscowDateTime value;
        if(text.size()!=16 || text[2]!='.' || text[5]!='.' || text[10]!=' ' || text[13]!=':') return value;
        text.copy(value.day,2,0);
        text.copy(value.month,2,3);
        text.copy(value.year,4,6);
        text.copy(value.hour,2,11);
        text.copy(value.minute,2,14);
        return value;
    }

    void SetDate(int daysFromToday, std::time_t now = std::time(nullptr)) {
        // Moscow uses UTC+3 for the scheduling dates accepted by the service.
        const auto moscow = now + 3*3600 + daysFromToday*86400;
        std::tm date{};
        if(gmtime_s(&date,&moscow)!=0) return;
        std::snprintf(day,sizeof(day),"%02d",date.tm_mday);
        std::snprintf(month,sizeof(month),"%02d",date.tm_mon+1);
        std::snprintf(year,sizeof(year),"%04d",date.tm_year+1900);
    }

    // An empty value means no schedule. A missing optional means invalid input.
    std::optional<std::string> ApiValue() const {
        if(!day[0] && !month[0] && !year[0] && !hour[0] && !minute[0]) return std::string{};
        const auto parse=[](std::string_view input) {
            int value=-1;
            const auto result=std::from_chars(input.data(),input.data()+input.size(),value);
            return result.ec==std::errc{} && result.ptr==input.data()+input.size() ? value : -1;
        };
        const int y=parse(year), m=parse(month), d=parse(day), h=parse(hour), min=parse(minute);
        if(y<1000 || m<1 || m>12 || d<1 || h<0 || h>23 || min<0 || min>59) return {};
        constexpr int days[]={31,28,31,30,31,30,31,31,30,31,30,31};
        const bool leap=y%4==0 && (y%100!=0 || y%400==0);
        if(d>days[m-1]+(m==2 && leap)) return {};
        char formatted[17]{};
        std::snprintf(formatted,sizeof(formatted),"%04d-%02d-%02dT%02d:%02d",y,m,d,h,min);
        return std::string(formatted);
    }
};

inline std::optional<std::pair<std::string,std::string>> LegWindow(
    const std::string& date,const std::string& start,const std::string& end) {
    auto from=MoscowDateTime::FromDisplay(date+" "+start).ApiValue();
    auto until=MoscowDateTime::FromDisplay(date+" "+end).ApiValue();
    if(!from || !until || from->empty() || until->empty() || *from==*until) return {};
    if(*until<*from) {
        auto next=MoscowDateTime::FromDisplay(date+" "+end);
        std::tm day{};
        day.tm_year=std::atoi(next.year)-1900;
        day.tm_mon=std::atoi(next.month)-1;
        day.tm_mday=std::atoi(next.day);
        const auto midnight=_mkgmtime(&day);
        if(midnight<0) return {};
        next.SetDate(1,midnight);
        until=next.ApiValue();
        if(!until) return {};
    }
    return std::make_pair(*from,*until);
}

inline std::optional<int> ScheduleMinutes(std::string_view time){
    if(time.size()!=5 || time[2]!=':')return {};
    for(int i:{0,1,3,4})if(time[i]<'0' || time[i]>'9')return {};
    const int hours=(time[0]-'0')*10+time[1]-'0', minutes=(time[3]-'0')*10+time[4]-'0';
    if(hours>23 || minutes>59)return {};
    return hours*60+minutes;
}
inline std::string ScheduleTime(int minutes){
    minutes%=1440;
    char text[6]{};
    std::snprintf(text,sizeof(text),"%02d:%02d",minutes/60,minutes%60);
    return text;
}
template<class Leg>
void SetFollowingStart(Leg& next,const Leg& previous){
    const auto start=ScheduleMinutes(previous.start),end=ScheduleMinutes(previous.end);
    if(start && end && *end>*start)next.start=previous.end;
}
template<class Leg>
void AppendCopiedSchedule(Leg& copy,const Leg& previous){
    const auto start=ScheduleMinutes(copy.start),end=ScheduleMinutes(copy.end);
    copy.start.clear();
    copy.end.clear();
    SetFollowingStart(copy,previous);
    const auto anchor=ScheduleMinutes(copy.start);
    if(anchor && start && end && *start!=*end)
        copy.end=ScheduleTime(*anchor+(*end-*start+1440)%1440);
}
template<class Leg>
bool MoveScheduledLeg(std::vector<Leg>& legs,std::size_t from,std::size_t to){
    if(from>=legs.size() || to>=legs.size() || from==to)return false;
    auto updated=legs;
    std::swap(updated[from],updated[to]);
    const auto anchor=ScheduleMinutes(legs.front().start);
    if(!anchor)return false;
    int cursor=*anchor;
    for(auto& leg:updated){
        const auto start=ScheduleMinutes(leg.start),end=ScheduleMinutes(leg.end);
        if(!start || !end || *start==*end || cursor>=1440)return false;
        int duration=*end-*start;
        if(duration<0)duration+=1440;
        leg.start=ScheduleTime(cursor);
        cursor+=duration;
        leg.end=ScheduleTime(cursor);
    }
    legs.swap(updated);
    return true;
}
enum class WindowIssue { None, Date, Start, End, Equal, Expired, TooLate };
inline WindowIssue CheckLegWindow(const std::string& date,const std::string& start,const std::string& end,
                                  std::time_t now=std::time(nullptr)){
    const auto valid=[&](const std::string& time){
        auto value=MoscowDateTime::FromDisplay(date+" "+time).ApiValue();
        return value && !value->empty();
    };
    if(!valid("00:00"))return WindowIssue::Date;
    if(!valid(start))return WindowIssue::Start;
    if(!valid(end))return WindowIssue::End;
    if(start==end)return WindowIssue::Equal;
    const auto window=LegWindow(date,start,end);
    if(!window)return WindowIssue::Date;
    std::tm moscow{};
    const auto local=now+3*3600;
    gmtime_s(&moscow,&local);
    char current[17]{};
    std::strftime(current,sizeof(current),"%Y-%m-%dT%H:%M",&moscow);
    if(window->second<=current)return WindowIssue::Expired;
    MoscowDateTime limit;
    limit.SetDate(15,now);
    std::snprintf(limit.hour,sizeof(limit.hour),"00");
    std::snprintf(limit.minute,sizeof(limit.minute),"00");
    return window->second>=limit.ApiValue().value() ? WindowIssue::TooLate : WindowIssue::None;
}

inline std::optional<std::pair<std::string,std::string>> MoscowAccessWindow(
    const MoscowDateTime& start,const MoscowDateTime& end) {
    if(!start.HasTime() && !end.HasTime()) return std::pair<std::string,std::string>{};
    auto from=start.ApiValue(),until=end.ApiValue();
    if(!from || !until || from->empty() || *until<=*from) return {};
    return std::make_pair(std::move(*from),std::move(*until));
}
}

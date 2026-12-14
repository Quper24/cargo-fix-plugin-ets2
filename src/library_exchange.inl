// Included from shared_jobs.cpp alongside the existing local schedule codec.
#include <unordered_map>
namespace {
namespace fs=std::filesystem;
constexpr std::uintmax_t exchangeLimit=64ull*1024*1024;
bool CleanText(const std::string& value,size_t limit){
    return value.size()<=limit && value.find('\0')==std::string::npos;
}
bool Portable(const Convoy& p){
    if(p.jobs.size()>6 || (p.archived && p.jobs.empty()) ||
       !CleanText(p.details.title,480)||!CleanText(p.details.description,8000)||
       !CleanText(p.date,10)||p.date.find_first_not_of("0123456789.")!=std::string::npos)return false;
    std::unordered_set<std::string> ids;
    for(const auto& l:p.jobs){
        if(!ids.insert(l.id).second||(!l.alternate.empty()&&!ValidId(l.alternate)) ||
           !CleanText(l.note,8000)||!CleanText(l.origin_label,4096)||!CleanText(l.destination_label,4096)||
           !CleanText(l.cargo_label,4096))return false;
        for(const auto* time:{&l.start,&l.end})
            if(time->size()>5 || time->find_first_not_of("0123456789:")!=std::string::npos)return false;
    }
    return true;
}
void Unbind(Convoy& p){
    p.company.clear();
    p.revision=0;
    for(auto& leg:p.jobs){
        leg.received=-1;
        leg.starts_unix=leg.ends_unix=0;
        leg.number=0;
    }
}
std::string ContentKey(Convoy p){
    Unbind(p);
    p.id.clear();p.source_id.clear();
    for(auto& l:p.jobs){
        l.id.clear();l.origin_label.clear();l.destination_label.clear();l.cargo_label.clear();
        // Keep the receiver's personal favorite flag when merging identical data.
        l.favorite=false;
    }
    return winrt::to_string(EncodeSchedule(p,true).Stringify());
}
fs::path LocalLibrary(){return settings.parent_path()/L"CargoControlConvoys.json";}
fs::path BackupDir(){return settings.parent_path()/L"CargoControlBackups";}
bool SnapshotLibrary(const std::vector<Convoy>& current){
    fs::create_directories(BackupDir());
    SYSTEMTIME now{};GetLocalTime(&now);
    wchar_t time[64]{};
    swprintf_s(time,L"Library_%04u-%02u-%02u_%02u-%02u-%02u_",now.wYear,now.wMonth,now.wDay,now.wHour,now.wMinute,now.wSecond);
    const auto uuid=NewUuid();
    if(uuid.empty())return false;
    const auto dest=BackupDir()/(std::wstring(time)+winrt::to_hstring(uuid.substr(0,8)).c_str()+L".json");
    if(!fs::exists(LocalLibrary()) && (!current.empty() || !SaveConvoyLibrary({})))return false;

    std::vector<Convoy> disk;
    if(!ReadLibraryFile(LocalLibrary(),disk)||disk.size()!=current.size())return false;
    for(size_t i=0;i<disk.size();++i)
        if(EncodeSchedule(disk[i],true).Stringify()!=EncodeSchedule(current[i],true).Stringify())return false;
    if(!CopyFileW(LocalLibrary().c_str(),dest.c_str(),TRUE))return false;
    fs::last_write_time(dest,fs::file_time_type::clock::now());
    return true;
}
bool CommitLibrary(std::vector<Convoy>& current,std::vector<Convoy> next){
    if(settings.empty()||!SnapshotLibrary(current)||!SaveConvoyLibrary(next))return false;
    current.swap(next);
    auto files=LibraryBackups();
    for(size_t i=10;i<files.size();++i){
        std::error_code ec;
        fs::remove(files[i],ec);
    }
    return true;
}
}
std::vector<std::filesystem::path> LibraryBackups(){
    std::vector<fs::path> paths;
    try{
        if(settings.empty()||!fs::exists(BackupDir()))return {};
        for(const auto& entry:fs::directory_iterator(BackupDir())){
            const auto name=entry.path().filename().wstring();
            if(name.size()!=41 || name.substr(0,8)!=L"Library_"||entry.path().extension()!=L".json" ||
               name.substr(28,8).find_first_not_of(L"0123456789abcdefABCDEF")!=std::wstring::npos||entry.is_symlink()||!entry.is_regular_file())continue;
            paths.push_back(entry.path());
        }
        std::sort(paths.begin(),paths.end(),[](const auto& a,const auto& b){return fs::last_write_time(a)>fs::last_write_time(b);});
        return paths;
    }catch(...){return {};}
}
bool RestoreLibrary(std::vector<Convoy>& current,const fs::path& path){
    try{
        JsonApartment runtime;
        auto files=LibraryBackups();
        std::vector<Convoy> restored;
        return std::find(files.begin(),files.end(),path)!=files.end() && ReadLibraryFile(path,restored) &&
               CommitLibrary(current,std::move(restored));
    }catch(...){return false;}
}
std::string LibraryFileName(const fs::path& path){return winrt::to_string(path.filename().wstring());}
bool ExportLibrary(const fs::path& file,const std::vector<Convoy>& plans,bool drafts,bool coordinates){
    fs::path temp;
    try{
        if(_wcsicmp(file.extension().c_str(),L".cclib")!=0)return false;
        JsonApartment runtime;
        JsonObject root;
        PutText(root,L"format","CargoControl.Library");
        root.SetNamedValue(L"version",JsonValue::CreateNumberValue(1));
        JsonArray rows;
        for(auto p:plans){
            if(!drafts&&!p.archived)continue;
            Unbind(p);
            if(!coordinates)for(auto& l:p.jobs)l.pickup={};
            auto row=EncodeSchedule(p,true);
            if(!Portable(DecodePlan(row,true)))return false;
            rows.Append(row);
        }
        if(!rows.Size())return false;
        root.SetNamedValue(L"plans",rows);
        const auto bytes=winrt::to_string(root.Stringify());
        if(bytes.size()>exchangeLimit)return false;
        const auto token=NewUuid();
        if(token.empty())return false;
        temp=file.parent_path()/(std::wstring(L"cc-")+winrt::to_hstring(token.substr(0,12)).c_str()+L".tmp");
        std::ofstream out(temp,std::ios::binary|std::ios::trunc);
        out<<bytes;out.close();
        if(out&&MoveFileExW(temp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return true;
        DeleteFileW(temp.c_str());
    }catch(...){if(!temp.empty())DeleteFileW(temp.c_str());}
    return false;
}
bool PreviewLibrary(const fs::path& file,const std::vector<Convoy>& current,LibraryPreview& result){
    result={};
    try{
        if(_wcsicmp(file.extension().c_str(),L".cclib")!=0||!fs::is_regular_file(file))return false;
        const auto size=fs::file_size(file);
        if(!size||size>exchangeLimit)return false;
        JsonApartment runtime;
        std::ifstream in(file,std::ios::binary);
        std::string bytes(static_cast<size_t>(size),'\0');
        if(!in.read(bytes.data(),static_cast<std::streamsize>(size)) || in.peek()!=EOF)return false;
        const auto root=JsonObject::Parse(winrt::to_hstring(bytes));
        if(root.GetNamedString(L"format")!=L"CargoControl.Library"||root.GetNamedNumber(L"version")!=1)return false;
        const auto rows=root.GetNamedArray(L"plans");
        if(!rows.Size())return false;
        LibraryPreview preview;
        std::unordered_set<std::string> content,ids,legs;
        // Compare an ordered subset only within a matching schedule. A shared
        // route in a different convoy is still needed for that convoy.
        std::unordered_multimap<std::string,std::vector<std::string>> schedules;
        auto remember=[&](const Convoy& p){
            if(!content.insert(ContentKey(p)).second)return false;
            if(p.jobs.empty())return true;
            Convoy header=p;header.jobs.clear();
            const auto group=ContentKey(header);
            std::vector<std::string> keys;
            for(const auto& l:p.jobs){
                Convoy one;
                one.jobs.push_back(l);
                keys.push_back(ContentKey(one));
            }
            const auto range=schedules.equal_range(group);
            for(auto it=range.first;it!=range.second;++it){
                if(it->second.size()<=keys.size())continue;
                size_t match=0;
                for(const auto& leg:it->second)
                    if(leg==keys[match] && ++match==keys.size())return false;
            }
            schedules.emplace(group,std::move(keys));
            return true;
        };
        auto index=[&](const Convoy& p){
            ids.insert(p.id);
            if(!p.source_id.empty())ids.insert(p.source_id);
            for(const auto& l:p.jobs)legs.insert(l.id);
        };
        for(const auto& p:current){index(p);remember(p);}
        for(unsigned i=0;i<rows.Size();++i){
            Convoy p;
            try{
                p=DecodePlan(rows.GetObjectAt(i),true);
                if(!Portable(p)){++preview.invalid;continue;}
            }catch(const winrt::hresult_error&){++preview.invalid;continue;}
             catch(const std::invalid_argument&){++preview.invalid;continue;}
            if(!remember(p)){
                ++preview.duplicates;preview.duplicate_legs+=p.jobs.size();continue;
            }
            const bool conflict=ids.count(p.id)||ids.count(p.source_id)||
                std::any_of(p.jobs.begin(),p.jobs.end(),[&](const auto& l){return legs.count(l.id)!=0;});
            index(p);
            Unbind(p);
            if(p.source_id.empty())p.source_id=p.id;
            p.id=NewUuid();
            if(p.id.empty())return false;
            for(auto& l:p.jobs){l.id=NewUuid();if(l.id.empty())return false;}
            (conflict?preview.conflicts:preview.additions).push_back(std::move(p));
        }
        result=std::move(preview);
        return true;
    }catch(...){return false;}
}
bool MergeLibrary(std::vector<Convoy>& current,const LibraryPreview& preview,bool copies){
    try{
        JsonApartment runtime;
        auto next=current;
        std::unordered_set<std::string> keys;
        for(const auto& p:current)keys.insert(ContentKey(p));
        for(auto group:{&preview.additions,&preview.conflicts}){
            if(group==&preview.conflicts&&!copies)continue;
            for(const auto& p:*group)if(keys.insert(ContentKey(p)).second)next.push_back(p);
        }
        return next.size()>current.size() && CommitLibrary(current,std::move(next));
    }catch(...){return false;}
}

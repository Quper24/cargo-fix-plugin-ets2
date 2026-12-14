// Owned by the overlay. File selection runs on the game's window thread.
struct ExchangeUI {
    enum class Mode { Home,Export,Import,Backups };
    Mode mode=Mode::Home;
    bool pick=false,posted=false,failed=false,drafts=false,coordinates=true;
    std::filesystem::path file,restore;
    std::vector<std::filesystem::path> backups;
    std::vector<unsigned> selection;
    LibraryPreview preview;
    std::vector<unsigned char> copies;
    std::string message;
    bool error=false;
};
inline ExchangeUI exchangeUI;
inline size_t CountLegs(const std::vector<Convoy>& plans){
    size_t n=0;
    for(const auto& p:plans)n+=p.jobs.size();
    return n;
}
inline void LibraryTransfer(float scale,bool russian){
    auto tr=[&](const char* en,const char* ru){return localization::Text(en,ru,russian);};
    auto& x=exchangeUI;
    using Mode=ExchangeUI::Mode;
    auto& library=state.library;
    const auto fail=[&](const char* reason){x.error=true;x.message=reason;};
    const auto done=[&](const char* message){x={};x.message=message;state.delete_id.clear();};
    const auto count=CountLegs(library);
    const auto stats=[&](size_t plans,size_t legs){
        ImGui::Text(tr("Convoys: %zu   ·   Legs: %zu","Конвоев: %zu   ·   Рейсов: %zu"),plans,legs);
    };
    const auto title=[&](const Convoy& p){return p.details.title.empty()?tr("Untitled","Без названия"):p.details.title.c_str();};
    const auto full=[](const Convoy& p){return (1u<<std::min<size_t>(6,p.jobs.size()))-1u;};
    auto select=[&](int mode){
        x.selection.assign(library.size(),0);
        for(size_t i=0;i<library.size();++i){
            const auto& p=library[i];
            if(!p.archived&&!x.drafts)continue;
            if(mode==1)x.selection[i]=p.jobs.empty()?64:full(p);
            if(mode==2)for(size_t j=0;j<p.jobs.size()&&j<6;++j)
                if(p.jobs[j].favorite)x.selection[i]|=1u<<j;
        }
    };
    auto selected=[&]{
        std::vector<Convoy> out;
        for(size_t i=0;i<library.size()&&i<x.selection.size();++i){
            if(!x.selection[i]||(!library[i].archived&&!x.drafts))continue;
            auto p=library[i];
            if(!p.jobs.empty() && x.selection[i]!=full(p)){
                auto jobs=std::move(p.jobs);
                p.jobs.clear();
                for(size_t j=0;j<jobs.size()&&j<6;++j)
                    if(x.selection[i]&(1u<<j))p.jobs.push_back(std::move(jobs[j]));
            }
            out.push_back(std::move(p));
        }
        return out;
    };
    if(x.failed){x.failed=false;fail(tr("Could not open the file dialog.","Не удалось открыть окно выбора файла."));}
    if(!x.file.empty()){
        auto file=std::exchange(x.file,std::filesystem::path{});
        x.message.clear();
        if(x.mode==Mode::Export){
            if(ExportLibrary(file,selected(),x.drafts,x.coordinates)){
                done(tr("Library exported","Библиотека сохранена"));
                x.message+=" · "+LibraryFileName(file);
            }else fail(tr("Could not save .cclib. Check the file extension and folder permissions.","Не удалось сохранить .cclib. Проверьте расширение файла и права на папку."));
        }else if(PreviewLibrary(file,library,x.preview)){
            x.mode=Mode::Import;
            x.copies.assign(x.preview.conflicts.size(),0);
            x.message=LibraryFileName(file);x.error=false;
        }else fail(tr("Invalid or unsupported .cclib file. The library is unchanged.","Файл .cclib повреждён или не поддерживается. Библиотека не изменена."));
    }
    if(!x.message.empty()){
        if(x.error)ImGui::PushStyleColor(ImGuiCol_Text,controls::MissingSkillColor());
        ImGui::TextWrapped("%s",x.message.c_str());
        if(x.error)ImGui::PopStyleColor();
    }
    if(x.pick)return;
    if(state.save_failed && x.mode!=Mode::Home){x={};return;}
    if(x.mode==Mode::Home){
        ImGui::BeginDisabled(state.save_failed);
        if(LogisticButton(tr("Import library","Импорт библиотеки"),scale)){x={};x.pick=true;}
        ImGui::SameLine();
        if(LogisticButton(tr("Export library","Экспорт библиотеки"),scale,!library.empty())){
            x={};x.mode=Mode::Export;select(1);
        }
        ImGui::SameLine();
        if(LogisticButton(tr("Backups","Резервные копии"),scale)){
            x={};x.mode=Mode::Backups;x.backups=LibraryBackups();
        }
        ImGui::EndDisabled();
        ImGui::Separator();
        return;
    }
    if(LogisticButton(tr("Back to library","К библиотеке"),scale)){x={};return;}
    ImGui::SameLine();
    LogisticHeading(x.mode==Mode::Export?tr("Export library","Экспорт библиотеки"):
        x.mode==Mode::Import?tr("Import preview","Проверка перед импортом"):tr("Backups","Резервные копии"));
    if(x.mode==Mode::Export){
        if(x.selection.size()!=library.size())select(1);
        if(ImGui::Checkbox(tr("Include drafts","Включить черновики"),&x.drafts)){
            for(size_t i=0;i<library.size();++i)if(!library[i].archived)
                x.selection[i]=x.drafts?(library[i].jobs.empty()?64:full(library[i])):0;
        }
        ImGui::SameLine();
        ImGui::Checkbox(tr("Include pickup coordinates","Передать координаты точек сбора"),&x.coordinates);
        if(ImGui::Button(tr("Select all","Выбрать всё")))select(1);
        ImGui::SameLine();
        if(ImGui::Button(tr("Favorites only","Только избранные")))select(2);
        ImGui::SameLine();
        if(ImGui::Button(tr("Clear selection","Снять выделение")))select(0);
        ImGui::BeginChild("export-list",{0,300*scale},ImGuiChildFlags_Borders);
        for(size_t i=0;i<library.size();++i){
            const auto& p=library[i];
            if(!p.archived&&!x.drafts)continue;
            ImGui::PushID(static_cast<int>(i));
            auto& mask=x.selection[i];
            const unsigned all=p.jobs.empty()?64:full(p);
            bool entire=mask==all;
            if(mask&&!entire)ImGui::PushItemFlag(ImGuiItemFlags_MixedValue,true);
            const bool hit=ImGui::Checkbox("##all",&entire);
            if(mask&&mask!=all)ImGui::PopItemFlag();
            if(hit)mask=entire?all:0;
            ImGui::SameLine();
            const bool expanded=ImGui::TreeNode("##plan","%s  ·  %s  ·  %zu %s",title(p),p.date.c_str(),p.jobs.size(),
                p.archived?"":tr("Draft","Черновик"));
            if(expanded){
                for(size_t j=0;j<p.jobs.size()&&j<6;++j){
                    ImGui::PushID(static_cast<int>(j));
                    const auto& l=p.jobs[j];
                    const unsigned bit=1u<<j;
                    bool chosen=(mask&bit)!=0;
                    if(ImGui::Checkbox("##leg",&chosen))mask^=bit;
                    ImGui::SameLine();
                    ImGui::TextWrapped("%s%zu. %s → %s  ·  %s",l.favorite?"* ":"",j+1,
                        (l.origin_label.empty()?l.job.origin:l.origin_label).c_str(),
                        (l.destination_label.empty()?l.job.destination:l.destination_label).c_str(),
                        (l.cargo_label.empty()?l.job.cargo:l.cargo_label).c_str());
                    ImGui::PopID();
                }
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
        ImGui::EndChild();
        size_t plans=0,legs=0;
        for(auto mask:x.selection){
            if(mask)++plans;
            for(unsigned bit=1;bit<64;bit<<=1)if(mask&bit)++legs;
        }
        stats(plans,legs);
        if(ActionButton(tr("Save .cclib","Сохранить .cclib"),scale,0,plans!=0))x.pick=true;
        return;
    }
    const auto saveError=tr("Could not back up or save the library. Reopen the game if the file changed.","Не удалось создать копию или сохранить библиотеку. Если файл изменился, перезапустите игру.");
    if(x.mode==Mode::Backups){
        if(x.backups.empty())ImGui::TextWrapped("%s",tr("A backup is created before merging or restoring.","Копия создаётся перед объединением или восстановлением."));
        for(const auto& path:x.backups){
            const auto name=path.filename().string();
            if(ImGui::Selectable(name.c_str(),path==x.restore))x.restore=path;
        }
        if(!x.restore.empty()){
            ImGui::TextWrapped("%s",tr("Restore replaces the local library. A backup of the current library will be saved first.",
                "Восстановление заменит локальную библиотеку. Перед этим сохранится копия текущей библиотеки."));
            if(ActionButton(tr("Confirm restore","Подтвердить восстановление"),scale,0,true)){
                if(RestoreLibrary(library,x.restore)){
                    state.active=state.replace_leg=-1;state.picking_route=false;state.suggested_city.clear();
                    done(tr("Library restored.","Библиотека восстановлена."));
                }else fail(saveError);
            }
        }
        return;
    }
    const auto& p=x.preview;
    ImGui::Text(tr("Local legs: %zu   ·   Duplicates: %zu   ·   Invalid convoys: %zu",
                   "Рейсов на ПК: %zu   ·   Дубликатов рейсов: %zu   ·   Повреждено конвоев: %zu"),count,p.duplicate_legs,p.invalid);
    size_t add=CountLegs(p.additions),plans=p.additions.size();
    if(!p.conflicts.empty())ImGui::TextWrapped("%s",tr("Changed convoys are skipped unless selected as copies.","Изменённые конвои пропускаются. Отметьте нужные, чтобы сохранить их копиями."));
    ImGui::BeginChild("import-list",{0,245*scale},ImGuiChildFlags_Borders);
    auto details=[&](const Convoy& item){
        if(!ImGui::TreeNode("##details","%s  ·  %s  ·  %zu %s",title(item),item.date.c_str(),item.jobs.size(),
                item.archived?"":tr("Draft","Черновик")))return;
        if(!item.details.description.empty())ImGui::TextWrapped("%s",item.details.description.c_str());
        for(const auto& l:item.jobs){
            ImGui::Separator();
            ImGui::TextWrapped("%s   %s — %s   ·   %s → %s",l.job.american?"ATS":"ETS2",l.start.c_str(),l.end.c_str(),
                (l.origin_label.empty()?l.job.origin:l.origin_label).c_str(),
                (l.destination_label.empty()?l.job.destination:l.destination_label).c_str());
            ImGui::TextWrapped("%s   %s",(l.cargo_label.empty()?l.job.cargo:l.cargo_label).c_str(),
                l.pickup.Valid()?tr("Pickup point","Точка сбора"):"");
            if(!l.note.empty())ImGui::TextWrapped("%s",l.note.c_str());
        }
        ImGui::TreePop();
    };
    for(size_t i=0;i<p.conflicts.size();++i){
        ImGui::PushID(static_cast<int>(i));
        bool copy=x.copies[i]!=0;
        if(ImGui::Checkbox(tr("As a copy","Как копию"),&copy))x.copies[i]=copy;
        ImGui::SameLine();
        details(p.conflicts[i]);
        if(copy){add+=p.conflicts[i].jobs.size();++plans;}
        ImGui::PopID();
    }
    for(const auto& item:p.additions){
        ImGui::PushID(&item);
        details(item);
        ImGui::PopID();
    }
    ImGui::EndChild();
    if(p.duplicates)ImGui::TextDisabled(tr("Skipped matching convoys: %zu","Пропущено совпадающих конвоев: %zu"),p.duplicates);
    ImGui::Text(tr("Add %zu convoys and %zu legs. Total legs: %zu","Добавится конвоев: %zu   ·   Рейсов: %zu   ·   Итого рейсов: %zu"),plans,add,count+add);
    if(ActionButton(tr("Merge libraries","Объединить библиотеки"),scale,0,plans!=0)){
        LibraryPreview chosen;
        chosen.additions=p.additions;
        for(size_t i=0;i<p.conflicts.size();++i)if(x.copies[i])chosen.conflicts.push_back(p.conflicts[i]);
        if(MergeLibrary(library,chosen,true))done(tr("Libraries merged. Existing records preserved.","Библиотеки объединены. Прежние записи сохранены."));
        else fail(saveError);
    }
}

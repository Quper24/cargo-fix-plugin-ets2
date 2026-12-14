#pragma once
#include "brand_palette.h"
#include "localization.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <string>

namespace controls {
inline ImVec4 TrailerColor(){
    return ImGui::GetStyleColorVec4(ImGuiCol_Text).x<.5f
        ? ImVec4(.30f,.36f,.42f,1) : ImVec4(.69f,.75f,.81f,1);
}
inline ImVec4 MissingSkillColor(){
    return ImGui::GetStyleColorVec4(ImGuiCol_Text).x<.5f
        ? ImVec4(.74f,.19f,.10f,1) : ImVec4(1.f,99.f/255,71.f/255,1);
}
inline ImFont* primary_font=nullptr;
struct PrimaryFont {
    PrimaryFont(){if(primary_font)ImGui::PushFont(primary_font);}
    ~PrimaryFont(){if(primary_font)ImGui::PopFont();}
};
// Keep the label readable through normal, hover and pressed states.
inline bool PrimaryButton(const char* label,ImVec2 size,bool enabled=true){
    PrimaryFont weight;
    ImGui::BeginDisabled(!enabled);
    if(enabled){
        const ImVec4 color(brand_palette::Red/255.f,brand_palette::Green/255.f,brand_palette::Blue/255.f,1);
        ImGui::PushStyleColor(ImGuiCol_Button,color);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,ImVec4(std::min(1.f,color.x*1.08f),std::min(1.f,color.y*1.08f),std::min(1.f,color.z*1.08f),1));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,ImVec4(color.x*.85f,color.y*.85f,color.z*.85f,1));
        ImGui::PushStyleColor(ImGuiCol_Text,ImVec4(0,0,0,1));
    }
    ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign,{.5f,.5f});
    const float previous=ImGui::GetCurrentWindow()->FontWindowScale;
    const float measured=ImGui::CalcTextSize(label,nullptr,true).x;
    const float room=size.x-2*ImGui::GetStyle().FramePadding.x;
    const bool fit=room>0 && measured>room;
    if(fit)ImGui::SetWindowFontScale(previous*room/measured);
    const bool pressed=ImGui::Button(label,size);
    if(fit)ImGui::SetWindowFontScale(previous);
    ImGui::PopStyleVar();if(enabled)ImGui::PopStyleColor(4);
    ImGui::EndDisabled();return pressed;
}
inline void Hint(const char* text){
    if(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)){
        ImGui::BeginTooltip();ImGui::PushTextWrapPos(ImGui::GetFontSize()*28);
        ImGui::TextUnformatted(text);ImGui::PopTextWrapPos();ImGui::EndTooltip();
    }
}
inline void NoMatches(bool found,bool russian){
    if(!found)ImGui::TextDisabled("%s",localization::Text("No matches. Change the search or previous selection.","Нет подходящих вариантов. Измените поиск или предыдущий выбор.",russian));
}
inline const std::string& RenderableName(const std::string& name,const std::string& identifier) {
    if(name.empty() || name.find_first_not_of("? ")==std::string::npos) return identifier;
    for(const char* at=name.c_str(),*end=at+name.size();at<end;) {
        unsigned codepoint=0;
        const int length=ImTextCharFromUtf8(&codepoint,at,end);
        if(length<=0 || codepoint>IM_UNICODE_CODEPOINT_MAX || !ImGui::GetFont()->FindGlyphNoFallback(static_cast<ImWchar>(codepoint)))
            return identifier;
        at+=length;
    }
    return name;
}
}

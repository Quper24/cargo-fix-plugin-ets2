#include "overlay_ui.h"
#include "settings_file.h"
#include "notifications.h"
#include "branding.h"
#include "hotkey_binding.h"
#include "notification_lifetime.h"
#include "operation_feedback.h"
#include "menu_pointer.h"
#include "menu_keyboard.h"
#include "brand_palette.h"
#include "plugin_version.h"
#include "ui_controls.h"
#ifdef CARGO_CONTROL_ROAD_TRIP
#include "road_trip.h"
#include "coaches.h"
#endif
#ifdef CARGO_CONTROL_CUSTOM_JOBS
#include "custom_jobs_ui.h"
#include "shared_jobs_ui.h"
#endif
#include <Windows.h>
#include <commdlg.h>
#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>
#include <MinHook.h>
#include <imgui.h>
#include <backends/imgui_impl_win32.h>
#include <backends/imgui_impl_dx11.h>
#include <atomic>
#include <mutex>
#include <array>
#include <vector>
#include <algorithm>
#include <cstdio>
#include <unordered_map>
using Microsoft::WRL::ComPtr;
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);
namespace overlay_ui {
namespace {
std::recursive_mutex mutex;
std::atomic<bool> stopping{true};
OperationFeedback operation;
bool session_ready=false;
bool menu_press_pending=false,diagnostic_key_down=false;
bool busy_drawn=false,reopen_catalog=false;
IDXGISwapChain* busy_chain=nullptr;
int menu_page=0,reopen_page=1;
enum class StartPage { Markets, Manual, Code, Convoys, Logistic, Buses, RoadTrip, Settings };
StartPage startup=StartPage::Markets;
bool AvailableStart(StartPage p){
    switch(p){
    case StartPage::Markets: case StartPage::Settings: return true;
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    case StartPage::Manual:return true;
    case StartPage::Code: case StartPage::Convoys: case StartPage::Logistic:return shared_jobs::Enabled();
#ifdef CARGO_CONTROL_COACHES
    case StartPage::Buses:return coaches::Visible();
#endif
#ifdef CARGO_CONTROL_ROAD_TRIP
    case StartPage::RoadTrip:return road_trip::Visible();
#endif
#endif
    default:return false;
    }
}
std::uint64_t progress_done=0,progress_total=0;
std::atomic<unsigned> callbacks{0};
Logger logger = nullptr;
std::filesystem::path ini;
ImGuiContext* context = nullptr;
ImFont* font = nullptr;
constexpr const ImWchar* interface_glyphs=interface_language::GlyphRanges;
ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> gpu;
ComPtr<ID3D11ShaderResourceView> logo,vtc_badge;
HWND game = nullptr;
// A later plugin can keep our procedure in its chain even after renderer shutdown.
// Preserve each window's forwarding target independently of renderer lifetime.
std::unordered_map<HWND, WNDPROC> window_procedures;
void* present_site = nullptr;
using Present = HRESULT (STDMETHODCALLTYPE*)(IDXGISwapChain*,UINT,UINT);
Present previous_present = nullptr;
bool hook_owned = false, minhook_owned = false, menu = false, menu_was_down = false;
bool cargo_down = false, freight_down = false, release_actions = true;
MenuPointer pointer;
enum class MouseSource { None, State, Buffered };
MouseSource mouse_source = MouseSource::None;
void* mouse_state_site = nullptr;
void* mouse_data_site = nullptr;
bool mouse_state_hook = false, mouse_data_hook = false;
using MouseState = HRESULT (STDMETHODCALLTYPE*)(void*,DWORD,LPVOID);
using MouseData = HRESULT (STDMETHODCALLTYPE*)(void*,DWORD,LPDIDEVICEOBJECTDATA,LPDWORD,DWORD);
MouseState previous_mouse_state = nullptr;
MouseData previous_mouse_data = nullptr;
ULONGLONG last_frame_time = 0;
WORD cargo=0, freight=0, draft_cargo=0, draft_freight=0;
WORD menu_binding=hotkeys::Menu,draft_menu=hotkeys::Menu;
int capture = 0;
int scale_percent=130;
bool scale_save_error=false;
bool language_save_error=false;
std::array<bool,256> keys{};
std::string notice, error;
NotificationLifetime lifetime;
std::uint64_t rendered = 0;
std::atomic<std::uint64_t> present_calls{0}, input_calls{0};
const ImVec4 accent{brand_palette::Red/255.f,brand_palette::Green/255.f,brand_palette::Blue/255.f,1};
bool light_theme=false,theme_save_error=false;
std::atomic<OwnedGenerationMode> generation_mode{OwnedGenerationMode::Optimized};
bool generation_save_error=false;
#ifdef CARGO_CONTROL_CUSTOM_JOBS
bool shared_jobs_save_error=false;
#endif
ImU32 white=IM_COL32(255,255,255,255), muted=IM_COL32(200,200,200,255), green=IM_COL32(brand_palette::Red,brand_palette::Green,brand_palette::Blue,255);
void ApplyTheme() {
    if(light_theme)ImGui::StyleColorsLight();else ImGui::StyleColorsDark();
    auto& colors=ImGui::GetStyle().Colors;
    colors[ImGuiCol_WindowBg]=light_theme?ImVec4(.88f,.89f,.87f,1):ImVec4(16/255.f,19/255.f,16/255.f,1);
    colors[ImGuiCol_Border]=light_theme?ImVec4(.65f,.7f,.64f,1):ImVec4(.24f,.24f,.24f,1);
    colors[ImGuiCol_PopupBg].w=1.f;
    colors[ImGuiCol_Button]=light_theme?ImVec4(.67f,.72f,.65f,1):ImVec4(.208f,.247f,.2f,1);
    colors[ImGuiCol_ButtonHovered]=light_theme?ImVec4(.59f,.67f,.56f,1):ImVec4(.30f,.37f,.28f,1);
    colors[ImGuiCol_ButtonActive]=light_theme?ImVec4(.51f,.61f,.48f,1):ImVec4(.27f,.27f,.27f,1);
    colors[ImGuiCol_NavCursor]=accent;
    if(!light_theme){
        colors[ImGuiCol_Text]={.941f,.949f,.922f,1};
        colors[ImGuiCol_TextDisabled]={.72f,.75f,.70f,1};
        colors[ImGuiCol_FrameBg]={.08f,.098f,.08f,1};
        colors[ImGuiCol_FrameBgHovered]={.153f,.18f,.149f,1};
        colors[ImGuiCol_FrameBgActive]={.19f,.24f,.18f,1};
        colors[ImGuiCol_PopupBg]={.09f,.106f,.09f,1};
        colors[ImGuiCol_Header]={.17f,.224f,.145f,1};
        colors[ImGuiCol_HeaderHovered]={.24f,.31f,.22f,1};
        colors[ImGuiCol_HeaderActive]={.27f,.36f,.25f,1};
        colors[ImGuiCol_CheckMark]=accent;
    }
    colors[ImGuiCol_TextSelectedBg]={accent.x,accent.y,accent.z,.4f};
    white=light_theme?IM_COL32(25,32,25,255):IM_COL32(240,242,235,255);
    muted=light_theme?IM_COL32(75,85,75,255):IM_COL32(183,191,180,255);
    green=light_theme?IM_COL32(48,105,40,255):IM_COL32(brand_palette::Red,brand_palette::Green,brand_palette::Blue,255);
}
void Log(const char* s) { if (logger) logger(s); }
std::string Utf8(const std::wstring& s) {
    int n=WideCharToMultiByte(CP_UTF8,0,s.c_str(),static_cast<int>(s.size()),nullptr,0,nullptr,nullptr);
    std::string out(n,0); if(n) WideCharToMultiByte(CP_UTF8,0,s.c_str(),static_cast<int>(s.size()),out.data(),n,nullptr,nullptr); return out;
}
const char* Tr(const char* en,const char* ru) { return localization::Text(en,ru); }
bool Down(int k) { return (GetAsyncKeyState(k)&0x8000)!=0; }
bool Held(WORD binding) { return !Down(VK_LWIN)&&!Down(VK_RWIN)&&hotkeys::Matches(binding,(binding&255)&&Down(binding&255),Down(VK_CONTROL),Down(VK_SHIFT),Down(VK_MENU)); }
struct ContextScope {
    ImGuiContext* previous;
    ContextScope():previous(ImGui::GetCurrentContext()) { ImGui::SetCurrentContext(context); }
    ~ContextScope() { ImGui::SetCurrentContext(previous); }
};
void CloseMenu() {
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    shared_jobs::SetMenuVisible(false);
#endif
    menu_press_pending=false;
    menu=false; capture=0; release_actions=true;
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    shared_jobs::ui::CancelConfirmation();
#endif
    if(context) { ContextScope scope;ImGui::GetIO().ClearInputMouse(); }
}
void OpenMenu() {
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    shared_jobs::SetMenuVisible(true);
    shared_jobs::CheckUpdate();
    custom_jobs::RefreshTrailerCargos();
#endif
    menu=true; capture=0; error.clear(); draft_cargo=cargo; draft_freight=freight;draft_menu=menu_binding;
    RECT bounds{};GetClientRect(game,&bounds);pointer.Begin(float(bounds.right),float(bounds.bottom));mouse_source=MouseSource::None;
    ImGui::GetIO().ClearInputMouse();
    Log("Menu opened: relative DirectInput cursor enabled; system cursor position is ignored.");
}
#ifdef CARGO_CONTROL_CUSTOM_JOBS
// Open on the window thread, outside the renderer lock. The owner is disabled by Windows.
UINT LibraryMessage(){
    static const UINT msg=RegisterWindowMessageW(L"Quper.CargoControl.LibraryPicker.v1");
    return msg;
}
bool libraryDialog=false;
void PickLibrary(HWND hwnd){
    using namespace shared_jobs::ui;
    bool save=false;
    {
        std::lock_guard<std::recursive_mutex> guard(mutex);
        if(stopping || hwnd!=game || libraryDialog || !exchangeUI.posted)return;
        exchangeUI.posted=false;
        if(!menu||!exchangeUI.pick){exchangeUI.pick=false;return;}
        libraryDialog=true;
        save=exchangeUI.mode==ExchangeUI::Mode::Export;
    }
    wchar_t file[32768]{};
    if(save){
        SYSTEMTIME t{};GetLocalTime(&t);
        swprintf_s(file,L"CargoControl_%02u.%02u.%04u.cclib",t.wDay,t.wMonth,t.wYear);
    }
    OPENFILENAMEW dialog{};
    dialog.lStructSize=sizeof(dialog);dialog.hwndOwner=hwnd;
    dialog.lpstrFilter=L"Cargo Control Library (*.cclib)\0*.cclib\0";
    dialog.lpstrFile=file;dialog.nMaxFile=static_cast<DWORD>(std::size(file));dialog.lpstrDefExt=L"cclib";
    dialog.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|OFN_HIDEREADONLY|
                 (save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
    const auto ok=save?GetSaveFileNameW(&dialog):GetOpenFileNameW(&dialog);
    const bool failed=!ok&&CommDlgExtendedError()!=0;
    std::lock_guard<std::recursive_mutex> guard(mutex);
    libraryDialog=false;
    exchangeUI.pick=false;
    if(!stopping && hwnd==game){
        exchangeUI.failed=failed;
        if(ok)exchangeUI.file=file;
        if(context){ContextScope scope;ImGui::GetIO().ClearInputMouse();ImGui::GetIO().ClearInputKeys();}
    }
}
#endif
LRESULT CALLBACK WindowProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    if(msg>=0xC000 && msg==LibraryMessage()){PickLibrary(hwnd);return 0;}
#endif
    WNDPROC previous = nullptr;
    {
        std::lock_guard<std::recursive_mutex> guard(mutex);
        const auto found = window_procedures.find(hwnd);
        if(found != window_procedures.end()) previous = found->second;
        if(context && !stopping && hwnd == game) {
            ContextScope scope;
            // Preserve a short press between two Present calls. Only render thread toggles the menu.
            if((msg==WM_KEYDOWN || msg==WM_SYSKEYDOWN) && w==(menu_binding&255) &&
               !(l & (1L<<30)) && !menu_was_down && session_ready && !operation.Active() &&
               !capture && GetForegroundWindow()==game){
                const auto pressed=[](int key){return (GetKeyState(key)&0x8000)!=0;};
                if(!pressed(VK_LWIN) && !pressed(VK_RWIN) &&
                   hotkeys::Matches(menu_binding,true,pressed(VK_CONTROL),pressed(VK_SHIFT),pressed(VK_MENU)))
                    menu_press_pending=true;
            }
            const bool mouse_message=(msg>=WM_MOUSEFIRST && msg<=WM_MOUSELAST) || msg==WM_MOUSELEAVE || msg==WM_NCMOUSEMOVE || msg==WM_NCMOUSELEAVE;
            if(!(menu && mouse_message)) ImGui_ImplWin32_WndProcHandler(hwnd,msg,w,l);
            if(menu) {
                if ((msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) || MenuConsumesKeyboardMessage(msg, w)) return 0;
            }
            if(msg==WM_KILLFOCUS
#ifdef CARGO_CONTROL_CUSTOM_JOBS
               && !libraryDialog
#endif
            ) {
                CloseMenu();
            }
        }
        if(msg == WM_NCDESTROY) window_procedures.erase(hwnd);
    }
    // Never hold our renderer lock while calling another plugin's procedure.
    return previous ? CallWindowProcW(previous,hwnd,msg,w,l) : DefWindowProcW(hwnd,msg,w,l);
}
void ReleaseRenderer() {
    CloseMenu();
    const auto found = window_procedures.find(game);
    if(found != window_procedures.end() && reinterpret_cast<WNDPROC>(GetWindowLongPtrW(game,GWLP_WNDPROC))==WindowProc) {
        if(SetWindowLongPtrW(game,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(found->second)))
            window_procedures.erase(found);
    }
    game=nullptr;
    if(context) {
        auto* old=ImGui::GetCurrentContext(); ImGui::SetCurrentContext(context);
        if(ImGui::GetIO().BackendRendererUserData) ImGui_ImplDX11_Shutdown();
        if(ImGui::GetIO().BackendPlatformUserData) ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext(context); if(old!=context) ImGui::SetCurrentContext(old); context=nullptr;
    }
    vtc_badge.Reset();logo.Reset(); gpu.Reset(); device.Reset(); font=nullptr;controls::primary_font=nullptr;
}
bool LoadLogo() {
    constexpr int w=192,h=141;
    std::vector<unsigned char> rgba;
    if(!branding::LogoPixels(w,h,rgba))return false;
    D3D11_TEXTURE2D_DESC desc{}; desc.Width=w;desc.Height=h;desc.MipLevels=1;desc.ArraySize=1;
    desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;desc.SampleDesc.Count=1;desc.Usage=D3D11_USAGE_IMMUTABLE;desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA data{rgba.data(),w*4,0}; ComPtr<ID3D11Texture2D> texture;
    return SUCCEEDED(device->CreateTexture2D(&desc,&data,&texture)) && SUCCEEDED(device->CreateShaderResourceView(texture.Get(),nullptr,&logo));
}
bool StartRenderer(IDXGISwapChain* chain,const DXGI_SWAP_CHAIN_DESC& desc) {
    if(FAILED(chain->GetDevice(IID_PPV_ARGS(&device)))) return false;
    device->GetImmediateContext(&gpu); if(!gpu) { device.Reset(); return false; }
    auto* saved_context=ImGui::GetCurrentContext();
    context=ImGui::CreateContext();
    ImGui::SetCurrentContext(saved_context);
    {
        ContextScope scope;
        auto& io=ImGui::GetIO();io.IniFilename=nullptr; io.LogFilename=nullptr;
        io.ConfigFlags|=ImGuiConfigFlags_NoMouseCursorChange;
        wchar_t windows[MAX_PATH]{};GetWindowsDirectoryW(windows,MAX_PATH);
        auto font_path=Utf8(std::wstring(windows)+L"\\Fonts\\seguisb.ttf");
        font=io.Fonts->AddFontFromFileTTF(font_path.c_str(),72.f,nullptr,interface_glyphs);
        if(!font){font_path=Utf8(std::wstring(windows)+L"\\Fonts\\segoeui.ttf");font=io.Fonts->AddFontFromFileTTF(font_path.c_str(),72.f,nullptr,interface_glyphs);}
        const bool system_font=font!=nullptr;
        if(!font) font=io.Fonts->AddFontDefault();
        io.FontDefault=font;io.FontGlobalScale=system_font?.5f:36.f/13.f;
#ifdef CARGO_CONTROL_CUSTOM_JOBS
        if(system_font) {
            ImFontConfig fallback;
            fallback.MergeMode=true;
            fallback.DstFont=font;
            fallback.RasterizerDensity=.5f;
            const auto merge=[&](const wchar_t* name,const ImWchar* glyphs) {
                const auto path=std::wstring(windows)+L"\\Fonts\\"+name;
                if(GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES)
                    io.Fonts->AddFontFromFileTTF(Utf8(path).c_str(),72.f,&fallback,glyphs);
            };
            merge(L"malgun.ttf",io.Fonts->GetGlyphRangesKorean());
            merge(L"msyh.ttc",io.Fonts->GetGlyphRangesChineseSimplifiedCommon());
            merge(L"msgothic.ttc",io.Fonts->GetGlyphRangesJapanese());
        }
#endif
        font_path=Utf8(std::wstring(windows)+L"\\Fonts\\segoeuib.ttf");
        if(system_font)controls::primary_font=io.Fonts->AddFontFromFileTTF(font_path.c_str(),72.f,nullptr,interface_glyphs);
        if(!ImGui_ImplWin32_Init(desc.OutputWindow) || !ImGui_ImplDX11_Init(device.Get(),gpu.Get())) { ReleaseRenderer(); return false; }
        ImGui::StyleColorsDark();auto& style=ImGui::GetStyle();style.WindowRounding=14;style.FrameRounding=8;style.WindowBorderSize=1;
        style.Colors[ImGuiCol_WindowBg]={0,0,0,1};style.Colors[ImGuiCol_Border]={.24f,.24f,.24f,1};
        style.Colors[ImGuiCol_Button]={.09f,.09f,.09f,1};style.Colors[ImGuiCol_ButtonHovered]={.19f,.19f,.19f,1};
        style.Colors[ImGuiCol_ButtonActive]={.27f,.27f,.27f,1};style.Colors[ImGuiCol_Text]={1,1,1,1};
        style.Colors[ImGuiCol_NavCursor]=accent;style.Colors[ImGuiCol_TextSelectedBg]={accent.x,accent.y,accent.z,.4f};
        game=desc.OutputWindow;
        if(window_procedures.find(game) == window_procedures.end()) {
            // Raw WndProc chains have no API for removing a procedure buried under
            // another plugin. Keep our code mapped until process exit so any saved
            // callback remains callable, including after telemetry shutdown.
            HMODULE pinned_module = nullptr;
            if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                reinterpret_cast<LPCWSTR>(&WindowProc), &pinned_module)) {
                Log("Cannot retain window callback module; interface initialization stopped.");
                ReleaseRenderer();return false;
            }
            window_procedures.emplace(game, nullptr);
            const auto previous = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(game,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(WindowProc)));
            if(!previous) { window_procedures.erase(game);ReleaseRenderer();return false; }
            window_procedures[game] = previous;
        }
        LoadLogo();
    }
    Log("DirectX 11 in-game interface attached; no desktop overlay windows."); return true;
}
std::string BindingName(WORD binding) {
    if(!(binding&255)) return Tr("Not assigned","Не назначено");
    std::string out;
    if(binding&0x200)out+="Ctrl + ";if(binding&0x100)out+="Shift + ";if(binding&0x400)out+="Alt + ";
    wchar_t name[100]{};UINT scan=MapVirtualKeyW(binding&255,MAPVK_VK_TO_VSC_EX);
    LONG flags=static_cast<LONG>((scan&255)<<16);if(scan&0xff00)flags|=1<<24;
    if(GetKeyNameTextW(flags,name,100))out+=Utf8(name);else out+=std::to_string(binding&255);return out;
}
void Poll(bool focused) {
    const bool queued=std::exchange(menu_press_pending,false);
    const bool m=Held(menu_binding),a=Held(cargo),b=Held(freight);
    if(!session_ready || operation.Active()){
        menu_was_down=m;cargo_down=a;freight_down=b;
        for(unsigned k=0;k<256;++k)keys[k]=Down(k);
        return;
    }
    if(focused) {
        if((m||queued)&&!menu_was_down&&!(menu&&capture)) { if(menu)CloseMenu();else OpenMenu(); }
        else if(menu && Down(VK_ESCAPE) && !keys[VK_ESCAPE]) { if(capture)capture=0;else if(!ImGui::GetIO().WantTextInput&&!ImGui::IsPopupOpen("",ImGuiPopupFlags_AnyPopupId|ImGuiPopupFlags_AnyPopupLevel))CloseMenu(); }
        else if(menu && capture) {
            for(unsigned key=8;key<255;++key) if(Down(key)&&!keys[key]&&hotkeys::Valid(key)&&key!=VK_ESCAPE) {
                const WORD value=static_cast<WORD>(key|(Down(VK_CONTROL)?0x200:0)|(Down(VK_SHIFT)?0x100:0)|(Down(VK_MENU)?0x400:0));
                if(capture!=3&&value==draft_menu) { error=Tr("This shortcut opens the menu.","Это сочетание открывает меню.");break; }
                (capture==3?draft_menu:capture==1?draft_cargo:draft_freight)=value;capture=0;error.clear();break;
            }
        } else if(!menu) {
            if(release_actions) { if(!a&&!b)release_actions=false; }
            else if(a&&!cargo_down)Request(1);else if(b&&!freight_down)Request(2);
        }
    } else if(menu) CloseMenu();
    menu_was_down=m;cargo_down=a;freight_down=b;
    for(unsigned k=0;k<256;++k)keys[k]=Down(k);
}
void DrawMenu(int preview_page = -1) {
    notifications::Tick();
    // Enlarge text and controls together, while keeping the entire menu on screen.
    auto& io=ImGui::GetIO();const float scale=std::min(scale_percent/100.f,std::min((io.DisplaySize.x-24)/1136,(io.DisplaySize.y-24)/760));
    if(scale<=0)return;
    static ImVec2 last_display{};
    static float last_scale=0;
    const bool resized=last_display.x!=io.DisplaySize.x||last_display.y!=io.DisplaySize.y||last_scale!=scale;
    last_scale=scale;
    last_display=io.DisplaySize;
    ImGui::SetNextWindowSize({1136*scale,760*scale});
    ImGui::SetNextWindowPos({io.DisplaySize.x/2,io.DisplaySize.y/2},resized?ImGuiCond_Always:ImGuiCond_Appearing,{.5f,.5f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{0,0});
    ImGui::Begin("Cargo Control",nullptr,ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoCollapse|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoScrollbar);
    auto origin=ImGui::GetWindowPos(); auto* draw=ImGui::GetWindowDrawList();
    auto pos=[&](float x,float y){return ImVec2(origin.x+x*scale,origin.y+y*scale);};
    auto text=[&](float x,float y,float size,ImU32 color,const char* value){
        const float width=font->CalcTextSizeA(size,FLT_MAX,0,value).x;
        const float available=900-x-28;
        if(width>available)size*=available/width;
        draw->AddText(font,size*scale,pos(x,y),color,value,nullptr,0);
    };
    auto paragraph=[&](float x,float y,const char* value){draw->AddText(font,16*scale,pos(x,y),muted,value,nullptr,772*scale);};
    auto card=[&](float x,float y,float w,float h){draw->AddRectFilled(pos(x,y),pos(x+w,y+h),(light_theme?IM_COL32(223,227,220,255):IM_COL32(39,46,38,255)),14*scale);draw->AddRect(pos(x,y),pos(x+w,y+h),(light_theme?IM_COL32(166,177,163,255):IM_COL32(65,76,62,255)),14*scale);};
    auto button=[&](const char* label,float x,float y,float w,float h,bool primary=false){
        ImGui::SetCursorScreenPos(pos(x,y));ImGui::SetWindowFontScale(scale*.5f);
        if(primary && controls::primary_font)ImGui::PushFont(controls::primary_font);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{12*scale,std::max(0.f,(h*scale-ImGui::GetTextLineHeight())*.5f)});
        ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign,{.5f,.5f});
        if(primary) { ImGui::PushStyleColor(ImGuiCol_Button,accent);ImGui::PushStyleColor(ImGuiCol_ButtonHovered,ImVec4(std::min(1.f,accent.x*1.08f),std::min(1.f,accent.y*1.08f),std::min(1.f,accent.z*1.08f),1));ImGui::PushStyleColor(ImGuiCol_ButtonActive,ImVec4(accent.x*.85f,accent.y*.85f,accent.z*.85f,1));ImGui::PushStyleColor(ImGuiCol_Text,ImVec4(0,0,0,1)); }
        const float text_width=ImGui::CalcTextSize(label,nullptr,true).x;
        if(text_width>w*scale-16*scale && text_width>0)ImGui::SetWindowFontScale(scale*.5f*(w*scale-16*scale)/text_width);
        bool hit=ImGui::Button(label,{w*scale,h*scale});if(primary)ImGui::PopStyleColor(4);ImGui::PopStyleVar(2);
        if(primary && controls::primary_font)ImGui::PopFont();return hit;
    };
    auto catalogStyle=[&]{
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{10*scale,8*scale});
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{8*scale,6*scale});
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding,7*scale);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize,1.f);
        ImGui::PushStyleColor(ImGuiCol_FrameBg,(light_theme?ImVec4(.97f,.98f,.96f,1):ImVec4(.065f,.081f,.065f,1)));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered,(light_theme?ImVec4(.8f,.86f,.78f,1):ImVec4(.153f,.18f,.149f,1)));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive,(light_theme?ImVec4(.73f,.81f,.71f,1):ImVec4(.2f,.2f,.2f,1)));
        ImGui::PushStyleColor(ImGuiCol_CheckMark,accent);
        ImGui::PushStyleColor(ImGuiCol_Header,(light_theme?ImVec4(.75f,.86f,.71f,1):ImVec4(.2f,.3f,.18f,1)));
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered,(light_theme?ImVec4(.66f,.79f,.62f,1):ImVec4(.25f,.35f,.22f,1)));
    };
    int& page=preview_page>=0?preview_page:menu_page;
    // The rail is independent of the scrolling page. Keep page-local coordinates in a 900-unit column.
    draw->AddRectFilled(pos(0,0),pos(236,760),light_theme?IM_COL32(211,222,207,255):IM_COL32(23,27,23,255),12*scale,ImDrawFlags_RoundCornersLeft);
    text(24,27,14,green,"QUPER SIMULATOR");
    text(23,51,28,white,"Cargo Control");

    text(24,710,14,muted,"v" CARGO_CONTROL_VERSION_TEXT);
    const char* heading=Tr("Markets","Рынки");
    auto nav=[&](int icon,float y,const char* label,bool selected,bool enabled=true){
        ImGui::SetCursorScreenPos(pos(14,y));
        ImGui::PushID(icon);
        ImGui::BeginDisabled(!enabled);
        bool clicked=ImGui::InvisibleButton("##nav",{208*scale,46*scale});
        bool hover=ImGui::IsItemHovered();
        ImGui::EndDisabled();
        ImGui::PopID();
        if(selected)heading=label;
        if(selected||hover)draw->AddRectFilled(pos(14,y),pos(222,y+46),light_theme?IM_COL32(174,199,164,255):selected?IM_COL32(43,57,37,255):IM_COL32(39,46,38,255),8*scale);
        if(selected)draw->AddRectFilled(pos(14,y+6),pos(18,y+40),green,2*scale);
        const auto color=selected?green:enabled?white:muted;
        const float size=std::min(17.f,158.f*17.f/std::max(1.f,font->CalcTextSizeA(17,FLT_MAX,0,label).x));
        text(56,y+(46-size)/2,size,color,label);
        auto pt=[&](float x,float v){return pos(37+x,y+23+v);};
        auto line=[&](float a,float b,float c,float d){draw->AddLine(pt(a,b),pt(c,d),color,1.6f*scale);};
        auto ring=[&](float a,float b,float r){draw->AddCircle(pt(a,b),r*scale,color,16,1.5f*scale);};
        switch(icon){
        case 0:line(-10,-8,-7,-8);line(-7,-8,-4,4);line(-4,4,7,4);line(7,4,9,-5);line(9,-5,-6,-5);ring(-3,8,1);ring(6,8,1);break;
        case 1:line(-8,0,8,0);line(0,-8,0,8);break;
        case 2:line(-5,-5,-10,0);line(-10,0,-5,5);line(5,-5,10,0);line(10,0,5,5);line(2,-8,-2,8);break;
        case 3:ring(-3,-4,4);ring(6,-3,3);line(-10,7,-7,2);line(-7,2,1,2);line(1,2,4,7);line(5,2,8,2);line(8,2,10,6);break;
        case 4:ring(0,-5,4);line(-8,8,-5,2);line(-5,2,5,2);line(5,2,8,8);break;
        case 7:case 5:draw->AddRect(pt(-8,-8),pt(8,6),color,3*scale,0,1.6f*scale);line(-8,0,8,0);ring(-5,8,1);ring(5,8,1);break;
        case 6:for(int i=-1;i<=1;i++){float x=i==0?4:-4;line(-9,6*i,x-2,6*i);line(x+2,6*i,9,6*i);ring(x,6*i,2);}break;
        }
        if(clicked)capture=0;
        return clicked;
    };
    if(nav(0,112,Tr("Markets","Рынки"),page==0))page=0;
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    text(24,180,15,muted,Tr("Jobs","Заказы"));
    using JobPage=shared_jobs::ui::State::Page;
    const bool online=shared_jobs::Enabled();
    auto jobTab=[&](JobPage mode,float y,const char* label){
        bool active=(!online||shared_jobs::ui::state.page==mode);
        if(nav(1+static_cast<int>(mode),y,label,page==1&&active,!online||active||shared_jobs::ui::CanSwitchPage())){
            if(online&&!active)shared_jobs::ui::SelectPage(mode);
            page=1;
        }
    };
    jobTab(JobPage::Manual,213,Tr("Create manually","Создать вручную"));
    if(online){
        jobTab(JobPage::Code,265,Tr("Receive by code","Получить по коду"));
        jobTab(JobPage::Convoys,317,Tr("VTC convoys","Конвои ВТК"));
        jobTab(JobPage::Logistic,369,Tr("For logisticians","Логисту"));
    }
#ifdef CARGO_CONTROL_COACHES
    if(coaches::Visible()&&nav(5,447,Tr("Buses","Автобусы"),page==3))page=3;
#endif
#ifdef CARGO_CONTROL_ROAD_TRIP
    float tripY=447;
#ifdef CARGO_CONTROL_COACHES
    if(coaches::Visible())tripY=496;
#endif
    if(road_trip::Visible()&&nav(7,tripY,"Road Trip",page==2))page=2;
#endif
#endif
    if(nav(6,630,Tr("Settings","Настройки"),page==4))page=4;
    origin.x+=236*scale;
    const int visible_page=page;
    float titleX=32;
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    auto drawBadge=[&](const std::string& pixels){
                static std::string cached;
                const unsigned size=pixels.size()==256*256*4?256:64;
                if(pixels.size()!=size*size*4)return;
                if(!vtc_badge||cached!=pixels){
                    vtc_badge.Reset();
                    D3D11_TEXTURE2D_DESC desc{};desc.Width=desc.Height=size;desc.MipLevels=desc.ArraySize=1;
                    desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;desc.SampleDesc.Count=1;desc.Usage=D3D11_USAGE_IMMUTABLE;desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
                    D3D11_SUBRESOURCE_DATA data{pixels.data(),size*4,0};ComPtr<ID3D11Texture2D> texture;
                    if(FAILED(device->CreateTexture2D(&desc,&data,&texture))||FAILED(device->CreateShaderResourceView(texture.Get(),nullptr,&vtc_badge)))return;
                    cached=pixels;
                }
                draw->AddImage(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(vtc_badge.Get())),pos(26,3),pos(126,103));
            };
    if(page==1 && online){
        const auto& ui=shared_jobs::ui::state;
        const bool logistic=ui.page==JobPage::Logistic;
        if(logistic||ui.page==JobPage::Convoys){
            const auto& list=logistic?ui.managed_companies:ui.companies;
            const auto& id=logistic?ui.managed_company:ui.company_id;
            const auto company=std::find_if(list.begin(),list.end(),[&](const auto& c){return c.id==id;});
            if(company!=list.end() && ui.badge_key==id+":"+std::to_string(company->logo_version) && !ui.badge_pixels.empty()){
                drawBadge(ui.badge_pixels);titleX=142;
            }
            if(logistic && ui.section==shared_jobs::ui::State::Section::Plan && !ui.managing_convoys)heading=Tr("Timetable","Расписание");
            if(logistic && ui.managing_convoys)heading=Tr("My convoys","Мои конвои");
        }
    }
#endif
    if(logo && titleX==32)draw->AddImageRounded(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(logo.Get())),pos(-168,548),pos(-68,622),{0,0},{1,1},IM_COL32_WHITE,8*scale);
    text(titleX,27,std::min(30.f,(345.f-titleX)*30.f/std::max(1.f,font->CalcTextSizeA(30,FLT_MAX,0,heading).x)),white,heading);
    float contentTop=titleX==32?87.f:112.f;
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    if(menu && shared_jobs::Enabled()){
        const auto& notice=shared_jobs::UpdateInfo(CARGO_CONTROL_VERSION_TEXT);
        static std::string dismissed;
        static std::time_t until=0;
        if(!notice.version.empty()&&(dismissed!=notice.version||std::time(nullptr)>=until)){
            const auto title=std::string(Tr("Update available: ","Новая версия: "))+notice.version;
            contentTop=130;
            text(352,28,18,green,title.c_str());
            if(!notice.notes.empty()){
                text(352,53,14,muted,Tr("Hover for details","Наведите для подробностей"));
                if(ImGui::IsMouseHoveringRect(pos(350,25),pos(684,70))){
                    ImGui::BeginTooltip();ImGui::PushTextWrapPos(420*scale);
                    ImGui::TextUnformatted(notice.notes.c_str());ImGui::PopTextWrapPos();ImGui::EndTooltip();
                }
            }
            if(button(Tr("Download","Скачать"),352,77,132,34,true))shared_jobs::OpenWebsite(notice.url);
            if(button(Tr("Remind later","Напомнить позже"),492,77,174,34)){
                dismissed=notice.version;until=std::time(nullptr)+86400;
            }
        }
    }
#endif
    if(button("X##top",850,18,30,30))CloseMenu();
    if(visible_page==4){
        origin.y-=(contentTop==87?66.f:34.f)*scale;
        card(16,177,868,109);
        card(16,297,868,158);
        card(16,468,868,180);
        text(462,298,16,scale_save_error?IM_COL32(255,160,120,255):muted,
            scale_save_error?Tr("Could not save scale","Не удалось сохранить масштаб"):Tr("Interface scale","Масштаб интерфейса"));
        int next_scale=scale_percent;
        ImGui::BeginDisabled(scale_percent<=75);
        if(button("-##scale",462,322,32,34))next_scale=std::max(75,scale_percent-10);
        ImGui::EndDisabled();
        char scale_label[48]{};
        const int fitted=static_cast<int>(scale*100+.5f);
        if(fitted<scale_percent)std::snprintf(scale_label,sizeof(scale_label),"%d%% (%d%%)",scale_percent,fitted);
        else std::snprintf(scale_label,sizeof(scale_label),"%d%%",scale_percent);
        text(504,330,18,white,scale_label);
        ImGui::BeginDisabled(scale_percent>=300);
        if(button("+##scale",612,322,32,34))next_scale=std::min(300,scale_percent+10);
        ImGui::EndDisabled();
        if(button(Tr("Reset##scale","Сброс##scale"),654,322,90,34))next_scale=130;
        if(next_scale!=scale_percent)SetScalePercent(next_scale);
        if(ImGui::IsMouseHoveringRect(pos(462,298),pos(744,356))){
            ImGui::BeginTooltip();ImGui::SetWindowFontScale(scale*.5f);ImGui::PushTextWrapPos(360*scale);
            ImGui::TextUnformatted(Tr("75-300%. Applied and saved automatically. The value in parentheses is the scale that fits your screen.",
                "75–300%. Применяется и сохраняется автоматически. В скобках — масштаб, который помещается на экране."));
            ImGui::PopTextWrapPos();ImGui::EndTooltip();
        }
        text(462,370,16,muted,Tr("Interface language","Язык интерфейса"));
        ImGui::SetCursorScreenPos(pos(462,394));ImGui::SetWindowFontScale(scale*.5f);
        ImGui::SetNextItemWidth(260*scale);ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{6*scale,3*scale});
        const auto language=notifications::Language();
        std::array<const char*,static_cast<unsigned>(interface_language::Choice::Count)> language_labels{};
        std::copy(std::begin(interface_language::Names),std::end(interface_language::Names),language_labels.begin());
        language_labels[0]=Tr("Auto (game)","Авто (как в игре)");
        if(ImGui::BeginCombo("##language",language_labels[static_cast<int>(language)])){
            for(int i=0;i<static_cast<int>(interface_language::Choice::Count);++i)if(ImGui::Selectable(language_labels[i],static_cast<int>(language)==i))
                language_save_error=!notifications::SetLanguage(static_cast<interface_language::Choice>(i));
            ImGui::EndCombo();
        }
        ImGui::PopStyleVar();
        if(language_save_error){ImGui::SameLine();ImGui::TextUnformatted("!");if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",Tr("Could not save language","Не удалось сохранить язык"));}
    }
#ifdef CARGO_CONTROL_CUSTOM_JOBS



#ifdef CARGO_CONTROL_COACHES

    if((preview_page>=0?preview_page:page)==3&&coaches::Visible()){
        shared_jobs::ui::CancelConfirmation();
        ImGui::SetWindowFontScale(1.f);ImGui::SetCursorScreenPos(pos(32,contentTop));
        ImGui::BeginChild("coach-catalog",{836*scale,(730-contentTop)*scale});
        catalogStyle();
        coaches::Draw(scale,notifications::Russian());ImGui::PopStyleColor(6);ImGui::PopStyleVar(4);ImGui::EndChild();
        ImGui::End();ImGui::PopStyleVar();return;
    }
#endif
#ifdef CARGO_CONTROL_ROAD_TRIP

    if((preview_page>=0?preview_page:page)==2&&road_trip::Visible()){
        shared_jobs::ui::CancelConfirmation();
        ImGui::SetWindowFontScale(1.f);ImGui::SetCursorScreenPos(pos(32,contentTop));
        ImGui::BeginChild("road-trip-catalog",{836*scale,(730-contentTop)*scale});
        catalogStyle();
        road_trip::Draw(scale,notifications::Russian());ImGui::PopStyleColor(6);ImGui::PopStyleVar(4);ImGui::EndChild();
        ImGui::End();ImGui::PopStyleVar();return;
    }
#endif
    if((preview_page >= 0 ? preview_page : page)==1) {
        ImGui::SetWindowFontScale(1.f); // Child font scaling must not multiply the header button scale.
        ImGui::SetCursorScreenPos(pos(32,contentTop));
        const int tab=shared_jobs::Enabled()?static_cast<int>(shared_jobs::ui::state.page):0;
        ImGui::PushID(tab);
        ImGui::BeginChild("session-catalog",{836*scale,(730-contentTop)*scale});
        catalogStyle();
        const auto scan=[] { Request(3); CloseMenu(); };
        const auto create=[] { Request(4); CloseMenu(); };
        const bool russian=notifications::Russian();
        if(shared_jobs::Enabled()){
            const auto view=custom_jobs::Snapshot();
            ImGui::SetWindowFontScale(scale*.5f);
            const auto jobs_page=shared_jobs::ui::DrawMode(*view,russian);
            ImGui::Spacing();
            if(jobs_page==shared_jobs::ui::State::Page::Logistic)
                shared_jobs::ui::DrawLogistic(*view,scale,russian);
            else if(jobs_page!=shared_jobs::ui::State::Page::Manual)
                shared_jobs::ui::DrawImport(*view,scale,russian,scan,create);
            else custom_jobs::DrawCatalog(scale,russian,scan,create);
        } else custom_jobs::DrawCatalog(scale,russian,scan,create);
        ImGui::PopStyleColor(6);ImGui::PopStyleVar(4);
        ImGui::EndChild();ImGui::PopID();
        ImGui::End();ImGui::PopStyleVar();return;
    }
    shared_jobs::ui::CancelConfirmation();
#endif
    const float cards_y=134,cards_height=216,keyboard_y=478;
    if(visible_page!=4){
    card(32,cards_y,836,cards_height);card(32,cards_y+242,836,cards_height);
    text(56,cards_y+242+20,23,white,Tr("Owned-trailer cargo","Грузы для прицепа"));
    paragraph(56,cards_y+242+64,Tr("Replace current owned-trailer offers.\nUp to 5 new offers per company.","Заменить текущие грузы для прицепа.\nДо 5 новых предложений на компанию."));
    text(56,cards_y+20,23,white,Tr("Freight & Quick jobs","Рынок и агентства"));
    paragraph(56,cards_y+64,Tr("Refresh offers across all companies.\nExisting orders will be replaced.","Обновить предложения во всех компаниях.\nСуществующие заказы будут заменены."));
    if(button(Tr("Refresh orders","Обновить заказы"),56,cards_y+cards_height-66,294,44,true)) { Request(2);CloseMenu(); }
    bool attached=false;
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    attached=custom_jobs::Snapshot()->owned_trailer_attached;
#endif
    ImGui::BeginDisabled(!attached);
    if(button(Tr("Refresh cargo","Обновить грузы"),56,cards_y+242+cards_height-66,294,44,attached)) { Request(1);CloseMenu(); }
    if(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && !attached)
        ImGui::SetTooltip("%s",Tr("Attach your own trailer to refresh its cargo.","Прицепите собственный прицеп для обновления грузов."));
    ImGui::EndDisabled();
        ImGui::End();ImGui::PopStyleVar();return;
    }
    text(32,194,21,white,Tr("Owned-trailer generation","Генерация грузов для своего прицепа"));
    {
        const char* names[]={Tr("Markets","Рынки"),Tr("Create manually","Создать вручную"),
            Tr("Receive by code","Получить по коду"),Tr("VTC convoys","Конвои ВТК"),Tr("For logisticians","Логисту"),
            Tr("Buses","Автобусы"),"Road Trip",Tr("Settings","Настройки")};
        text(462,196,16,muted,Tr("Start screen","При запуске"));
        ImGui::SetWindowFontScale(scale*.46f);
        ImGui::SetCursorScreenPos(pos(606,188));
        ImGui::SetNextItemWidth(262*scale);
        const auto current=AvailableStart(startup)?startup:StartPage::Markets;
        if(ImGui::BeginCombo("##start-page",names[static_cast<int>(current)])){
            for(int i=0;i<static_cast<int>(std::size(names));++i){
                const auto option=static_cast<StartPage>(i);
                if(!AvailableStart(option))continue;
                if(ImGui::Selectable(names[i],current==option)){
                    if(WritePrivateProfileStringW(L"Interface",L"StartPage",std::to_wstring(i).c_str(),ini.c_str()))startup=option;
                    else error=Tr("Could not save settings.","Не удалось сохранить настройки.");
                }
                if(current==option)ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
    }
    auto generation_option=[&](const char* id,const char* label,float x,OwnedGenerationMode option,const char* hint){
        bool selected=generation_mode.load()==option;
        ImGui::SetCursorScreenPos(pos(x,228));ImGui::SetWindowFontScale(scale*16.f/36.f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{4*scale,4*scale});
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding,4*scale);
        ImGui::PushStyleColor(ImGuiCol_FrameBg,selected?accent:light_theme?ImVec4(.67f,.72f,.65f,1):ImVec4(.15f,.17f,.18f,1));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered,selected?accent:light_theme?ImVec4(.59f,.67f,.56f,1):ImVec4(.22f,.26f,.23f,1));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive,selected?accent:light_theme?ImVec4(.51f,.61f,.48f,1):ImVec4(.28f,.33f,.28f,1));
        ImGui::PushStyleColor(ImGuiCol_CheckMark,ImVec4(0,0,0,1));
        ImGui::PushID(id);
        // The entire label area is clickable; text is fitted to its own column.
        const bool changed=ImGui::Checkbox("##option",&selected);
        const auto box_end=ImGui::GetItemRectMax();
        const float label_x=x+32,label_width=378;
        const float width=font->CalcTextSizeA(16,FLT_MAX,0,label).x;
        const float size=width>label_width?16*label_width/width:16;
        draw->AddText(font,size*scale,pos(label_x,232),white,label);
        ImGui::SetCursorScreenPos({box_end.x,origin.y+228*scale});
        const bool label_clicked=ImGui::InvisibleButton("label",{(410*scale)-(box_end.x-pos(x,228).x),26*scale});
        if(changed||label_clicked)SetGenerationMode((changed?selected:!selected)?option:OwnedGenerationMode::Stock);
        if(ImGui::IsItemHovered()||ImGui::IsMouseHoveringRect(pos(x,228),pos(x+26,254))){
            ImGui::BeginTooltip();ImGui::SetWindowFontScale(scale*.5f);ImGui::PushTextWrapPos(420*scale);
            ImGui::TextUnformatted(hint);ImGui::PopTextWrapPos();ImGui::EndTooltip();
        }
        ImGui::PopID();ImGui::PopStyleColor(4);ImGui::PopStyleVar(2);
    };
    generation_option("optimized",Tr("Reduce freezes on large mod setups","Уменьшать фризы на большой сборке"),32,OwnedGenerationMode::Optimized,
        Tr("One automatic cargo selection attempt per empty company. Live offers are preserved. Enabled by default.","Одна попытка автоматического подбора груза на пустую компанию. Неистёкшие предложения сохраняются. Включено по умолчанию."));
    generation_option("disabled",Tr("Disable automatic owned-trailer cargo","Отключить автогенерацию грузов для прицепа"),462,OwnedGenerationMode::Disabled,
        Tr("Stops automatic owned-trailer cargo generation. Existing offers expire normally. Manual Refresh cargo remains available.","Отключает автоматическую генерацию грузов для своего прицепа. Существующие предложения исчезают по сроку. Кнопка «Обновить грузы» продолжает работать."));
    const auto mode=generation_mode.load();
    text(32,262,14,generation_save_error?IM_COL32(255,160,120,255):muted,generation_save_error?
        Tr("Could not save generation mode","Не удалось сохранить режим генерации"):
        mode==OwnedGenerationMode::Stock?Tr("Both unchecked: standard game generation.","Обе галочки сняты: штатная генерация игры."):
        mode==OwnedGenerationMode::Disabled?Tr("Automatic generation is off. Manual refresh is available.","Автогенерация отключена. Ручное обновление доступно."):
        Tr("Freeze reduction is on. Manual refresh: up to 5 offers per company.","Защита от фризов включена. Вручную — до 5 грузов на компанию."));
    draw->AddLine(pos(32,288),pos(872,288),light_theme?IM_COL32(166,177,163,255):IM_COL32(65,69,73,255),scale);
    text(32,305,21,white,Tr("Appearance","Оформление"));
    text(32,334,16,theme_save_error?IM_COL32(255,160,120,255):muted,
        theme_save_error?Tr("Could not save theme","Не удалось сохранить тему"):Tr("Interface theme","Тема интерфейса"));
    if(button(Tr("Dark","Тёмная"),32,358,164,40,!light_theme))SetLightTheme(false);
    if(button(Tr("Light","Светлая"),212,358,164,40,light_theme))SetLightTheme(true);
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    ImGui::SetCursorScreenPos(pos(32,402));ImGui::SetWindowFontScale(scale*.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{4*scale,2*scale});
    ImGui::PushStyleColor(ImGuiCol_CheckMark,accent);
    bool allow_shared_jobs=shared_jobs::EnabledInSettings();
    if(ImGui::Checkbox(Tr("Share jobs by code","Обмен заказами по коду"),&allow_shared_jobs))
        shared_jobs_save_error=!shared_jobs::SetEnabled(allow_shared_jobs);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    if(shared_jobs_save_error){
        ImGui::SameLine();ImGui::TextUnformatted("!");
        if(ImGui::IsItemHovered())
            ImGui::SetTooltip("%s",Tr("Could not save job sharing setting","Не удалось сохранить настройку обмена заказами"));
    }
#endif
    text(32,keyboard_y,21,white,Tr("Keyboard shortcuts","Горячие клавиши"));
    constexpr float columns[]={32,318,604};
    constexpr float field_width=172,control_gap=8,reset_width=88,control_height=38;
    const float label_y=keyboard_y+36,control_y=keyboard_y+60;
    text(columns[0],label_y,15,muted,Tr("Open menu","Открыть меню"));
    text(columns[1],label_y,15,muted,Tr("Refresh cargo","Обновление грузов"));
    text(columns[2],label_y,15,muted,Tr("Refresh orders","Обновление заказов"));
    const auto menu_key=(capture==3?std::string(Tr("Press a shortcut...","Нажмите сочетание...")):BindingName(draft_menu))+"##menu";
    const auto a=(capture==1?std::string(Tr("Press a shortcut...","Нажмите сочетание...")):BindingName(draft_cargo))+"##cargo";
    const auto b=(capture==2?std::string(Tr("Press a shortcut...","Нажмите сочетание...")):BindingName(draft_freight))+"##freight";
    if(button(menu_key.c_str(),columns[0],control_y,field_width,control_height))capture=3;
    if(button(Tr("Default##menu","По умолч.##menu"),columns[0]+field_width+control_gap,control_y,reset_width,control_height)){draft_menu=hotkeys::Menu;capture=0;}
    if(button(a.c_str(),columns[1],control_y,field_width,control_height))capture=1;
    if(button(b.c_str(),columns[2],control_y,field_width,control_height))capture=2;
    if(button(Tr("Clear##cargo","Сброс##cargo"),columns[1]+field_width+control_gap,control_y,reset_width,control_height)){draft_cargo=0;capture=0;}
    if(button(Tr("Clear##freight","Сброс##freight"),columns[2]+field_width+control_gap,control_y,reset_width,control_height)){draft_freight=0;capture=0;}
    text(32,keyboard_y+108,15,muted,Tr("Select a field and press a shortcut. Esc cancels input.","Выберите поле и нажмите сочетание. Esc отменяет ввод."));
    const float warning_y=keyboard_y+126;
    draw->AddRectFilled(pos(32,warning_y),pos(872,warning_y+32),(light_theme?IM_COL32(255,241,202,255):IM_COL32(32,27,17,255)),8*scale);
    text(46,warning_y+8,15,(light_theme?IM_COL32(110,73,12,255):IM_COL32(235,190,85,255)),Tr("Forgot your shortcut? Close the game and delete CargoControl.ini next to the DLL.","Забыли клавиши? Закройте игру и удалите CargoControl.ini рядом с DLL."));
    button("?##restore-shortcuts",838,warning_y+3,26,26);
    if(ImGui::IsItemHovered()){
        ImGui::BeginTooltip();ImGui::PushTextWrapPos(420*scale);
        ImGui::TextUnformatted(Tr("Close the game and delete CargoControl.ini from bin/win_x64/plugins, next to Cargo Control's DLL. On the next launch, the menu shortcut returns to Ctrl + Alt + F9. All settings in this INI are reset. If the older CargoControlETS2.ini also exists, delete it too to prevent old action shortcuts from being imported.",
            "Закройте игру и удалите CargoControl.ini из bin/win_x64/plugins, рядом с DLL Cargo Control. При следующем запуске меню снова открывается по Ctrl + Alt + F9. Все настройки из этого INI будут сброшены. Если остался старый CargoControlETS2.ini, удалите его тоже, чтобы прежние сочетания действий не загрузились повторно."));
        ImGui::PopTextWrapPos();ImGui::EndTooltip();
    }
    text(32,681,14,error.empty()?muted:white,error.empty()?Tr("Save to apply your shortcuts.","Сохраните изменения горячих клавиш."):error.c_str());
    if(button(Tr("Save","Сохранить"),576,667,142,44,true)) {
        if(!hotkeys::PairAllowed(draft_cargo,draft_freight,draft_menu))error=Tr("Choose different shortcuts for the menu and actions.","Назначьте разные сочетания для меню и действий.");
        else { wchar_t values[160]{};swprintf_s(values,L"Menu=%u%cCargo=%u%cFreight=%u%c",unsigned(draft_menu),0,unsigned(draft_cargo),0,unsigned(draft_freight),0);
            if(!WritePrivateProfileSectionW(L"Bindings",values,ini.c_str()))error=Tr("Could not save settings.","Не удалось сохранить настройки.");
            else {menu_binding=draft_menu;cargo=draft_cargo;freight=draft_freight;error.clear();CloseMenu();menu_was_down=Held(menu_binding);}
        }
    }
    if(button(Tr("Close","Закрыть"),734,667,138,44))CloseMenu();
    ImGui::End();ImGui::PopStyleVar();
}
void DrawBusy(){
    const int action=operation.Active();if(!action)return;
    auto& io=ImGui::GetIO();const float scale=std::min(scale_percent/100.f,std::min((io.DisplaySize.x-32)/520.f,(io.DisplaySize.y-32)/176.f));
    const ImVec2 size{520*scale,176*scale};
    ImGui::GetBackgroundDrawList()->AddRectFilled({0,0},io.DisplaySize,IM_COL32(0,0,0,145));
    ImGui::SetNextWindowPos({io.DisplaySize.x*.5f,io.DisplaySize.y*.5f},ImGuiCond_Always,{.5f,.5f});
    ImGui::SetNextWindowSize(size);
    ImGui::Begin("##cargo-operation",nullptr,ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoInputs|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoScrollbar);
    const auto p=ImGui::GetWindowPos();auto* draw=ImGui::GetWindowDrawList();
    const ImVec2 center{p.x+40*scale,p.y+47*scale};
    draw->AddCircle(center,13*scale,IM_COL32(45,45,45,255),32,3*scale);
    const float phase=static_cast<float>(ImGui::GetTime())*4.f;
    draw->PathArcTo(center,13*scale,phase,phase+4.7f,28);draw->PathStroke(green,0,3*scale);
    const char* title=action==1?Tr("Refreshing trailer cargo...","Обновление грузов для прицепа..."):
        action==2?Tr("Refreshing job market...","Обновление рынка заказов..."):
        (action==3||action==5||action==8)?Tr("Reading loaded session...","Чтение загруженной сессии..."):
        action==6?Tr("Refreshing Road Trip offers...","Обновление заказов Road Trip..."):
        action==9?Tr("Refreshing coach offers...","Обновление автобусных рейсов..."):
                  Tr("Creating job...","Создание заказа...");
    draw->AddText(font,20*scale,{p.x+72*scale,p.y+34*scale},white,title);
    const char* body=action==8?Tr("Reading bus stations. The window will reopen automatically. Please wait.","Считываю автобусные станции. Окно откроется автоматически. Пожалуйста, подождите."):
        (action==3||action==5)?Tr("Reading cities, companies and cargo. The order window will reopen automatically. Please wait.","Считываю города, базы и грузы. Окно заказа откроется автоматически после завершения. Пожалуйста, подождите."):
        Tr("Updating offers. Please wait.","Обновление выполняется. Пожалуйста, подождите.");
    draw->AddText(font,17*scale,{p.x+28*scale,p.y+91*scale},muted,body,nullptr,(size.x-56*scale));
    if(progress_total){
        char count[160];sprintf_s(count,action==9?Tr("Stations processed: %llu / %llu","Обработано станций: %llu из %llu"):action==6?Tr("Offers processed: %llu / %llu","Обработано предложений: %llu из %llu"):Tr("Companies processed: %llu / %llu","Обработано баз: %llu из %llu"),progress_done,progress_total);
        draw->AddText(font,15*scale,{p.x+28*scale,p.y+124*scale},muted,count);
        const ImVec2 left{p.x+28*scale,p.y+151*scale},right{p.x+size.x-28*scale,p.y+157*scale};
        draw->AddRectFilled(left,right,IM_COL32(40,40,40,255),3*scale);
        draw->AddRectFilled(left,{left.x+(right.x-left.x)*float(progress_done)/float(progress_total),right.y},green,3*scale);
    }
    ImGui::End();
}
void DrawNotice() {
    auto& io=ImGui::GetIO();const float scale=std::min(scale_percent/100.f,std::min((io.DisplaySize.x-24)/900.f,(io.DisplaySize.y-24)/660.f));
    const float w=800*scale,body_width=(800-132-64)*scale;
    ImVec2 size=font->CalcTextSizeA(20*scale,body_width,body_width,notice.c_str());
    const float h=std::max(164*scale,size.y+76*scale);
    ImGui::SetNextWindowPos({io.DisplaySize.x/2,40*scale},ImGuiCond_Always,{.5f,0});ImGui::SetNextWindowSize({w,h});
    ImGui::Begin("##cargo-result",nullptr,ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoInputs|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoScrollbar);
    const auto p=ImGui::GetWindowPos();auto* draw=ImGui::GetWindowDrawList();
    draw->AddRectFilled(p,{p.x+4*scale,p.y+h},green);
    draw->AddText(font,16*scale,{p.x+24*scale,p.y+16*scale},green,"CARGO CONTROL");
    draw->AddText(font,20*scale,{p.x+24*scale,p.y+50*scale},white,notice.c_str(),nullptr,body_width);
    if(logo)draw->AddImageRounded(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(logo.Get())),{p.x+w-152*scale,p.y+h-116*scale},{p.x+w-20*scale,p.y+h-19*scale},{0,0},{1,1},IM_COL32_WHITE,10*scale);
    ImGui::End();
}
bool IsMouse(void* instance) {
    DIDEVICEINSTANCEW wide{};wide.dwSize=sizeof(wide);
    auto* mouse=static_cast<IDirectInputDevice8W*>(instance);
    if(SUCCEEDED(mouse->GetDeviceInfo(&wide)))return IsEqualGUID(wide.guidInstance,GUID_SysMouse) || GET_DIDEVICE_TYPE(wide.dwDevType)==DI8DEVTYPE_MOUSE;
    DIDEVICEINSTANCEA ansi{};ansi.dwSize=sizeof(ansi);
    return SUCCEEDED(static_cast<IDirectInputDevice8A*>(instance)->GetDeviceInfo(&ansi)) && GET_DIDEVICE_TYPE(ansi.dwDevType)==DI8DEVTYPE_MOUSE;
}
void FeedButtons(const std::array<bool,5>& before) {
    auto& io=ImGui::GetIO();io.AddMousePosEvent(pointer.x,pointer.y);
    for(unsigned i=0;i<before.size();++i)if(before[i]!=pointer.buttons[i])io.AddMouseButtonEvent(i,pointer.buttons[i]);
    if(pointer.wheel) {io.AddMouseWheelEvent(0,pointer.wheel);pointer.wheel=0;}
}
HRESULT STDMETHODCALLTYPE MouseStateBridge(void* instance,DWORD size,LPVOID bytes) {
    ++callbacks;++input_calls;const HRESULT result=previous_mouse_state(instance,size,bytes);
    if(!stopping && SUCCEEDED(result) && bytes && (size==sizeof(DIMOUSESTATE)||size==sizeof(DIMOUSESTATE2))) {
        std::lock_guard<std::recursive_mutex> guard(mutex);
        if(context && menu && GetForegroundWindow()==game && IsMouse(instance)) {
            ContextScope scope;
            if(mouse_source==MouseSource::None){mouse_source=MouseSource::State;Log("Menu mouse input: DirectInput state.");}
            const auto before=pointer.buttons;pointer.State(bytes,size,mouse_source==MouseSource::State);FeedButtons(before);
        }
    }
    --callbacks;return result;
}
HRESULT STDMETHODCALLTYPE MouseDataBridge(void* instance,DWORD stride,LPDIDEVICEOBJECTDATA bytes,LPDWORD count,DWORD flags) {
    ++callbacks;++input_calls;const DWORD capacity=count?*count:0;
    const HRESULT result=previous_mouse_data(instance,stride,bytes,count,flags);
    if(!stopping && SUCCEEDED(result) && bytes && count && *count<=capacity && *count<=65536 && (stride==sizeof(DIDEVICEOBJECTDATA)||stride==16)) {
        std::lock_guard<std::recursive_mutex> guard(mutex);
        if(context && menu && GetForegroundWindow()==game && IsMouse(instance)) {
            ContextScope scope;
            if(mouse_source==MouseSource::None && *count && !(flags&DIGDD_PEEK)){mouse_source=MouseSource::Buffered;Log("Menu mouse input: buffered DirectInput.");}
            for(DWORD i=0;i<*count;++i) {
                auto* record=reinterpret_cast<unsigned char*>(bytes)+i*stride;
                DIDEVICEOBJECTDATA event{};std::memcpy(&event,record,stride);
                const auto before=pointer.buttons;pointer.Event(event,mouse_source==MouseSource::Buffered && !(flags&DIGDD_PEEK));FeedButtons(before);
                std::memcpy(record,&event,stride);
            }
        }
    }
    --callbacks;return result;
}
bool InstallMouseHooks() {
    ComPtr<IDirectInput8W> input;ComPtr<IDirectInputDevice8W> mouse;
    if(FAILED(DirectInput8Create(GetModuleHandleW(nullptr),DIRECTINPUT_VERSION,IID_IDirectInput8W,reinterpret_cast<void**>(input.GetAddressOf()),nullptr)) ||
       FAILED(input->CreateDevice(GUID_SysMouse,&mouse,nullptr)))return false;
    auto** table=*reinterpret_cast<void***>(mouse.Get());mouse_state_site=table[9];mouse_data_site=table[10];
    if(MH_CreateHook(mouse_state_site,reinterpret_cast<void*>(MouseStateBridge),reinterpret_cast<void**>(&previous_mouse_state))!=MH_OK)return false;
    mouse_state_hook=true;
    if(MH_CreateHook(mouse_data_site,reinterpret_cast<void*>(MouseDataBridge),reinterpret_cast<void**>(&previous_mouse_data))!=MH_OK)return false;
    mouse_data_hook=true;
    return MH_EnableHook(mouse_state_site)==MH_OK && MH_EnableHook(mouse_data_site)==MH_OK;
}
void DisableMouseHooks() {
    if(mouse_state_hook)MH_DisableHook(mouse_state_site);if(mouse_data_hook)MH_DisableHook(mouse_data_site);
}
void RemoveMouseHooks() {
    if(mouse_state_hook)MH_RemoveHook(mouse_state_site);if(mouse_data_hook)MH_RemoveHook(mouse_data_site);
    mouse_state_hook=mouse_data_hook=false;mouse_state_site=mouse_data_site=nullptr;
}
HRESULT STDMETHODCALLTYPE PresentBridge(IDXGISwapChain* chain,UINT sync,UINT flags) {
    ++callbacks; ++present_calls;
    if(!stopping && !(flags&DXGI_PRESENT_TEST)) RenderFrame(chain);
    const HRESULT result=previous_present(chain,sync,flags);
    if(SUCCEEDED(result) && !(flags&DXGI_PRESENT_TEST)){
        std::lock_guard<std::recursive_mutex> guard(mutex);
        if(busy_drawn && busy_chain==chain){operation.Presented();busy_drawn=false;busy_chain=nullptr;}
    }
    if(result==DXGI_ERROR_DEVICE_REMOVED || result==DXGI_ERROR_DEVICE_RESET) {
        std::lock_guard<std::recursive_mutex> guard(mutex);ReleaseRenderer();
    }
    --callbacks;return result;
}
}
void RenderFrame(IDXGISwapChain* chain,bool allow_hidden,bool preview_menu,int preview_page) {
    std::lock_guard<std::recursive_mutex> guard(mutex);
    if(stopping || !chain)return;
    DXGI_SWAP_CHAIN_DESC desc{};if(FAILED(chain->GetDesc(&desc)))return;
    DWORD pid=0;GetWindowThreadProcessId(desc.OutputWindow,&pid);
    if(pid!=GetCurrentProcessId() || (!allow_hidden && (!IsWindowVisible(desc.OutputWindow) || IsIconic(desc.OutputWindow))))return;
    RECT rect{};GetClientRect(desc.OutputWindow,&rect);if(rect.right<320 || rect.bottom<200)return;
    if(context && game!=desc.OutputWindow)return; // Ignore secondary swap chains.
    if(!context && !StartRenderer(chain,desc))return;
    ContextScope scope;
    const bool focused=GetForegroundWindow()==game || allow_hidden;
    if(session_ready && reopen_catalog && focused){reopen_catalog=false;menu_page=reopen_page;OpenMenu();}
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    if(libraryDialog)return;
#endif
    if(!allow_hidden) Poll(focused);
    ApplyTheme();ImGui_ImplDX11_NewFrame();auto& io=ImGui::GetIO();
    if(menu&&focused) {
        pointer.Resize(float(rect.right),float(rect.bottom));io.DisplaySize={float(rect.right),float(rect.bottom)};
        io.AddMousePosEvent(pointer.x,pointer.y); // Never poll the game's recentered OS cursor.
    } else ImGui_ImplWin32_NewFrame();
    const auto now_tick=GetTickCount64();io.DeltaTime=last_frame_time?std::clamp(float(now_tick-last_frame_time)/1000.f,.001f,.25f):1.f/60;
    last_frame_time=now_tick;io.MouseDrawCursor=menu&&focused;
    if(allow_hidden) { io.ClearInputKeys();io.ClearInputMouse();io.MousePos={-FLT_MAX,-FLT_MAX}; }
    ImGui::NewFrame();
    const bool visible_notice=focused&&!operation.Active()&&!menu&&!preview_menu&&!notice.empty();
    const bool alive=lifetime.Tick(GetTickCount64(),visible_notice);
    if(!operation.Active()&&(menu || preview_menu)&&focused)DrawMenu(allow_hidden&&preview_menu?preview_page:-1);else if(alive&&visible_notice)DrawNotice();
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    if(!allow_hidden){
        auto& picker=shared_jobs::ui::exchangeUI;
        if(menu && picker.pick && !picker.posted){
            picker.posted=LibraryMessage() && PostMessageW(game,LibraryMessage(),0,0);
            if(!picker.posted){picker.pick=false;picker.failed=true;}
        }
#ifdef CARGO_CONTROL_DIRECT_PICKUP
        if(auto r=std::exchange(direct_pickup::confirmed,std::nullopt);r && menu && focused && session_ready && !operation.Active()){
            CloseMenu();
            direct_pickup::Submit(*r);
        }
#endif
    }
#endif
    const bool loading=focused && session_ready && operation.Active();
    if(loading)DrawBusy();
    ImGui::Render();
    if(ImGui::GetDrawData()->TotalVtxCount==0)return;
    ComPtr<ID3D11Texture2D> backbuffer;ComPtr<ID3D11RenderTargetView> target;
    if(FAILED(chain->GetBuffer(0,IID_PPV_ARGS(&backbuffer))))return;
    D3D11_TEXTURE2D_DESC back_desc{};backbuffer->GetDesc(&back_desc);
    D3D11_RENDER_TARGET_VIEW_DESC view{};view.ViewDimension=back_desc.SampleDesc.Count>1?D3D11_RTV_DIMENSION_TEXTURE2DMS:D3D11_RTV_DIMENSION_TEXTURE2D;
    view.Format=back_desc.Format;
    if(view.Format==DXGI_FORMAT_R8G8B8A8_UNORM_SRGB)view.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    if(view.Format==DXGI_FORMAT_B8G8R8A8_UNORM_SRGB)view.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
    if(FAILED(device->CreateRenderTargetView(backbuffer.Get(),&view,&target)))return;
    ID3D11RenderTargetView* previous[8]{};ComPtr<ID3D11DepthStencilView> depth;
    gpu->OMGetRenderTargets(8,previous,depth.GetAddressOf());
    auto* rtv=target.Get();gpu->OMSetRenderTargets(1,&rtv,nullptr);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    gpu->OMSetRenderTargets(8,previous,depth.Get());for(auto* view:previous)if(view)view->Release();
    ++rendered;
    busy_drawn=loading;busy_chain=loading?chain:nullptr;
    if(allow_hidden && loading)operation.Presented(); // Offscreen tests simulate the successful present.
}
bool Initialize(const std::filesystem::path& directory,Logger log,bool install_hook) {
    std::lock_guard<std::recursive_mutex> guard(mutex);logger=log;ini=directory/L"CargoControl.ini";
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    shared_jobs::Initialize(directory);
    shared_jobs_save_error=false;
#endif
    const auto read_ini=SettingsReadPath(directory);
    wchar_t theme_value[16]{};
    GetPrivateProfileStringW(L"Interface",L"Theme",L"Dark",theme_value,16,ini.c_str());
    light_theme=_wcsicmp(theme_value,L"Light")==0;theme_save_error=false;
    wchar_t generation_value[32]{};
    GetPrivateProfileStringW(L"Generation",L"OwnedTrailerMode",L"optimized",generation_value,32,ini.c_str());
    generation_mode=ParseOwnedGenerationMode(generation_value);generation_save_error=false;
    scale_percent=std::clamp(static_cast<int>(GetPrivateProfileIntW(L"Interface",L"ScalePercent",130,ini.c_str())),75,300);scale_save_error=language_save_error=false;
    menu_binding=hotkeys::MenuBinding(GetPrivateProfileIntW(L"Bindings",L"Menu",hotkeys::Menu,ini.c_str()));
    cargo=hotkeys::Valid(GetPrivateProfileIntW(L"Bindings",L"Cargo",0,read_ini.c_str()));
    freight=hotkeys::Valid(GetPrivateProfileIntW(L"Bindings",L"Freight",0,read_ini.c_str()));
    if(cargo==menu_binding)cargo=0;if(!hotkeys::PairAllowed(cargo,freight,menu_binding))freight=0;
    draft_menu=menu_binding;draft_cargo=cargo;draft_freight=freight;
    stopping=false;session_ready=false;menu_press_pending=diagnostic_key_down=false;operation.Complete();busy_chain=nullptr;busy_drawn=reopen_catalog=false;menu_page=0;menu=false;capture=0;rendered=0;present_calls=0;input_calls=0;
    startup=static_cast<StartPage>(GetPrivateProfileIntW(L"Interface",L"StartPage",0,ini.c_str()));
    if(!AvailableStart(startup))startup=StartPage::Markets;
    switch(startup){
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    case StartPage::Manual: case StartPage::Code: case StartPage::Convoys: case StartPage::Logistic:
        menu_page=1;
        shared_jobs::ui::state.page=static_cast<shared_jobs::ui::State::Page>(static_cast<int>(startup)-1);
        break;
#endif
    case StartPage::Settings:menu_page=4;break;
    case StartPage::Buses:menu_page=3;break;
    case StartPage::RoadTrip:menu_page=2;break;
    default:break;
    }
    if(!install_hook)return true;
    WNDCLASSW cls{};cls.lpfnWndProc=DefWindowProcW;cls.hInstance=GetModuleHandleW(nullptr);cls.lpszClassName=L"QSCargoDxProbe";
    RegisterClassW(&cls);HWND probe=CreateWindowExW(0,cls.lpszClassName,L"",WS_POPUP,0,0,8,8,nullptr,nullptr,cls.hInstance,nullptr);
    DXGI_SWAP_CHAIN_DESC desc{};desc.BufferCount=1;desc.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BufferDesc.Width=8;desc.BufferDesc.Height=8;desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.OutputWindow=probe;desc.SampleDesc.Count=1;desc.Windowed=TRUE;desc.SwapEffect=DXGI_SWAP_EFFECT_DISCARD;
    ComPtr<IDXGISwapChain> chain;ComPtr<ID3D11Device> temp_device;ComPtr<ID3D11DeviceContext> temp_context;
    HRESULT hr=D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&desc,&chain,&temp_device,nullptr,&temp_context);
    if(FAILED(hr))hr=D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&desc,&chain,&temp_device,nullptr,&temp_context);
    bool ok=false;
    if(SUCCEEDED(hr)) {
        present_site=(*reinterpret_cast<void***>(chain.Get()))[8];
        const auto init=MH_Initialize();minhook_owned=init==MH_OK;
        if(init==MH_OK || init==MH_ERROR_ALREADY_INITIALIZED) {
            if(MH_CreateHook(present_site,reinterpret_cast<void*>(PresentBridge),reinterpret_cast<void**>(&previous_present))==MH_OK) {
                hook_owned=true;ok=InstallMouseHooks() && MH_EnableHook(present_site)==MH_OK;
            }
        }
    }
    chain.Reset();temp_context.Reset();temp_device.Reset();if(probe)DestroyWindow(probe);UnregisterClassW(cls.lpszClassName,cls.hInstance);
    if(!ok) {
        DisableMouseHooks();RemoveMouseHooks();if(hook_owned)MH_RemoveHook(present_site);if(minhook_owned)MH_Uninitialize();hook_owned=minhook_owned=false;
        stopping=true;Log("DirectX 11 interface failed to initialize. No external-window fallback enabled.");
    } else Log("DirectX 11 Present hook enabled; awaiting the game swap chain.");
    return ok;
}
void Notify(const std::wstring& text) { std::lock_guard<std::recursive_mutex> guard(mutex);notice=Utf8(text);lifetime.Start(); }
void SetSessionReady(bool ready) {
    std::lock_guard<std::recursive_mutex> guard(mutex);
    const bool key_down=Down(menu_binding&255);
    if(key_down && !diagnostic_key_down){
        char status[220]{};
        std::snprintf(status,sizeof(status),"Menu key: match=%d ready=%d focus=%d busy=%d frames=%llu presents=%llu",
            int(Held(menu_binding)),int(ready),int(game && GetForegroundWindow()==game),int(operation.Active()),
            static_cast<unsigned long long>(rendered),static_cast<unsigned long long>(present_calls.load()));
        Log(status);
    }
    diagnostic_key_down=key_down;
    if(!ready)menu_press_pending=false;
    if(session_ready!=ready)Log(ready?"Menu session ready.":"Menu session suspended.");
    session_ready=ready;
    if(!ready){
        if(menu)CloseMenu();
        reopen_catalog=false;
    }
}
void Request(int action) {
    std::lock_guard<std::recursive_mutex> guard(mutex);
    if(!session_ready)return;
    bool allowed=action==1 || action==2;
#ifdef CARGO_CONTROL_COACHES
    allowed=allowed || (coaches::Visible()&&action>=8&&action<=10);
#endif
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    allowed=allowed || action==3 || action==4;
#endif
#ifdef CARGO_CONTROL_ROAD_TRIP
    allowed=allowed || (road_trip::Visible()&&action>=5&&action<=7);
#endif
    if(allowed && operation.Request(action,GetTickCount64())){
        notice.clear();busy_drawn=false;busy_chain=nullptr;progress_done=progress_total=0;
        if(action>=5)CloseMenu();
        Log(("Operation queued: action="+std::to_string(action)+"; waiting for visible feedback frames.").c_str());
    }
}
int Tick(bool ready) {std::lock_guard<std::recursive_mutex> guard(mutex);const auto action=operation.Take(!ready,GetTickCount64());if(action)Log(("Operation started after feedback: action="+std::to_string(action)+".").c_str());return action;}
void FinishAction(bool show_catalog,int page){std::lock_guard<std::recursive_mutex> guard(mutex);if(operation.Active())Log("Operation feedback completed.");operation.Complete();busy_drawn=false;busy_chain=nullptr;progress_done=progress_total=0;reopen_catalog=show_catalog&&session_ready;reopen_page=page;}
void SetProgress(std::uint64_t done,std::uint64_t total){std::lock_guard<std::recursive_mutex> guard(mutex);progress_total=total;progress_done=std::min(done,total);}
void CancelPending(){FinishAction(false);}
bool LightTheme(){std::lock_guard<std::recursive_mutex> guard(mutex);return light_theme;}
OwnedGenerationMode GenerationMode(){return generation_mode.load();}
bool SetGenerationMode(OwnedGenerationMode mode){
    std::lock_guard<std::recursive_mutex> guard(mutex);
    if(mode!=OwnedGenerationMode::Optimized&&mode!=OwnedGenerationMode::Disabled&&mode!=OwnedGenerationMode::Stock)return false;
    generation_save_error=!WritePrivateProfileStringW(L"Generation",L"OwnedTrailerMode",OwnedGenerationModeValue(mode),ini.c_str());
    if(generation_save_error)return false;
    generation_mode=mode;return true;
}
bool SetLightTheme(bool light){
    std::lock_guard<std::recursive_mutex> guard(mutex);
    theme_save_error=!WritePrivateProfileStringW(L"Interface",L"Theme",light?L"Light":L"Dark",ini.c_str());
    if(theme_save_error)return false;
    light_theme=light;return true;
}
int ScalePercent(){std::lock_guard<std::recursive_mutex> guard(mutex);return scale_percent;}
bool SetScalePercent(int percent){
    std::lock_guard<std::recursive_mutex> guard(mutex);percent=std::clamp(percent,75,300);
    const auto value=std::to_wstring(percent);
    scale_save_error=!WritePrivateProfileStringW(L"Interface",L"ScalePercent",value.c_str(),ini.c_str());
    if(scale_save_error)return false;
    scale_percent=percent;return true;
}
Diagnostics Inspect() { std::lock_guard<std::recursive_mutex> guard(mutex);return {rendered,present_calls.load(),input_calls.load(),logo!=nullptr,context!=nullptr,operation.Active(),menu}; }
void Shutdown() {
    stopping=true;
    DisableMouseHooks();
    if(hook_owned)MH_DisableHook(present_site);
    // Disabling prevents new entries. Let already-running Present calls finish before freeing their trampoline.
    while(callbacks.load())Sleep(1);
    std::lock_guard<std::recursive_mutex> guard(mutex);ReleaseRenderer();
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    shared_jobs::Shutdown();
    shared_jobs::ui::state={};
#endif
    RemoveMouseHooks();if(hook_owned)MH_RemoveHook(present_site);if(minhook_owned)MH_Uninitialize();hook_owned=minhook_owned=false;
    operation.Complete();busy_chain=nullptr;busy_drawn=reopen_catalog=false;notice.clear();keys.fill(false);menu_was_down=cargo_down=freight_down=false;
    previous_present=nullptr;present_site=nullptr;logger=nullptr;
}
}

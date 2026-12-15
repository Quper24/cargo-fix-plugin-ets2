#include "overlay_ui.h"
#include <chrono>
#include <windows.h>
#include <psapi.h>
#include "branding.h"
#include "brand_palette.h"
#include "notifications.h"
#ifdef CARGO_CONTROL_COACHES
#include "coaches.h"
#endif
#include "menu_pointer.h"
#ifdef CARGO_CONTROL_ROAD_TRIP
#include "road_trip.h"
#endif
#ifdef CARGO_CONTROL_CUSTOM_JOBS
#include "custom_jobs.h"
#include "shared_jobs.h"
#include "shared_jobs_ui.h"
#endif
#include <Windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>
#include <gdiplus.h>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <cstring>
#include <algorithm>
#include <imgui.h>
using Microsoft::WRL::ComPtr;
#define Check(ok) do { if(!(ok)) { std::fprintf(stderr,"DX11 check failed: line %d, error %lu\n",__LINE__,GetLastError());std::exit(1); } }while(0)
void Log(const char* s) { std::puts(s); }
WNDPROC chained_previous = nullptr;
unsigned chained_calls = 0;
LRESULT CALLBACK ChainedProcedure(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    ++chained_calls;
    return CallWindowProcW(chained_previous, hwnd, msg, w, l);
}
void Capture(ID3D11Device* dev,ID3D11DeviceContext* gpu,IDXGISwapChain* chain,const wchar_t* path,bool menu_pixels=false,bool progress=false,bool catalog=false) {
    ComPtr<ID3D11Texture2D> back,copy;Check(SUCCEEDED(chain->GetBuffer(0,IID_PPV_ARGS(&back))));
    D3D11_TEXTURE2D_DESC desc{};back->GetDesc(&desc);desc.Usage=D3D11_USAGE_STAGING;desc.BindFlags=0;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;desc.MiscFlags=0;
    Check(SUCCEEDED(dev->CreateTexture2D(&desc,nullptr,&copy)));gpu->CopyResource(copy.Get(),back.Get());
    D3D11_MAPPED_SUBRESOURCE map{};Check(SUCCEEDED(gpu->Map(copy.Get(),0,D3D11_MAP_READ,0,&map)));
    const auto* pixel=static_cast<unsigned char*>(map.pData);size_t green=0;
    for(UINT y=0;y<desc.Height;++y)for(UINT x=0;x<desc.Width;++x) {
        const auto* p=pixel+y*map.RowPitch+x*4;if(p[1]>160 && p[1]>p[0]+10 && p[1]>p[2]+10)++green;
    }
    Check(green>(progress?50:500));
    const float menu_scale=std::min(overlay_ui::ScalePercent()/100.f,std::min((desc.Width-24.f)/1136.f,(desc.Height-24.f)/760.f));
    // Map logical sidebar and market regions to the fitted menu.
    auto menu_x=[&](float x){return static_cast<unsigned>((desc.Width-1136*menu_scale)*.5f+x*menu_scale);};
    auto menu_y=[&](float y){return static_cast<unsigned>((desc.Height-760*menu_scale)*.5f+y*menu_scale);};
    if(menu_pixels) {
        const auto* p=pixel+menu_y(303)*map.RowPitch+menu_x(305)*4;
        Check(p[2]==brand_palette::Red && p[1]==brand_palette::Green && p[0]==brand_palette::Blue);
        unsigned label_pixels=0;
        for(unsigned y=menu_y(290);y<menu_y(322);++y)for(unsigned x=menu_x(342);x<menu_x(546);++x){
            const auto* q=pixel+y*map.RowPitch+x*4;
            if(q[0]<50 && q[1]<50 && q[2]<50)++label_pixels;
        }
        Check(label_pixels>20); // The green button must contain an actual readable label.
    }
    if(menu_pixels || catalog){
        unsigned accent_logo=0,white_logo=0,white_title=0;
        for(unsigned y=menu_y(47);y<menu_y(85);++y)for(unsigned x=menu_x(18);x<menu_x(224);++x){
            const auto* q=pixel+y*map.RowPitch+x*4;if(q[0]>222 && q[1]>222 && q[2]>222)++white_title;
        }
#ifdef CARGO_CONTROL_CUSTOM_JOBS
        const auto& ui=shared_jobs::ui::state;
        const bool badge=catalog && !ui.badge_pixels.empty() && (ui.page==shared_jobs::ui::State::Page::Logistic || ui.page==shared_jobs::ui::State::Page::Convoys);
#else
        const bool badge=false;
#endif
        for(unsigned y=menu_y(badge?3:548);y<menu_y(badge?103:622);++y)for(unsigned x=menu_x(badge?262:68);x<menu_x(badge?362:168);++x){
            const auto* q=pixel+y*map.RowPitch+x*4;
            if(q[1]>160 && q[1]>q[0]+10 && q[1]>q[2]+10)++accent_logo;
            if(q[0]>222 && q[1]>222 && q[2]>222)++white_logo;
        }
        Check(accent_logo>10 && white_logo>100 && white_title>200);
    } // Real branded pixels must reach the DX11 backbuffer.
    if(path) {
        Gdiplus::Bitmap image(desc.Width,desc.Height,map.RowPitch,PixelFormat32bppRGB,const_cast<BYTE*>(pixel));
        UINT count=0,size=0;Gdiplus::GetImageEncodersSize(&count,&size);std::vector<BYTE> buf(size);
        auto* enc=reinterpret_cast<Gdiplus::ImageCodecInfo*>(buf.data());Gdiplus::GetImageEncoders(count,size,enc);
        bool saved=false;for(UINT i=0;i<count;++i)if(wcscmp(enc[i].MimeType,L"image/png")==0){saved=image.Save(path,&enc[i].Clsid)==Gdiplus::Ok;break;}Check(saved);
    }
    gpu->Unmap(copy.Get(),0);
}
int wmain(int argc,wchar_t** argv) {
    const auto settings_dir=std::filesystem::temp_directory_path()/(L"CargoControl-ui-check-"+std::to_wstring(GetCurrentProcessId()));
    Check(std::filesystem::create_directory(settings_dir));
    const auto settings=settings_dir/L"CargoControl.ini";
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    shared_jobs::Initialize(settings_dir);
    Check(shared_jobs::Enabled()); // The downloaded DLL needs no INI.
    shared_jobs::Shutdown();
    Check(!std::filesystem::exists(settings));
#endif
    notifications::Initialize(settings_dir);
    Check(notifications::SetLanguage(interface_language::Choice::Russian));
    Check(branding::Initialize());
    ImFontAtlas language_atlas;
    wchar_t windows[MAX_PATH]{};GetWindowsDirectoryW(windows,MAX_PATH);
    const auto font_path=std::filesystem::path(windows)/L"Fonts"/L"seguisb.ttf";
    auto* language_font=language_atlas.AddFontFromFileTTF(font_path.string().c_str(),36.f,nullptr,interface_language::GlyphRanges);
    Check(language_font && language_atlas.Build());
    Check(language_font->FindGlyphNoFallback(0x2192));
    for(const auto& entry:localization::Catalog())for(const auto& text:entry.second){
        const int count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.c_str(),-1,nullptr,0);
        Check(count>0);std::wstring wide(count,0);
        MultiByteToWideChar(CP_UTF8,0,text.c_str(),-1,wide.data(),count);
        for(const auto c:wide)if(c>=32){
            if(!language_font->FindGlyphNoFallback(c))std::fprintf(stderr,"Missing font glyph U+%04X\n",unsigned(c));
            Check(language_font->FindGlyphNoFallback(c));
        }
    }
    std::vector<unsigned char> logo_pixels;
    Check(branding::LogoPixels(192,141,logo_pixels));
    unsigned transparent=0,opaque=0;
    for(std::size_t i=3;i<logo_pixels.size();i+=4){transparent+=logo_pixels[i]==0;opaque+=logo_pixels[i]==255;}
    Check(transparent>100 && opaque>100);
    WNDCLASSW cls{};cls.lpfnWndProc=DefWindowProcW;cls.hInstance=GetModuleHandleW(nullptr);cls.lpszClassName=L"QSCargoOfflineDx11";Check(RegisterClassW(&cls));
    HWND window=CreateWindowExW(0,cls.lpszClassName,L"",WS_POPUP,0,0,1024,768,nullptr,nullptr,cls.hInstance,nullptr);Check(window);
    const auto original_proc=GetWindowLongPtrW(window,GWLP_WNDPROC);
    DXGI_SWAP_CHAIN_DESC desc{};desc.BufferCount=1;desc.BufferDesc.Width=1024;desc.BufferDesc.Height=768;desc.BufferDesc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;desc.OutputWindow=window;desc.SampleDesc.Count=1;desc.Windowed=TRUE;
    ComPtr<IDXGISwapChain> chain;ComPtr<ID3D11Device> dev;ComPtr<ID3D11DeviceContext> gpu;
    const bool hardware=argc==2 && !wcscmp(argv[1],L"--bench-gpu");
    Check(SUCCEEDED(D3D11CreateDeviceAndSwapChain(nullptr,hardware?D3D_DRIVER_TYPE_HARDWARE:D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&desc,&chain,&dev,nullptr,&gpu)));
    auto render=[&](bool menu=false,int page=-1){
        ComPtr<ID3D11Texture2D> back;ComPtr<ID3D11RenderTargetView> view;
        Check(SUCCEEDED(chain->GetBuffer(0,IID_PPV_ARGS(&back))));
        D3D11_RENDER_TARGET_VIEW_DESC target{};target.ViewDimension=D3D11_RTV_DIMENSION_TEXTURE2D;target.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
        Check(SUCCEEDED(dev->CreateRenderTargetView(back.Get(),&target,&view)));
        const float clear[]={.025f,.025f,.025f,1};gpu->ClearRenderTargetView(view.Get(),clear);
        overlay_ui::RenderFrame(chain.Get(),true,menu,page);
    };
    Check(overlay_ui::Initialize(settings_dir,Log,false));
    overlay_ui::Request(2);
    Check(overlay_ui::Inspect().operation==0 && overlay_ui::Tick(false)==0);
    overlay_ui::SetSessionReady(true);
    overlay_ui::Request(2);
    overlay_ui::SetSessionReady(false);
    Check(overlay_ui::Tick(false)==2); // Reject even if no progress frames were shown.
    overlay_ui::FinishAction(true);
    overlay_ui::SetSessionReady(true);
    render();
    Check(overlay_ui::Inspect().operation==0 && !overlay_ui::Inspect().menu);
    if(hardware || (argc==2 && !wcscmp(argv[1],L"--bench"))){
        D3D11_QUERY_DESC query{D3D11_QUERY_EVENT,0};
        ComPtr<ID3D11Query> done;
        Check(SUCCEEDED(dev->CreateQuery(&query,&done)));
        auto drain=[&]{
            gpu->End(done.Get());
            gpu->Flush();
            while(gpu->GetData(done.Get(),nullptr,0,0)==S_FALSE)SwitchToThread();
        };
        for(bool visible:{false,true,false,true,false}){
            for(int i=0;i<60;++i)overlay_ui::RenderFrame(chain.Get(),true,visible,0);
            for(int pass=0;pass<2;++pass){
                drain();
                auto start=std::chrono::steady_clock::now();
                for(int i=0;i<300;++i){overlay_ui::RenderFrame(chain.Get(),true,visible,0);if(i%3==2)drain();}
                double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
                PROCESS_MEMORY_COUNTERS_EX mem{};
                Check(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&mem),sizeof(mem)));
                std::fprintf(stderr,"%s menu=%d %.3f ms/frame %.2f MiB private\n",hardware?"GPU":"WARP",visible,ms/300,mem.PrivateUsage/1048576.);
            }
        }
        overlay_ui::Shutdown();
        notifications::Shutdown();
        std::filesystem::remove_all(settings_dir);
        return 0;
    }
    Check(overlay_ui::ScalePercent()==130);
    Check(!overlay_ui::LightTheme());
    Check(overlay_ui::GenerationMode()==OwnedGenerationMode::Optimized);
    for(auto mode:{OwnedGenerationMode::Disabled,OwnedGenerationMode::Stock,OwnedGenerationMode::Optimized}){
        Check(overlay_ui::SetGenerationMode(mode));Check(overlay_ui::GenerationMode()==mode);
        wchar_t value[32]{};GetPrivateProfileStringW(L"Generation",L"OwnedTrailerMode",L"",value,32,settings.c_str());
        Check(std::wstring(value)==OwnedGenerationModeValue(mode));
    }
    Check(!overlay_ui::SetGenerationMode(static_cast<OwnedGenerationMode>(999)));
    Check(overlay_ui::GenerationMode()==OwnedGenerationMode::Optimized);
    overlay_ui::Request(2);overlay_ui::SetProgress(123,1000);Check(overlay_ui::Tick()==0); // Feedback must be rendered before work starts.
    for(int i=0;i<3;++i)render();Sleep(160);
    Check(overlay_ui::Inspect().operation==2);
    overlay_ui::Request(1);Check(overlay_ui::Tick()==2 && overlay_ui::Tick()==0); // Duplicate action is ignored.
    overlay_ui::FinishAction();Check(overlay_ui::Inspect().operation==0);
    overlay_ui::Request(1);overlay_ui::CancelPending();Check(overlay_ui::Tick()==0);
    D3D11_VIEWPORT viewport{11,12,333,222,.2f,.8f};gpu->RSSetViewports(1,&viewport);
    for(int i=0;i<3;++i)render(true);
    const auto status=overlay_ui::Inspect();Check(status.ready && status.logo && status.frames>0);
    D3D11_VIEWPORT restored{};UINT n=1;gpu->RSGetViewports(&n,&restored);Check(n==1 && !std::memcmp(&restored,&viewport,sizeof(viewport)));
    Capture(dev.Get(),gpu.Get(),chain.Get(),argc>1?argv[1]:nullptr,true);
    Check(!IsWindowVisible(window)); // No desktop UI was shown by the test.
    Check(SUCCEEDED(chain->ResizeBuffers(0,3440,1440,DXGI_FORMAT_UNKNOWN,0)));
    SetWindowPos(window,nullptr,0,0,3440,1440,SWP_NOACTIVATE|SWP_NOZORDER);
    for(int i=0;i<3;++i)render(true);
    Capture(dev.Get(),gpu.Get(),chain.Get(),argc>12?argv[12]:nullptr,true);
    Check(SUCCEEDED(chain->ResizeBuffers(0,1280,720,DXGI_FORMAT_UNKNOWN,0)));
    SetWindowPos(window,nullptr,0,0,1280,720,SWP_NOACTIVATE|SWP_NOZORDER);
    overlay_ui::Notify(L"Биржа грузов\nДобавлено заказов: 12 480. Доступно запусков: 2 из 3.");
    for(int i=0;i<3;++i)render();
    Capture(dev.Get(),gpu.Get(),chain.Get(),argc>2?argv[2]:nullptr);
    Check(SUCCEEDED(chain->ResizeBuffers(0,1024,768,DXGI_FORMAT_B8G8R8A8_UNORM_SRGB,0)));
    SetWindowPos(window,nullptr,0,0,1024,768,SWP_NOACTIVATE|SWP_NOZORDER);
    for(int i=0;i<3;++i)render(true);
    Capture(dev.Get(),gpu.Get(),chain.Get(),nullptr,true); // Exact same palette on an sRGB backbuffer.
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    custom_jobs::Catalog fixture;
    fixture.cargos.push_back({"cargo.mod_cargo9","Соль"});
    fixture.companies.push_back({"company.volatile.mod_depot.mod_city","mod_city","FedEx",{"cargo.mod_cargo9"},{},"Анн-Арбор","michigan","Мичиган"});
    fixture.companies.push_back({"company.volatile.other_base.other_city","other_city","Pepsi",{}, {"cargo.mod_cargo9"},"Кенора","ontario","Онтарио"});
    custom_jobs::PreviewCatalog(std::move(fixture));
    {
        using namespace shared_jobs;
        auto& menu=ui::state;
        menu.page=ui::State::Page::Convoys;
        menu.session=custom_jobs::Snapshot()->session;
        menu.next_convoy_refresh=DBL_MAX;
        menu.company_id="vtc-preview";
        menu.companies={{menu.company_id,"Quper Simulator","",1,1}};
        menu.badge_key=menu.company_id+":1";
        std::vector<unsigned char> badge;
        Check(branding::LogoPixels(64,64,badge));
        menu.badge_pixels.assign(reinterpret_cast<const char*>(badge.data()),badge.size());
        menu.companies_loaded=menu.convoys_loaded=true;
        const Job job{false,"company.volatile.mod_depot.mod_city","company.volatile.other_base.other_city",
                      "cargo.mod_cargo9",false,false};
        menu.convoys={
            {"evening",{"Вечерний конвой","Сбор у базы.\nЕдем через объездную.","12.12.2026 21:00","12.12.2026 22:30"},{{"first",job}}},
            {"open",{"Анн-Арбор → Кенора","","",""},{{"second",job}}}
        };
        auto& schedule=menu.convoys.front();
        schedule.revision=1; schedule.date="12.12.2026";
        schedule.details.description.clear();
        auto& first=schedule.jobs.front();
        first.number=1; first.start="18:00"; first.end="19:30"; first.distance=845;
        first.note="Сбор у выезда с базы.";first.received=4;
        first.starts_unix=std::time(nullptr)-600;first.ends_unix=first.starts_unix+5400;
        auto second=first;second.id="next";second.number=2;second.start="19:30";second.end="21:00";
        second.starts_unix=first.ends_unix;second.ends_unix=second.starts_unix+5400;second.received=0;
        second.note="После разгрузки переезжаем на соседнюю базу.";
        schedule.jobs.push_back(second);
        for(int i=0;i<3;++i)render(true,1);
        Capture(dev.Get(),gpu.Get(),chain.Get(),argc>23?argv[23]:nullptr,false,false,true);
        ui::SelectPage(ui::State::Page::Code);
        menu.preview=job;
        strcpy_s(menu.input,"JTSD-8XK2");
        menu.preview_code=menu.input;
        for(int i=0;i<3;++i)render(true,1);
        Capture(dev.Get(),gpu.Get(),chain.Get(),argc>28?argv[28]:nullptr,false,false,true);
        ui::SelectPage(ui::State::Page::Logistic);
        Check(!menu.preview && menu.page==ui::State::Page::Logistic);
        menu.next_managed_refresh=DBL_MAX;
        menu.managed_convoys=menu.convoys;
        menu.logistic_checked=menu.logistic_signed_in=true;
        menu.managed_companies=menu.companies;
        menu.managed_company=menu.company_id;
        menu.managed_loaded=menu.library_loaded=true;
        for(int i=0;i<3;++i)render(true,1);
        Capture(dev.Get(),gpu.Get(),chain.Get(),argc>24?argv[24]:nullptr,false,false,true);
        const custom_jobs::JobRequest draft{menu.session,custom_jobs::Market::Freight,job.origin,job.cargo,job.destination,true};
        menu.library_loaded=true;
        menu.managed_loaded=true;
        ui::UseRouteForConvoy(draft,job.american);
        Check(menu.active==0 && menu.library[0].date==ui::PlanDate());
        auto& plan=menu.library[0];
        plan.details.title="Вечерний конвой";
        plan.jobs.front().start="21:00";
        plan.jobs.front().end="22:30";
        constexpr std::time_t now=1767225600; // 01.01.2026 03:00 MSK
        Check(CheckLegWindow("31.02.2026","12:00","13:00",now)==WindowIssue::Date);
        Check(CheckLegWindow("01.01.2026","","13:00",now)==WindowIssue::Start);
        Check(CheckLegWindow("01.01.2026","12:00","24:00",now)==WindowIssue::End);
        Check(CheckLegWindow("01.01.2026","12:00","12:00",now)==WindowIssue::Equal);
        Check(CheckLegWindow("01.01.2026","01:00","03:00",now)==WindowIssue::Expired);
        Check(CheckLegWindow("15.01.2026","23:00","00:00",now)==WindowIssue::TooLate);
        Check(CheckLegWindow("14.01.2026","23:00","00:00",now)==WindowIssue::None);
        std::vector<ConvoyJob> reordered(3);
        reordered[0].id="a";reordered[0].start="18:00";reordered[0].end="19:00";
        reordered[1].id="b";reordered[1].start="19:30";reordered[1].end="21:00";
        SetFollowingStart(reordered[2],reordered[1]);
        Check(reordered[2].start=="21:00" && reordered[2].end.empty());
        Check(!MoveScheduledLeg(reordered,0,1) && reordered[0].id=="a");
        reordered[2].id="c";reordered[2].end="22:00";
        Check(MoveScheduledLeg(reordered,0,1));
        Check(reordered[0].id=="b" && reordered[0].start=="18:00" && reordered[0].end=="19:30");
        Check(reordered[1].id=="a" && reordered[1].start=="19:30" && reordered[1].end=="20:30");
        Check(reordered[2].id=="c" && reordered[2].start=="20:30" && reordered[2].end=="21:30");
        const auto overnight=LegWindow("31.12.2026","23:30","01:00");
        Check(overnight && overnight->second=="2027-01-01T01:00");
        MoscowDateTime date;
        Check(date.ApiValue()==std::optional<std::string>(""));
        // 21:30 UTC on December 31 is already January 1 in Moscow.
        date.SetDate(0,1798752600);
        Check(std::strcmp(date.day,"01")==0 && std::strcmp(date.month,"01")==0 && std::strcmp(date.year,"2027")==0);
        Check(!date.ApiValue());
        std::strcpy(date.hour,"21");
        std::strcpy(date.minute,"00");
        date.SetDate(1,1798752600);
        Check(date.ApiValue()==std::optional<std::string>("2027-01-02T21:00"));
        std::strcpy(date.day,"29");
        std::strcpy(date.month,"02");
        Check(!date.ApiValue());
        for(int i=0;i<3;++i)render(true,1);
        Capture(dev.Get(),gpu.Get(),chain.Get(),argc>25?argv[25]:nullptr,false,false,true);
        menu.active=-1;
        menu.managing_convoys=menu.managed_loaded=true;
        menu.managed_convoys=menu.convoys;
        for(int i=0;i<3;++i)render(true,1);
        Capture(dev.Get(),gpu.Get(),chain.Get(),argc>26?argv[26]:nullptr,false,false,true);
        auto& editor=menu.editor.emplace();
        const auto& published=menu.convoys.front();
        editor.id=published.id;
        editor.start=MoscowDateTime::FromDisplay(published.details.starts_msk);
        editor.end=MoscowDateTime::FromDisplay(published.details.ends_msk);
        editor.original_window=MoscowAccessWindow(editor.start,editor.end);
        Check(editor.original_window && editor.original_window->first=="2026-12-12T21:00" &&
              editor.original_window->second=="2026-12-12T22:30");
        std::strcpy(editor.title,published.details.title.c_str());
        std::strcpy(editor.description,published.details.description.c_str());
        for(int i=0;i<3;++i)render(true,1);
        Capture(dev.Get(),gpu.Get(),chain.Get(),argc>27?argv[27]:nullptr,false,false,true);
        menu.managing_convoys=false;
        menu.editor.reset();
        menu.section=ui::State::Section::Library;
        auto sample=menu.convoys.front();
        sample.archived=true;sample.jobs.front().favorite=true;
        menu.library.push_back(sample);
        for(int i=0;i<3;++i)render(true,1);
        Capture(dev.Get(),gpu.Get(),chain.Get(),argc>29?argv[29]:nullptr,false,false,true);
        auto& transfer=ui::exchangeUI;
        transfer.mode=ui::ExchangeUI::Mode::Export;
        transfer.selection.assign(menu.library.size(),0);
        transfer.selection.back()=1;
        Check(!transfer.drafts && transfer.coordinates);
        for(int i=0;i<3;++i)render(true,1);
        Capture(dev.Get(),gpu.Get(),chain.Get(),argc>30?argv[30]:nullptr,false,false,true);
        transfer.mode=ui::ExchangeUI::Mode::Import;
        transfer.preview.conflicts={sample};
        transfer.copies={0};
        sample.details.title="Новый конвой";
        transfer.preview.additions={sample};
        transfer.message="CargoControl_13.12.2026.cclib";
        for(int i=0;i<3;++i)render(true,1);
        Capture(dev.Get(),gpu.Get(),chain.Get(),argc>31?argv[31]:nullptr,false,false,true);
        transfer={};
        // Exercise translated driver, dispatcher and transfer controls with local fixtures.
        for(int i=1;i<static_cast<int>(interface_language::Choice::Count);++i){
            Check(notifications::SetLanguage(static_cast<interface_language::Choice>(i)));
            for(auto mode:{ui::ExchangeUI::Mode::Home,ui::ExchangeUI::Mode::Export,ui::ExchangeUI::Mode::Import,ui::ExchangeUI::Mode::Backups}){
                transfer.mode=mode;
                if(mode==ui::ExchangeUI::Mode::Import){transfer.preview.conflicts={sample};transfer.copies={0};}
                render(true,1);
                if(mode==ui::ExchangeUI::Mode::Import && i==int(interface_language::Choice::Polish) && argc>33)Capture(dev.Get(),gpu.Get(),chain.Get(),argv[33]);
            }
            transfer.mode=ui::ExchangeUI::Mode::Home;
            for(auto section:{ui::State::Section::Home,ui::State::Section::Drafts,ui::State::Section::Plan}){
                menu.section=section;
                menu.active=0;
                render(true,1);
                if(section==ui::State::Section::Plan && i==int(interface_language::Choice::German) && argc>32)Capture(dev.Get(),gpu.Get(),chain.Get(),argv[32]);
            }
            menu.section=ui::State::Section::Library;
            menu.managing_convoys=true;render(true,1);menu.managing_convoys=false;
            ui::SelectPage(ui::State::Page::Convoys);menu.next_convoy_refresh=DBL_MAX;render(true,1);
            if(i==int(interface_language::Choice::Ukrainian) && argc>34)Capture(dev.Get(),gpu.Get(),chain.Get(),argv[34]);
            ui::SelectPage(ui::State::Page::Code);menu.preview=job;render(true,1);
            ui::SelectPage(ui::State::Page::Logistic);
            menu.next_convoy_refresh=DBL_MAX;
        }
        Check(notifications::SetLanguage(interface_language::Choice::Russian));
        transfer={};
        menu={};
        std::filesystem::remove(settings_dir/L"CargoControlConvoys.json");
        std::filesystem::remove(settings_dir/L"CargoControlConvoys.json.bak");
    }
#ifdef CARGO_CONTROL_ROAD_TRIP
    road_trip::View road;
    road.points={{"mod_depot.mod_city","mod_city","Анн-Арбор","FedEx"},{"other_base.other_city","other_city","Кенора","Pepsi"}};
    road.tasks={{"mod.task|mod.cargo","Посылки",{"mod_depot.mod_city"},{"other_base.other_city"}}};
    road_trip::Preview(std::move(road));
    for(int i=0;i<3;++i)render(true,2);
    Capture(dev.Get(),gpu.Get(),chain.Get(),argc>5?argv[5]:nullptr);
    overlay_ui::Request(5);for(int i=0;i<3;++i)render();Sleep(160);
    Check(overlay_ui::Tick()==5);overlay_ui::FinishAction(true,2);render();
    Check(overlay_ui::Inspect().menu);
#endif
    for(int i=0;i<3;++i)render(true,1);
#ifdef CARGO_CONTROL_COACHES
    coaches::View coach;coach.session=1;coach.stops={{"busstop.city.paris","Париж"},{"busstop.city.berlin","Берлин"}};
    coaches::Preview(std::move(coach));
    for(int i=0;i<3;++i)render(true,3);
    Capture(dev.Get(),gpu.Get(),chain.Get(),argc>6?argv[6]:nullptr,false,false,true);
    coaches::View long_route;long_route.session=2;
    for(unsigned i=0;i<24;++i){const auto id="busstop.city."+std::to_string(i);
        long_route.stops.push_back({id,i==0?"Санкт-Петербург - центральный автовокзал":"Станция "+std::to_string(i+1)});
        long_route.preview_route.push_back(id);
    }
    coaches::Preview(long_route);
    for(int i=0;i<3;++i)render(true,3);
    Capture(dev.Get(),gpu.Get(),chain.Get(),argc>7?argv[7]:nullptr,false,false,true);
    // Smaller displays must still render all pages without exposing a desktop window.
    Check(SUCCEEDED(chain->ResizeBuffers(0,800,600,DXGI_FORMAT_B8G8R8A8_UNORM,0)));
    SetWindowPos(window,nullptr,0,0,800,600,SWP_NOACTIVATE|SWP_NOZORDER);
    for(int page:{0,1,2,3,4}){for(int i=0;i<3;++i)render(true,page);Capture(dev.Get(),gpu.Get(),chain.Get(),page==4&&argc>19?argv[19]:page==3&&argc>8?argv[8]:page==0&&argc>9?argv[9]:nullptr);}
    Check(SUCCEEDED(chain->ResizeBuffers(0,1024,768,DXGI_FORMAT_B8G8R8A8_UNORM_SRGB,0)));
    SetWindowPos(window,nullptr,0,0,1024,768,SWP_NOACTIVATE|SWP_NOZORDER);
    overlay_ui::Request(8);for(int i=0;i<3;++i)render();Sleep(160);
    Check(overlay_ui::Tick()==8);overlay_ui::FinishAction(true,3);render();Check(overlay_ui::Inspect().menu);
    overlay_ui::Request(9);overlay_ui::SetProgress(12,100);for(int i=0;i<3;++i)render();Sleep(160);
    Check(overlay_ui::Tick()==9);overlay_ui::FinishAction();
    overlay_ui::Request(10);for(int i=0;i<3;++i)render();Sleep(160);
    Check(overlay_ui::Tick()==10);overlay_ui::FinishAction();
    for(int i=0;i<3;++i)render(true,1);
#endif
    Capture(dev.Get(),gpu.Get(),chain.Get(),argc>3?argv[3]:nullptr,false,false,true);
    overlay_ui::Request(3);Check(overlay_ui::Tick()==0);
    for(int i=0;i<3;++i)render();Sleep(160);
    Capture(dev.Get(),gpu.Get(),chain.Get(),argc>4?argv[4]:nullptr,false,true);
    Check(overlay_ui::Tick()==3 && overlay_ui::Tick()==0);
    overlay_ui::FinishAction(true);
    render();
    Check(overlay_ui::Inspect().operation==0 && overlay_ui::Inspect().menu);
    custom_jobs::PreviewCatalog({},"Cargo list exceeds the scan budget.");
    for(int i=0;i<3;++i)render(true,1);
    Capture(dev.Get(),gpu.Get(),chain.Get(),argc>11?argv[11]:nullptr,false,false,true);
    custom_jobs::Reset();Check(!custom_jobs::Snapshot()->scanned);
#endif
    Check(overlay_ui::SetScalePercent(999));Check(overlay_ui::ScalePercent()==300);
    Check(SUCCEEDED(chain->ResizeBuffers(0,3840,2160,DXGI_FORMAT_B8G8R8A8_UNORM,0)));
    SetWindowPos(window,nullptr,0,0,3840,2160,SWP_NOACTIVATE|SWP_NOZORDER);
    for(int i=0;i<3;++i)render(true,0);
    Capture(dev.Get(),gpu.Get(),chain.Get(),argc>14?argv[14]:nullptr,true);
    Check(SUCCEEDED(chain->ResizeBuffers(0,800,600,DXGI_FORMAT_UNKNOWN,0)));
    SetWindowPos(window,nullptr,0,0,800,600,SWP_NOACTIVATE|SWP_NOZORDER);
    for(int page:{0,1,2,3}){for(int i=0;i<3;++i)render(true,page);Capture(dev.Get(),gpu.Get(),chain.Get(),nullptr);}
    Check(overlay_ui::SetScalePercent(-1));Check(overlay_ui::ScalePercent()==75);
    for(int i=0;i<3;++i)render(true,0);
    Capture(dev.Get(),gpu.Get(),chain.Get(),nullptr,true);
    Check(overlay_ui::SetScalePercent(160));
    Check(GetPrivateProfileIntW(L"Interface",L"ScalePercent",0,settings.c_str())==160);
    Check(notifications::SetLanguage(interface_language::Choice::English));Check(!notifications::Russian());
    Check(overlay_ui::SetScalePercent(130));
    Check(SUCCEEDED(chain->ResizeBuffers(0,1920,1080,DXGI_FORMAT_UNKNOWN,0)));
    SetWindowPos(window,nullptr,0,0,1920,1080,SWP_NOACTIVATE|SWP_NOZORDER);
    for(int i=0;i<3;++i)render(true,0);
    Capture(dev.Get(),gpu.Get(),chain.Get(),argc>13?argv[13]:nullptr,true);
    for(int i=0;i<3;++i)render(true,4);
    Capture(dev.Get(),gpu.Get(),chain.Get(),argc>14?argv[14]:nullptr);
    Check(notifications::SetLanguage(interface_language::Choice::Russian));
    for(int i=0;i<3;++i)render(true,4);
    Capture(dev.Get(),gpu.Get(),chain.Get(),argc>20?argv[20]:nullptr);
    Check(overlay_ui::SetGenerationMode(OwnedGenerationMode::Disabled));
    for(int i=0;i<3;++i)render(true,4);
    Capture(dev.Get(),gpu.Get(),chain.Get(),argc>21?argv[21]:nullptr);
    Check(overlay_ui::SetGenerationMode(OwnedGenerationMode::Stock));
    for(int i=0;i<3;++i)render(true,4);
    Capture(dev.Get(),gpu.Get(),chain.Get(),argc>22?argv[22]:nullptr);
    Check(overlay_ui::SetLightTheme(true));Check(overlay_ui::LightTheme());
    wchar_t theme[16]{};
    GetPrivateProfileStringW(L"Interface",L"Theme",L"",theme,16,settings.c_str());
    Check(std::wstring(theme)==L"Light");
    for(int page:{0,1,2,3,4}){for(int i=0;i<3;++i)render(true,page);}
    Capture(dev.Get(),gpu.Get(),chain.Get(),argc>15?argv[15]:nullptr);
    for(int i=3;i<static_cast<int>(interface_language::Choice::Count);++i){
        Check(notifications::SetLanguage(static_cast<interface_language::Choice>(i)));
        for(int page:{2,3,0,1,4})for(int frame=0;frame<3;++frame)render(true,page);
        if(i==static_cast<int>(interface_language::Choice::German))Capture(dev.Get(),gpu.Get(),chain.Get(),argc>16?argv[16]:nullptr);
        if(i==static_cast<int>(interface_language::Choice::Kazakh))Capture(dev.Get(),gpu.Get(),chain.Get(),argc>17?argv[17]:nullptr);
        if(i==static_cast<int>(interface_language::Choice::Romanian))Capture(dev.Get(),gpu.Get(),chain.Get(),argc>18?argv[18]:nullptr);
    }
    Check(notifications::SetLanguage(interface_language::Choice::English));
    Check(overlay_ui::SetScalePercent(160));
    overlay_ui::Shutdown();Check(GetWindowLongPtrW(window,GWLP_WNDPROC)==original_proc);
    Check(overlay_ui::Initialize(settings_dir,Log,true));
    Check(overlay_ui::ScalePercent()==160); // Persists across renderer/plugin restarts.
    Check(overlay_ui::LightTheme());
    Check(overlay_ui::GenerationMode()==OwnedGenerationMode::Stock);
    Check(overlay_ui::SetGenerationMode(OwnedGenerationMode::Disabled));
    Check(overlay_ui::SetLightTheme(false));
    render();
    // Simulate a plugin installed after Cargo Control. Shutdown must preserve
    // that plugin's chain and allow calls through our dormant procedure.
    chained_previous = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(ChainedProcedure)));
    Check(chained_previous && chained_previous != reinterpret_cast<WNDPROC>(original_proc));
    overlay_ui::Shutdown();
    Check(GetWindowLongPtrW(window,GWLP_WNDPROC)==reinterpret_cast<LONG_PTR>(ChainedProcedure));
    const auto before_message = chained_calls;
    Check(SendMessageW(window, WM_NCHITTEST, 0, 0) == CallWindowProcW(reinterpret_cast<WNDPROC>(original_proc), window, WM_NCHITTEST, 0, 0));
    Check(chained_calls > before_message);
    Check(overlay_ui::Initialize(settings_dir,Log,true));
    Check(overlay_ui::GenerationMode()==OwnedGenerationMode::Disabled);
    chain->Present(0,DXGI_PRESENT_TEST);Check(overlay_ui::Inspect().present_calls>0);
    ComPtr<IDirectInput8A> input;ComPtr<IDirectInputDevice8A> mouse;
    Check(SUCCEEDED(DirectInput8Create(GetModuleHandleW(nullptr),DIRECTINPUT_VERSION,IID_IDirectInput8A,reinterpret_cast<void**>(input.GetAddressOf()),nullptr)));
    Check(SUCCEEDED(input->CreateDevice(GUID_SysMouse,&mouse,nullptr)));
    DIMOUSESTATE2 mouse_state{};
    const auto before_input=overlay_ui::Inspect().input_calls;
    const auto original_result=mouse->GetDeviceState(sizeof(mouse_state),&mouse_state); // Unacquired: no real desktop input is consumed.
    Check(overlay_ui::Inspect().input_calls>before_input); // ANSI devices reach the same mouse hook.
    overlay_ui::Shutdown();
    Check(mouse->GetDeviceState(sizeof(mouse_state),&mouse_state)==original_result);
    mouse.Reset();input.Reset();
    chain.Reset();gpu.Reset();dev.Reset();
    const auto before_destroy = chained_calls;
    DestroyWindow(window);Check(chained_calls > before_destroy);
    UnregisterClassW(cls.lpszClassName,cls.hInstance);notifications::Shutdown();
    Check(std::filesystem::remove(settings));
    Check(WritePrivateProfileStringW(L"Generation",L"OwnedTrailerMode",L"invalid",settings.c_str()));
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    Check(WritePrivateProfileStringW(L"SharedJobs",L"Enabled",L"0",settings.c_str()));
#endif
    Check(overlay_ui::Initialize(settings_dir,Log,false));
#ifdef CARGO_CONTROL_CUSTOM_JOBS
    Check(!shared_jobs::Enabled());
    Check(!shared_jobs::Lookup("K7M4-P9X2") && !shared_jobs::Busy());
    Check(shared_jobs::SetEnabled(true) && shared_jobs::Enabled());
    Check(shared_jobs::SetEnabled(false) && !shared_jobs::Enabled());
    wchar_t sharing_value[8]{};
    GetPrivateProfileStringW(L"SharedJobs",L"Enabled",L"",sharing_value,8,settings.c_str());
    Check(std::wstring(sharing_value)==L"0");
#endif
    Check(overlay_ui::GenerationMode()==OwnedGenerationMode::Optimized);overlay_ui::Shutdown();
    Check(std::filesystem::remove(settings));
    Check(std::filesystem::create_directory(settings)); // An unwritable INI must not change the active mode.
    Check(overlay_ui::Initialize(settings_dir,Log,false));
    Check(!overlay_ui::SetGenerationMode(OwnedGenerationMode::Disabled));
    Check(overlay_ui::GenerationMode()==OwnedGenerationMode::Optimized);overlay_ui::Shutdown();
    Check(std::filesystem::remove(settings));Check(std::filesystem::remove(settings_dir));
    std::puts("DX11 pixels, branded logo, viewport preservation, resize, window procedure restore, Present/DirectInput hooks and exact UNORM/sRGB palette passed.");
}

#include "direct_pickup_engine.h"
#include <cstdio>
#include <vector>
#define Check(x) do{if(!(x)){std::fprintf(stderr,"Pickup check failed at %d\n",__LINE__);return 1;}}while(0)
int wmain(int argc,wchar_t** argv){
    using namespace direct_pickup;
    Placement destination{};
    auto occupied=[](std::uintptr_t,Placement*,bool,bool check,bool){return !check;};
    auto clear=[](std::uintptr_t,Placement*,bool a,bool check,bool b){return !a && check && !b;};
    Check(!TryCheckedPlacement(occupied,1,destination));
    Check(TryCheckedPlacement(clear,1,destination));
    Check(!Convert({}));
    Check(!Convert({1,1,1,1}));
    Check(!Convert({INFINITY,1,1,0}));
    for(double x:{-70695.879,-512.5,-512.,-511.,0.,511.,512.,512.5,18694.864}){
        const Point p{x,5.694,-x,.25};
        const auto v=Convert(p);
        Check(v && v->sx==int(float(x)/512) && v->sz==-v->sx);
        Check(std::abs(v->sx*512.+v->x-x)<.01 && std::abs(v->sz*512.+v->z+x)<.01);
        Check(std::abs(v->w-.70710678)<.00001 && v->w==v->qy && v->qx==0 && v->qz==0);
    }
    Check(Arrived({1,2,3,.999},{1,2,3,.001}));
    Check(!Arrived({1,2,3,.99},{1,2,3,.5}));
    Check(!Arrived({1,2,3,.5},{1,2,7,.5}));
    Check(argc==3);
    const std::wstring reference=argv[2];
    const Profile* expected=nullptr;
    if(reference==L"ats")expected=&ats;
    if(reference==L"ats_16232")expected=&ats_16232;
    if(reference==L"ets")expected=&ets;
    if(reference==L"ets_16242")expected=&ets_16242;
    Check(expected);
    const auto& profile=*expected;
    const bool american=expected==&ats || expected==&ats_16232;
    // Read only: no code from the reference executable is executed.
    std::ifstream input(argv[1],std::ios::binary);
    IMAGE_DOS_HEADER dos{};
    input.read(reinterpret_cast<char*>(&dos),sizeof(dos));
    input.seekg(dos.e_lfanew);
    IMAGE_NT_HEADERS64 nt{};
    input.read(reinterpret_cast<char*>(&nt),sizeof(nt));
    Check(nt.OptionalHeader.SizeOfImage==profile.image);
    std::vector<IMAGE_SECTION_HEADER> sections(nt.FileHeader.NumberOfSections);
    input.read(reinterpret_cast<char*>(sections.data()),sections.size()*sizeof(IMAGE_SECTION_HEADER));
    std::vector<char> image(nt.OptionalHeader.SizeOfImage);
    for(auto& section:sections){
        if(!section.SizeOfRawData)continue;
        Check(size_t(section.VirtualAddress)+section.SizeOfRawData<=image.size());
        input.seekg(section.PointerToRawData);
        Check(input.read(image.data()+section.VirtualAddress,section.SizeOfRawData));
    }
    auto address=reinterpret_cast<std::uintptr_t>(image.data());
    Check(ResolveProfile(argv[1],address,image.size(),american)==&profile);
    Check(!ResolveProfile(argv[1],address,image.size(),!american));
    Check(EngineLayout(address,profile));
    Check(FatigueLayout(address,profile));
    Check(MandatoryBreakLayout(address,profile));
    image[profile.stop_call+1]^=1;
    Check(!EngineLayout(address,profile));
    image[profile.stop_call+1]^=1;
    image[profile.fatigue_write+11]^=1;
    Check(!FatigueLayout(address,profile));
    image[profile.break_reset+5]^=1;
    Check(!MandatoryBreakLayout(address,profile));
    auto* player=static_cast<std::uint32_t*>(VirtualAlloc(nullptr,4096,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));
    Check(player);
    player[19]=123;player[20]=600;player[21]=456;
    player[22]=280;player[23]=12;player[24]=789;
    Check(ResetFatigue(reinterpret_cast<std::uintptr_t>(player)));
    Check(player[19]==123 && player[20]==0 && player[21]==456);
    Check(ResetMandatoryBreak(reinterpret_cast<std::uintptr_t>(player)));
    Check(player[21]==456 && player[22]==0 && player[23]==0 && player[24]==789);
    DWORD previous=0;
    Check(VirtualProtect(player,4096,PAGE_READONLY,&previous));
    Check(!ResetFatigue(reinterpret_cast<std::uintptr_t>(player)));
    Check(!ResetMandatoryBreak(reinterpret_cast<std::uintptr_t>(player)));
    Check(VirtualFree(player,0,MEM_RELEASE));
    for(auto offset:{0x212,0x735,0x81a}){
        image[profile.move+offset]^=1;
        Check(!Layout(address,profile));
        image[profile.move+offset]^=1;
    }
    image[profile.move]^=1;
    Check(!Layout(address,profile));
    puts("Native pickup: placement, engine shutdown, fatigue and mandatory break checks passed.");
}

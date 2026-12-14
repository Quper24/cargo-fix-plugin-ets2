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
    const auto& profile=std::wstring(argv[2])==L"ats"?ats:ets;
    Check(ReferenceBuild(argv[1],profile));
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
    Check(Layout(address,profile));
    for(auto offset:{0x212,0x735,0x81a}){
        image[profile.move+offset]^=1;
        Check(!Layout(address,profile));
        image[profile.move+offset]^=1;
    }
    image[profile.move]^=1;
    Check(!Layout(address,profile));
    puts("Native pickup: reference, layout, mismatch rejection, coordinates and heading passed.");
}

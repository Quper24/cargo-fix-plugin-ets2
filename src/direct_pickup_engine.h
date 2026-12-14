#pragma once
#include "direct_pickup.h"
#include "company_list.h"
#include <bcrypt.h>
#include <fstream>
#include <array>

namespace direct_pickup {
// ETS2 1.62.3.3 and ATS 1.62.2.2, Windows x64. Revalidate
// the native caller and callee before supporting any other executable.
struct Profile { size_t image,world,caller,move; };
inline constexpr Profile ets{0x39f8000,0x3fc3f0,0x5c6edc,0x5dcaf0};
inline constexpr Profile ats{0x39dd000,0x3fd0b0,0x5c7c1c,0x5dd830};
inline const Profile* active=nullptr;
inline bool ReferenceBuild(const wchar_t* path,const Profile& profile){
    constexpr unsigned char expected[]={
        0x05,0x5e,0xc5,0x34,0x3d,0x53,0xbd,0x42,0x7d,0xe5,0x4b,0x06,0xec,0xa7,0x49,0x37,
        0xf0,0xd3,0x48,0xdb,0xb0,0xc5,0xd7,0x18,0x62,0xed,0xdd,0xcf,0x45,0xe2,0xdb,0x66};
    constexpr unsigned char american[]={0x63,0xec,0xae,0x85,0xa0,0x70,0x93,0x45,0x30,0xd9,0xfd,0x97,0x1d,0x4d,0x56,0xe5,0x47,0x9f,0x12,0x14,0xd7,0x07,0x7b,0x40,0x3f,0x79,0xb8,0x98,0x1c,0x61,0x3e,0x08};
    std::ifstream input(path,std::ios::binary);
    if(!input)return false;
    BCRYPT_ALG_HANDLE alg=nullptr;
    BCRYPT_HASH_HANDLE hash=nullptr;
    if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0))return false;
    bool ok=BCryptCreateHash(alg,&hash,nullptr,0,nullptr,0,0)==0;
    std::array<unsigned char,16384> data;
    while(ok && input){
        input.read(reinterpret_cast<char*>(data.data()),data.size());
        if(input.gcount())ok=BCryptHashData(hash,data.data(),ULONG(input.gcount()),0)==0;
    }
    unsigned char result[32]{};
    ok=ok && input.eof() && !BCryptFinishHash(hash,result,sizeof(result),0) &&
       !std::memcmp(profile.move==ats.move?american:expected,result,sizeof(expected));
    if(hash)BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(alg,0);
    return ok;
}
inline bool Layout(std::uintptr_t base,const Profile& p){
    const auto matches=[&](std::uintptr_t rva,const char* bytes,size_t size){
        return ReadableMemory(base+rva,size) && !std::memcmp(reinterpret_cast<void*>(base+rva),bytes,size);
    };
    return matches(p.world,p.move==ats.move?"\x40\x53\x48\x83\xec\x20\x48\x8b\x1d\x6b\xec\x31\x03":"\x40\x53\x48\x83\xec\x20\x48\x8b\x1d\xb3\x8b\x31\x03",13) &&
        matches(p.caller,p.move==ats.move?"\x48\x8b\x1d\x05\x41\x15\x03\x48\x8b\x9b\xb0\x31\x00\x00":"\x48\x8b\x1d\xcd\xe0\x14\x03\x48\x8b\x9b\xb0\x31\x00\x00",14) &&
        matches(p.caller+0x4c2,"\xc6\x44\x24\x20\x00\xe8\x48\x57\x01\x00",10) &&
        // Occupancy branch, scene query and rejected placement return path.
        matches(p.move+0x212,"\x84\xdb\x0f\x84\x3f\x06\x00\x00",8) &&
        matches(p.move+0x735,"\xff\x90\x98\x00\x00\x00\x84\xc0\x75\x7d",10) &&
        matches(p.move+0x81a,"\x45\x32\xff",3) &&
        matches(p.move,"\x44\x88\x4c\x24\x20\x44\x88\x44\x24\x18\x55\x53\x41\x54\x41\x55",16);
}
inline bool Live(std::uintptr_t address,size_t size){
    return ReadableMemory(address,size) && (*reinterpret_cast<const unsigned*>(address+8)&0x80000000u);
}
using Place=bool(__fastcall*)(std::uintptr_t,Placement*,bool,bool,bool);
inline bool TryCheckedPlacement(Place place,std::uintptr_t actor,Placement& destination){
    // Fourth argument enables the engine's occupancy query. Never retry unchecked.
    return place(actor,&destination,false,true,false);
}
// Game thread only. Resolve the world afresh; never retain an actor across frames.
inline bool Move(std::uintptr_t base,Point target){
    auto placement=Convert(target);
    if(!placement || !supported || !active || !Layout(base,*active))return false;
    using World=std::uintptr_t(__fastcall*)();
    const auto world=reinterpret_cast<World>(base+active->world)();
    if(!Live(world,0x31b8))return false;
    const auto actor=*reinterpret_cast<const std::uintptr_t*>(world+0x31b0);
    if(!Live(actor,0x20) || !*reinterpret_cast<const std::uintptr_t*>(actor+0x18))return false;
    return TryCheckedPlacement(reinterpret_cast<Place>(base+active->move),actor,*placement);
}
}

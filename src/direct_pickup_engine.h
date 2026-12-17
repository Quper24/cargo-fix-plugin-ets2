#pragma once
#include "direct_pickup.h"
#include "company_list.h"
#include <bcrypt.h>
#include <fstream>
#include <array>

namespace direct_pickup {
// Revalidate the native caller and callee before adding a Windows x64 build.
struct Profile {
    size_t image,world,caller,move;
    std::uint32_t world_displacement,caller_displacement;
    std::array<unsigned char,32> sha256;
    size_t stop_engine,stop_call,fatigue_write,economy,break_reset;
};
inline constexpr Profile ets{0x39f8000,0x3fc3f0,0x5c6edc,0x5dcaf0,0x03318bb3,0x0314e0cd,{
    0x05,0x5e,0xc5,0x34,0x3d,0x53,0xbd,0x42,0x7d,0xe5,0x4b,0x06,0xec,0xa7,0x49,0x37,
    0xf0,0xd3,0x48,0xdb,0xb0,0xc5,0xd7,0x18,0x62,0xed,0xdd,0xcf,0x45,0xe2,0xdb,0x66},
    0x5e2230,0x4ac42a,0x5bf775,0x30aa900,0x6014a5};
inline constexpr Profile ets_16242{0x39f9000,0x3fc600,0x5c721c,0x5dce30,0x0331ab5b,0x0314ff45,{
    0xa9,0x4f,0x93,0x0a,0x43,0x21,0xec,0x4f,0x1e,0x98,0x4e,0x45,0x50,0xb7,0x26,0x67,
    0xaf,0x50,0xe8,0xae,0x0a,0x0c,0xb9,0x05,0x7c,0x22,0xdf,0xa6,0x97,0x55,0xc4,0x85},
    0x5e2570,0x4ac63a,0x5bfab5,0x30acaa0,0x6017e5};
inline constexpr Profile ats{0x39dd000,0x3fd0b0,0x5c7c1c,0x5dd830,0x0331ec6b,0x03154105,{
    0x63,0xec,0xae,0x85,0xa0,0x70,0x93,0x45,0x30,0xd9,0xfd,0x97,0x1d,0x4d,0x56,0xe5,
    0x47,0x9f,0x12,0x14,0xd7,0x07,0x7b,0x40,0x3f,0x79,0xb8,0x98,0x1c,0x61,0x3e,0x08},
    0x5e2f70,0x4ad15a,0x5c04b5,0x30b1680,0x6021e5};
inline constexpr Profile ats_16232{0x39df000,0x3fd2c0,0x5c7f5c,0x5ddb70,0x03320bf3,0x03155f5d,{
    0x5b,0x46,0x4c,0xd1,0x3b,0xfe,0x4a,0x16,0x02,0xde,0x1b,0xb9,0xfd,0xad,0x8e,0xf2,
    0x3f,0x2b,0x7a,0x37,0x1a,0xe4,0x8e,0x9b,0xfc,0xb3,0x63,0x4f,0x32,0x62,0x91,0xc0},
    0x5e32b0,0x4ad36a,0x5c07f5,0x30b3800,0x602525};
inline const Profile* active=nullptr;
inline bool ReferenceBuild(const wchar_t* path,const Profile& profile){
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
       !std::memcmp(profile.sha256.data(),result,sizeof(result));
    if(hash)BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(alg,0);
    return ok;
}
inline bool Matches(std::uintptr_t address,const void* bytes,size_t size){
    return ReadableMemory(address,size) && !std::memcmp(reinterpret_cast<const void*>(address),bytes,size);
}
inline bool Layout(std::uintptr_t base,const Profile& p){
    const auto matches=[&](size_t rva,const void* bytes,size_t size){return Matches(base+rva,bytes,size);};
    return matches(p.world,"\x40\x53\x48\x83\xec\x20\x48\x8b\x1d",9) &&
        matches(p.world+9,&p.world_displacement,sizeof(p.world_displacement)) &&
        matches(p.caller,"\x48\x8b\x1d",3) &&
        matches(p.caller+3,&p.caller_displacement,sizeof(p.caller_displacement)) &&
        matches(p.caller+7,"\x48\x8b\x9b\xb0\x31\x00\x00",7) &&
        matches(p.caller+0x4c2,"\xc6\x44\x24\x20\x00\xe8\x48\x57\x01\x00",10) &&
        // Occupancy branch, scene query and rejected placement return path.
        matches(p.move+0x212,"\x84\xdb\x0f\x84\x3f\x06\x00\x00",8) &&
        matches(p.move+0x735,"\xff\x90\x98\x00\x00\x00\x84\xc0\x75\x7d",10) &&
        matches(p.move+0x81a,"\x45\x32\xff",3) &&
        matches(p.move,"\x44\x88\x4c\x24\x20\x44\x88\x44\x24\x18\x55\x53\x41\x54\x41\x55",16);
}
inline bool EngineLayout(std::uintptr_t base,const Profile& p){
    const auto displacement=static_cast<std::int32_t>(static_cast<std::int64_t>(p.stop_engine)-static_cast<std::int64_t>(p.stop_call+5));
    return Matches(base+p.stop_call-12,"\x40\xb5\x01\x33\xd2\x44\x0f\xb6\xc5\x48\x8b\xcb\xe8",13) &&
        Matches(base+p.stop_call+1,&displacement,sizeof(displacement)) &&
        Matches(base+p.stop_engine,"\x48\x89\x5c\x24\x08\x48\x89\x74\x24\x10\x57\x48\x83\xec\x60",15) &&
        Matches(base+p.stop_engine+0x2f9,"\x89\xb1\xb8\x01\x00\x00",6);
}
inline bool FatigueLayout(std::uintptr_t base,const Profile& p){
    const size_t economy_load=p.fatigue_write-0x81;
    const auto displacement=static_cast<std::int32_t>(static_cast<std::int64_t>(p.economy)-static_cast<std::int64_t>(economy_load+7));
    return Matches(base+economy_load,"\x48\x8b\x05",3) &&
        Matches(base+economy_load+3,&displacement,sizeof(displacement)) &&
        Matches(base+p.fatigue_write,"\x48\x8b\x48\x18\x48\x85\xc9\x74\x16\x89\x51\x50",12);
}
inline bool MandatoryBreakLayout(std::uintptr_t base,const Profile& p){
    return Matches(base+p.break_reset-0x31,"\x83\x7b\x58\x00\x74\x31\x8b\x53\x5c",9) &&
        Matches(base+p.break_reset,"\x33\xc0\x48\x89\x43\x58",6);
}
inline const Profile* ResolveProfile(const wchar_t* path,std::uintptr_t base,size_t image,bool american){
    const auto profiles=american?std::array{&ats,&ats_16232}:std::array{&ets,&ets_16242};
    for(const auto* profile:profiles)
        if(profile->image==image && Layout(base,*profile) && ReferenceBuild(path,*profile))return profile;
    return nullptr;
}
inline bool Live(std::uintptr_t address,size_t size){
    return ReadableMemory(address,size) && (*reinterpret_cast<const unsigned*>(address+8)&0x80000000u);
}
using Place=bool(__fastcall*)(std::uintptr_t,Placement*,bool,bool,bool);
inline bool TryCheckedPlacement(Place place,std::uintptr_t actor,Placement& destination){
    // Fourth argument enables the engine's occupancy query. Never retry unchecked.
    return place(actor,&destination,false,true,false);
}
template<class T> inline bool ClearPlayerCounter(std::uintptr_t player,size_t offset){
    if(!player || player>UINTPTR_MAX-offset-sizeof(T))return false;
    const auto at=player+offset;
    MEMORY_BASIC_INFORMATION region{};
    if(at%alignof(T)!=0 || !ReadableMemory(at,sizeof(T)) || !VirtualQuery(reinterpret_cast<const void*>(at),&region,sizeof(region)) ||
       (region.Protect!=PAGE_READWRITE && region.Protect!=PAGE_WRITECOPY))return false;
    const T rested=0;
    std::memcpy(reinterpret_cast<void*>(at),&rested,sizeof(rested));
    return true;
}
inline bool ResetFatigue(std::uintptr_t player){return ClearPlayerCounter<std::uint32_t>(player,0x50);}
// A completed break clears both four-byte counters in one write.
inline bool ResetMandatoryBreak(std::uintptr_t player){return ClearPlayerCounter<std::uint64_t>(player,0x58);}
struct MoveResult { bool moved=false,engine_stopped=false,fatigue_reset=false,mandatory_break_reset=false; };
// Game thread only. Resolve the world afresh; never retain an actor across frames.
inline MoveResult Move(std::uintptr_t base,std::uintptr_t economy,Point target,bool reset_rest){
    auto placement=Convert(target);
    if(!placement || !supported || !active || !Layout(base,*active))return {};
    using World=std::uintptr_t(__fastcall*)();
    const auto world=reinterpret_cast<World>(base+active->world)();
    if(!Live(world,0x31b8))return {};
    const auto actor=*reinterpret_cast<const std::uintptr_t*>(world+0x31b0);
    if(!Live(actor,0x20) || !*reinterpret_cast<const std::uintptr_t*>(actor+0x18))return {};
    if(!TryCheckedPlacement(reinterpret_cast<Place>(base+active->move),actor,*placement))return {};

    MoveResult result{true};
    if(EngineLayout(base,*active) && Live(actor,0x1bc) && *reinterpret_cast<const std::uintptr_t*>(actor+0x18)){
        const auto* state=reinterpret_cast<const std::uint32_t*>(actor+0x1b8);
        if(*state>0 && *state<=3){
            using StopEngine=void(__fastcall*)(std::uintptr_t,bool,bool);
            reinterpret_cast<StopEngine>(base+active->stop_engine)(actor,false,true);
        }
        result.engine_stopped=*state==0;
    }
    if(reset_rest && FatigueLayout(base,*active) && ReadableMemory(base+active->economy,sizeof(economy)) &&
       *reinterpret_cast<const std::uintptr_t*>(base+active->economy)==economy && Live(economy,0x20)){
        const auto player=*reinterpret_cast<const std::uintptr_t*>(economy+0x18);
        result.fatigue_reset=ResetFatigue(player);
        if(MandatoryBreakLayout(base,*active))result.mandatory_break_reset=ResetMandatoryBreak(player);
    }
    return result;
}
}

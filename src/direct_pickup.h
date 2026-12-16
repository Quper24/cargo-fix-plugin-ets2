#pragma once
#include "convoy_point.h"
#include <atomic>
#include <chrono>
#include <cstdint>

namespace direct_pickup {
using convoy_point::Point;
// Both reference games use signed 512 m sectors, truncating towards zero.
struct alignas(16) Placement {
    float x,y,z;
    std::int16_t sx,sz;
    float w,qx,qy,qz;
};
static_assert(sizeof(Placement)==32 && offsetof(Placement,w)==16);
inline std::optional<Placement> Convert(Point p){
    if(!p.Valid())return {};
    const float x=float(p.x),z=float(p.z);
    const auto sx=static_cast<std::int16_t>(x/512.f),sz=static_cast<std::int16_t>(z/512.f);
    const double half=p.heading*3.141592653589793;
    return Placement{x-sx*512.f,float(p.y),z-sz*512.f,sx,sz,
        float(std::cos(half)),0,float(std::sin(half)),0};
}
inline bool Arrived(Point p,Point target){
    return p.Valid() && target.Valid() && std::abs(p.x-target.x)<3 &&
        std::abs(p.y-target.y)<3 && std::abs(p.z-target.z)<3 &&
        std::abs(std::remainder(p.heading-target.heading,1.))<0.03;
}
#ifdef CARGO_CONTROL_DIRECT_PICKUP
using Clock=std::chrono::steady_clock;
struct Request { Point target; std::uint64_t session; Clock::time_point expires; double until=0; bool reset_rest=true; };
inline std::atomic<bool> supported{false};
inline std::optional<Request> confirmed; // render thread, consumed after closing the menu
inline std::mutex lock;
inline std::optional<Request> queued;
inline void Submit(Request r){
    std::lock_guard<std::mutex> guard(lock);
    queued=r;
}
inline std::optional<Request> Take(){
    std::lock_guard<std::mutex> guard(lock);
    auto result=queued;
    queued.reset();
    return result;
}
#endif
}

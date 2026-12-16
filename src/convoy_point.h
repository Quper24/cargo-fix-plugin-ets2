#pragma once
#include <cmath>
#include <mutex>
#include <optional>

namespace convoy_point {
struct Point {
    double x=0,y=0,z=0,heading=0;
    bool Valid() const {
        return std::abs(x)<10000000 && std::abs(z)<10000000 && std::abs(y)<100000 &&
            (x!=0 || y!=0 || z!=0) && heading>=0 && heading<1;
    }
    bool operator==(const Point& p) const {return x==p.x && y==p.y && z==p.z && heading==p.heading;}
};
// Only pair samples from the same telemetry frame. Retain the last completed
// frame when the game pauses to display the menu.
class Tracker {
    std::mutex lock;
    Point pending;
    std::optional<float> speed;
    std::optional<Point> parked;
    bool paused=true;
    bool moving=false;
public:
    enum class State { Paused, Missing, Moving, Parked };
    void SetPaused(bool value){
        std::lock_guard<std::mutex> guard(lock);
        paused=value;
    }
    void Frame(bool reset){
        std::lock_guard<std::mutex> guard(lock);
        if(reset || (!paused && (!speed || std::abs(*speed)>=0.05f || !pending.Valid())))parked.reset();
        else if(speed && std::abs(*speed)<0.05f && pending.Valid())parked=pending;
        if(reset || !paused || speed)moving=!reset && speed && std::abs(*speed)>=0.05f;
        pending={};
        speed.reset();
    }
    void Position(Point value){
        std::lock_guard<std::mutex> guard(lock);
        pending=value;
        if(!pending.Valid())parked.reset();
    }
    void Speed(std::optional<float> value){
        std::lock_guard<std::mutex> guard(lock);
        speed=value && std::isfinite(*value)?value:std::nullopt;
        if(!speed || std::abs(*speed)>=0.05f)parked.reset();
    }
    State Status(){
        std::lock_guard<std::mutex> guard(lock);
        if(speed?std::abs(*speed)>=0.05f:moving)return State::Moving;
        if(parked)return State::Parked;
        return paused?State::Paused:State::Missing;
    }
    std::optional<Point> Snapshot(){
        std::lock_guard<std::mutex> guard(lock);
        return parked;
    }
};
inline Tracker truck;
}

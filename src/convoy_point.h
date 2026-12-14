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
    bool stopped=false;
    std::optional<Point> parked;
public:
    void Frame(bool reset){
        std::lock_guard<std::mutex> guard(lock);
        if(reset || !stopped || !pending.Valid())parked.reset();
        else parked=pending;
        pending={};
        stopped=false;
    }
    void Position(Point value){
        std::lock_guard<std::mutex> guard(lock);
        pending=value;
        if(!pending.Valid())parked.reset();
    }
    void Speed(float speed){
        std::lock_guard<std::mutex> guard(lock);
        stopped=std::abs(speed)<0.05f;
        if(!stopped)parked.reset();
    }
    std::optional<Point> Snapshot(){
        std::lock_guard<std::mutex> guard(lock);
        return parked;
    }
};
inline Tracker truck;
}

#pragma once
#include <algorithm>
#include <string>
#include <vector>
namespace coaches {
inline constexpr int DefaultDeparture=10*60;
inline constexpr int DepartureMinutes(int hour,int minute){
    return hour>=0 && hour<24 && minute>=0 && minute<60 ? hour*60+minute : -2;
}
inline constexpr bool ValidDeparture(int minutes){
    return minutes>=0 && minutes<1440;
}
// Source and final destination count towards the user-selected 24-point limit.
inline bool ValidRoute(const std::vector<std::string>& points){
    if(points.size()<2||points.size()>24)return false;
    for(std::size_t i=0;i<points.size();++i){
        if(points[i].empty()||std::find(points.begin(),points.begin()+i,points[i])!=points.begin()+i)return false;
    }
    return true;
}
}

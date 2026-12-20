#pragma once
#include "engine/settlement/city_style.hpp"
#include <algorithm>
#include <cmath>

namespace omg::settlement::walkable {
// The replacement core has a single public frontage per parcel. Party
// walls stay blind; a projecting service wing gets only high clerestories.
enum class Elevation { Frontage, Rear, Service, Gable };

inline Elevation returnWall(const city::CityStyle &s,double x) {
    return (x>0)==((s.key&1)!=0) ? Elevation::Gable : Elevation::Service;
}

// Metres along the wall, in parcel-local coordinates. The occupied office
// and its distance shell consume these same reveals and sill heights.
inline constexpr double rebate=.058, lintel=.30;
inline void openingRun(Elevation face,const city::CityStyle &s,
                       double lo,double hi,bool office,auto emit) {
    if(face==Elevation::Gable) return;
    const bool service=face==Elevation::Service;
    const bool front=face==Elevation::Frontage;
    const double length=hi-lo;
    const double module=office ? s.bay+1.18 : s.bay+.54;
    const int count=service ? 2 : std::max(1,int(std::round(length/module)));
    const double pitch=length/count;
    const double ratio=office ? (front?.61:.48) : (front?.416+.008*s.rhythm:.432);
    const double width=service ? 1.75 : std::min(office?2.54:2.08,pitch*ratio);
    const double sill=service ? 1.22 : (office?.73:.74)+(front?0.:.11)+.03*s.rhythm;
    for(int j=0;j<count;++j) {
        const double x=lo+(j+.5)*pitch;
        emit(x-width*.5,x+width*.5,sill,office && front && (j+s.rhythm)%2==0);
    }
}
} // namespace omg::settlement::walkable

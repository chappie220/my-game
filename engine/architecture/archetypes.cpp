#include "engine/architecture/archetypes.hpp"
#include "engine/settlement/model.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <utility>

namespace omg::architecture {
namespace {
using enum Category;
using enum Massing;
using enum Structure;
using enum RoofShape;
using enum FacadeBay;
using enum Supply;
using enum Fixture;
using Vec = glm::dvec3;

// Programmes are reused across sectors. The fitting selects the occupied
// footprint, aisle pitch and local room subdivision independently of its label.
constexpr SpaceUse bedroom{"bedroom", Bed}, living{"living", Sofa},
    kitchen{"kitchen", Range}, nursery{"nursery", Cot},
    mess{"refectory", Table}, laundry{"laundry", Basin}, lounge{"lounge", Seat},
    bath{"washroom", Basin}, study{"study", Desk}, bunkroom{"bunk room", Bunk},
    change{"changing", Locker}, common{"common room", Table},
    reception{"reception", Desk}, office{"office", Desk},
    store{"stock room", Shelf}, tills{"checkouts", Checkout},
    retail{"sales floor", Display}, pantry{"pantry", Cabinet},
    prep{"preparation", Bench}, cold{"cold room", Cooler},
    dining{"dining", Table}, gallery{"gallery", Display},
    counter{"service counter", Checkout}, vault{"vault", Cabinet},
    reading{"reading room", Table}, stacks{"stacks", Shelf},
    tuition{"classroom", Desk}, lecture{"lecture theatre", Seat},
    workroom{"workroom", Bench}, media{"media suite", Console},
    rehearsal{"rehearsal", Stage}, auditorium{"auditorium", Seat},
    waiting{"waiting", Seat}, exam{"consultation", Cot},
    dispensary{"dispensary", Cabinet}, ward{"ward", Bed},
    clean{"sterile store", Cabinet}, therapy{"treatment", Chair},
    control{"control", Console}, monitoring{"monitoring", Display},
    server{"servers", Rack}, batteries{"battery banks", Rack},
    intake{"intake", Bench}, instruments{"instruments", Cabinet},
    optics{"optical tables", Bench}, robotCell{"robot cell", Robot},
    testCell{"test stand", Machine}, fume{"extraction", Hood},
    locker{"equipment issue", Locker}, machine{"machine shop", Machine},
    workshop{"repair", Bench}, dock{"transfer dock", Hoist},
    crating{"packaging", Pallet}, dispatch{"dispatch", Console},
    storage{"bulk storage", Rack}, sorting{"sorting", Conveyor},
    motors{"drive floor", Machine}, station{"switch room", Switchgear},
    cooling{"cooling", Fan}, supplyRoom{"pumping", Pump},
    tankFarm{"storage tanks", Tank}, turbineHall{"generator hall", Turbine},
    furnace{"heat treatment", Furnace}, parking{"vehicle bays", Vehicle},
    ticket{"ticketing", Checkout}, gates{"access gates", Turnstile},
    platform{"platform", Seat}, plant{"air handling", Fan};

// Nominal plot in metres, storeys and floor-to-floor height. Main functions
// face the approach. Ancillary wings exchange primary and secondary functions.
// clang-format off
constexpr Archetype catalogue[] = {
  {"Garden Cottage",Residential,Slab,Stud,Hip,Punched,12,12,1,3.1,Domestic,{living,bedroom,kitchen}},
  {"Farmstead",Residential,Corner,TimberTruss,Gable,Arcade,24,21,2,3.4,Domestic,{kitchen,bedroom,pantry}},
  {"Duplex",Residential,Steps,Bearing,Gable,Balcony,24,15,2,3.1,DistrictHeat,{living,bedroom,bath}},
  {"Courtyard House",Residential,Garden,Bearing,Hip,Arcade,33,24,2,3.2,Domestic,{living,study,bedroom}},
  {"Terraced Houses",Residential,Terrace,Stud,Gable,Punched,36,18,3,3.1,Domestic,{bedroom,kitchen,living}},
  {"Family Apartments",Residential,Spine,Concrete,Flat,Balcony,36,24,8,3.1,DistrictHeat,{living,bedroom,nursery}},
  {"Student Residence",Residential,Forecourt,Precast,Green,Ribbon,42,27,6,3.2,Data,{bedroom,study,common}},
  {"Worker Hostel",Residential,Slab,Precast,Shed,Punched,30,18,4,3.1,DistrictHeat,{bunkroom,mess,laundry}},
  {"Senior Residence",Residential,Pavilions,Bearing,Hip,Balcony,42,21,2,3.4,MedicalGas,{bedroom,lounge,therapy}},
  {"Live Work Loft",Residential,Corner,Portal,Sawtooth,Curtain,27,24,2,4.5,Exhaust,{workroom,living,kitchen}},
  {"Cooperative Housing",Residential,Twin,TimberTruss,Green,Screen,36,24,4,3.3,Domestic,{common,bedroom,laundry}},
  {"Serviced Apartments",Residential,Cascade,ShearCore,Flat,Curtain,42,24,12,3.4,DistrictHeat,{bedroom,reception,pantry}},
  {"Tower Flats",Residential,Cross,ShearCore,Flat,Balcony,36,30,16,3.2,SmokeExtract,{bedroom,living,study}},
  {"Emergency Shelter",Residential,Gate,Precast,Vault,Louvre,36,27,1,4.3,FilteredAir,{bunkroom,intake,bath}},

  {"Supermarket",Commercial,Slab,Portal,Flat,Loading,36,30,1,6,Refrigeration,{store,tills,cold}},
  {"Food Market",Commercial,Spine,TimberTruss,Vault,Arcade,42,27,1,6,Drainage,{retail,prep,cold}},
  {"Restaurant",Commercial,Corner,Bearing,Hip,Arcade,24,18,1,4,Exhaust,{dining,kitchen,pantry}},
  {"Bakery",Commercial,Slab,Bearing,Gable,Punched,15,15,1,4,Steam,{kitchen,counter,prep}},
  {"Department Store",Commercial,Twin,Concrete,Flat,Curtain,48,36,5,4.6,SmokeExtract,{retail,tills,storage}},
  {"Shopping Arcade",Commercial,Gate,SpaceFrame,Vault,Curtain,42,33,3,4.8,FilteredAir,{retail,dining,store}},
  {"Business Hotel",Commercial,Spine,ShearCore,Flat,Ribbon,42,30,10,3.6,Domestic,{bedroom,reception,laundry}},
  {"Office Tower",Commercial,Steps,ShearCore,Flat,Curtain,36,24,16,4,Data,{office,common,server}},
  {"Bank Branch",Commercial,Slab,Concrete,Flat,Screen,24,18,2,4.2,Data,{counter,office,vault}},
  {"Cinema",Commercial,Cascade,SpaceFrame,Shed,Screen,45,36,2,7,SmokeExtract,{auditorium,ticket,media}},
  {"Auto Showroom",Commercial,Corner,Portal,Shed,Curtain,42,27,1,6,Exhaust,{parking,reception,workshop}},
  {"Tailor Shop",Commercial,Slab,Stud,Shed,Arcade,12,12,1,3.4,Domestic,{workroom,retail,change}},

  {"Kindergarten",Education,Pavilions,Stud,Hip,Arcade,36,24,1,3.6,Domestic,{nursery,common,bath}},
  {"Elementary School",Education,Garden,Bearing,Gable,Ribbon,42,30,3,3.8,DistrictHeat,{tuition,reading,mess}},
  {"Secondary School",Education,Forecourt,Precast,Flat,Ribbon,45,33,4,4,FilteredAir,{tuition,workroom,locker}},
  {"Lecture Centre",Education,Cascade,Concrete,Monitor,Screen,36,30,3,5,Data,{lecture,media,office}},
  {"Music Conservatory",Education,Twin,Concrete,Vault,Arcade,42,27,3,5,FilteredAir,{rehearsal,lecture,change}},
  {"Art College",Education,Terrace,TimberTruss,Sawtooth,Curtain,42,24,2,4.6,Exhaust,{workroom,gallery,store}},
  {"Robotics Training Hall",Education,Spine,Portal,Monitor,Ribbon,36,30,1,7,CompressedAir,{robotCell,tuition,control}},
  {"Culinary Institute",Education,Corner,Concrete,Green,Louvre,30,24,3,4.2,Steam,{kitchen,tuition,cold}},
  {"Driving School",Education,Slab,Portal,Gable,Loading,30,21,1,5,Exhaust,{parking,media,office}},
  {"Computing College",Education,Cross,ShearCore,Green,Screen,42,36,6,4,Data,{media,tuition,server}},

  {"General Hospital",Healthcare,Cross,ShearCore,Flat,Ribbon,48,42,9,4.2,MedicalGas,{ward,exam,dispensary}},
  {"Family Clinic",Healthcare,Corner,Bearing,Hip,Punched,24,18,2,3.6,Domestic,{exam,waiting,office}},
  {"Dental Surgery",Healthcare,Slab,Concrete,Green,Punched,18,15,2,3.6,CompressedAir,{therapy,waiting,clean}},
  {"Rehabilitation Centre",Healthcare,Garden,TimberTruss,Green,Balcony,39,27,3,3.8,DistrictHeat,{therapy,ward,change}},
  {"Maternity Hospital",Healthcare,Twin,Concrete,Flat,Balcony,39,30,5,4,MedicalGas,{ward,nursery,exam}},
  {"Imaging Centre",Healthcare,Steps,Concrete,Flat,Screen,30,24,2,4.5,Refrigeration,{testCell,control,change}},
  {"Emergency Department",Healthcare,Gate,Portal,Shed,Loading,42,30,1,5,MedicalGas,{exam,parking,clean}},

  {"Town Hall",Civic,Forecourt,Bearing,Hip,Arcade,42,33,4,4.5,DistrictHeat,{office,counter,stacks}},
  {"Library",Civic,Terrace,Concrete,Green,Curtain,36,27,3,4.3,FilteredAir,{stacks,reading,media}},
  {"Museum",Civic,Spine,SpaceFrame,Monitor,Screen,48,36,3,5,FilteredAir,{gallery,workroom,vault}},
  {"Theatre",Civic,Cascade,SpaceFrame,Vault,Arcade,45,36,2,8,SmokeExtract,{rehearsal,auditorium,media}},
  {"Police Station",Civic,Corner,Concrete,Flat,Punched,30,27,3,3.8,Data,{dispatch,intake,locker}},
  {"Fire Station",Civic,Steps,Portal,Gable,Loading,36,24,2,5.5,Exhaust,{parking,dispatch,bunkroom}},
  {"Courthouse",Civic,Cross,Concrete,Hip,Screen,42,36,4,5,Data,{auditorium,office,vault}},
  {"Sports Centre",Civic,Slab,SpaceFrame,Vault,Ribbon,48,36,1,10,Drainage,{SpaceUse{"bleachers",Seat},change,locker}},

  {"Cleanroom",Research,Slab,Precast,Flat,Louvre,36,30,1,6,FilteredAir,{instruments,change,plant}},
  {"Materials Laboratory",Research,Corner,Portal,Sawtooth,Ribbon,30,24,2,5,CompressedAir,{testCell,prep,fume}},
  {"Photonics Lab",Research,Slab,Concrete,Flat,Punched,24,21,2,4.5,FilteredAir,{optics,instruments,control}},
  {"Wind Tunnel",Research,Spine,SpaceFrame,Vault,Louvre,42,42,1,8,HighVoltage,{plant,testCell,control}},
  {"Astronomy Observatory",Research,Steps,Concrete,Vault,Screen,30,24,2,6,Data,{optics,monitoring,server}},
  {"Computing Centre",Research,Twin,Precast,Flat,Louvre,42,27,4,4.5,Refrigeration,{server,control,cooling}},
  {"Structural Test Lab",Research,Gate,Portal,Monitor,Loading,42,36,1,11,HighVoltage,{testCell,dock,workshop}},
  {"Hydraulics Lab",Research,Forecourt,Concrete,Shed,Ribbon,42,30,1,6,ProcessWater,{supplyRoom,tankFarm,control}},
  {"Robotics Lab",Research,Terrace,Portal,Sawtooth,Curtain,39,27,2,5,Data,{robotCell,workshop,media}},
  {"Metrology Centre",Research,Garden,Concrete,Green,Screen,39,27,2,4,FilteredAir,{instruments,optics,office}},

  {"Steelworks",Industrial,Spine,Portal,Monitor,Louvre,48,42,1,14,ProcessWater,{furnace,dock,cooling}},
  {"Shipyard",Industrial,Corner,SpaceFrame,Vault,Loading,48,42,1,16,CompressedAir,{dock,machine,crating}},
  {"Construction Site",Industrial,Slab,Portal,Flat,Screen,36,30,4,4,HighVoltage,{dock,crating,locker}},
  {"Automotive Plant",Industrial,Gate,Portal,Sawtooth,Loading,48,36,1,9,CompressedAir,{robotCell,sorting,dock}},
  {"Machine Works",Industrial,Slab,Portal,Sawtooth,Ribbon,36,30,1,7,CompressedAir,{machine,workshop,crating}},
  {"Dairy",Industrial,Garden,Precast,Flat,Loading,42,30,2,5,Refrigeration,{tankFarm,prep,cold}},
  {"Paper Mill",Industrial,Steps,Portal,Monitor,Loading,42,36,2,8,Steam,{motors,sorting,tankFarm}},
  {"Textile Mill",Industrial,Terrace,Bearing,Sawtooth,Punched,42,27,2,5,Exhaust,{machine,workroom,store}},
  {"Glassworks",Industrial,Twin,Portal,Monitor,Louvre,48,36,1,10,Exhaust,{furnace,machine,storage}},
  {"Electronics Assembly",Industrial,Cross,Precast,Flat,Ribbon,42,36,3,5,FilteredAir,{robotCell,prep,testCell}},

  {"Thermal Power Station",Energy,Steps,Portal,Monitor,Louvre,48,36,2,10,Steam,{turbineHall,furnace,station}},
  {"Hydro Turbine Hall",Energy,Slab,Concrete,Vault,Louvre,36,30,1,12,ProcessWater,{turbineHall,dock,supplyRoom}},
  {"Wind Farm Depot",Energy,Corner,Portal,Gable,Loading,36,27,1,8,HighVoltage,{workshop,dock,station}},
  {"Solar Inverter Hall",Energy,Slab,Precast,Shed,Louvre,27,18,1,5,HighVoltage,{station,cooling,control}},
  {"Grid Substation",Energy,Pavilions,Concrete,Flat,Screen,42,27,1,6,HighVoltage,{station,control,locker}},
  {"Battery Storage",Energy,Terrace,Precast,Flat,Louvre,42,24,1,5,Refrigeration,{batteries,station,cooling}},
  {"District Heating Plant",Energy,Spine,Portal,Gable,Louvre,42,30,1,8,DistrictHeat,{furnace,supplyRoom,tankFarm}},
  {"Geothermal Station",Energy,Forecourt,Concrete,Flat,Loading,42,33,1,7,Steam,{supplyRoom,turbineHall,cooling}},
  {"Fuel Terminal",Energy,Gate,Portal,Shed,Louvre,45,33,1,8,Drainage,{tankFarm,supplyRoom,dispatch}},
  {"Grid Control Centre",Energy,Cross,ShearCore,Flat,Screen,36,30,4,4.5,Data,{control,monitoring,station}},

  {"Cold Store",Logistics,Slab,Precast,Flat,Loading,36,30,1,8,Refrigeration,{cold,crating,plant}},
  {"Parcel Hub",Logistics,Cross,Portal,Monitor,Loading,48,36,1,7,Data,{sorting,dispatch,parking}},
  {"Container Depot",Logistics,Corner,Portal,Flat,Loading,48,36,1,10,HighVoltage,{dock,crating,dispatch}},
  {"Bonded Warehouse",Logistics,Gate,Precast,Flat,Screen,42,33,2,6,Data,{storage,intake,vault}},
  {"Grain Elevator",Logistics,Twin,Concrete,Monitor,Louvre,42,27,1,17,Exhaust,{tankFarm,sorting,control}},
  {"Distribution Centre",Logistics,Spine,SpaceFrame,Gable,Loading,48,42,1,9,SmokeExtract,{storage,sorting,dock}},
  {"Furniture Warehouse",Logistics,Slab,Portal,Gable,Screen,39,30,1,7,Domestic,{crating,retail,storage}},
  {"Postal Exchange",Logistics,Steps,Bearing,Hip,Loading,36,24,2,4.5,Data,{sorting,counter,storage}},

  {"Rail Concourse",Transit,Spine,SpaceFrame,Vault,Curtain,48,42,2,8,SmokeExtract,{platform,gates,ticket}},
  {"Bus Terminal",Transit,Forecourt,Portal,Shed,Arcade,42,33,1,6,Exhaust,{waiting,parking,dispatch}},
  {"Airport Terminal",Transit,Cross,SpaceFrame,Monitor,Curtain,48,42,2,7,FilteredAir,{gates,sorting,waiting}},
  {"Ferry Terminal",Transit,Terrace,Portal,Vault,Ribbon,42,27,2,5,Drainage,{ticket,waiting,dock}},
  {"Tram Depot",Transit,Slab,Portal,Monitor,Loading,42,42,1,8,HighVoltage,{parking,dock,workshop}},
  {"Taxi Exchange",Transit,Pavilions,Stud,Shed,Screen,36,21,1,4,Data,{dispatch,waiting,change}},
  {"Parking Structure",Transit,Twin,Precast,Flat,Screen,48,36,5,3.5,Exhaust,{parking,gates,counter}},
  {"Rail Signal Box",Transit,Steps,Bearing,Gable,Ribbon,24,18,2,4,Data,{control,station,office}},
  {"Cable Car Terminal",Transit,Corner,TimberTruss,Shed,Curtain,30,24,2,5,HighVoltage,{motors,platform,gates}},
  {"Bicycle Station",Transit,Garden,TimberTruss,Green,Arcade,36,24,1,4,Domestic,{storage,workshop,change}},

  {"Water Works",Municipal,Spine,Concrete,Monitor,Ribbon,42,33,1,7,ProcessWater,{tankFarm,supplyRoom,intake}},
  {"Sewer Lift Station",Municipal,Slab,Concrete,Green,Louvre,24,18,1,6,Drainage,{supplyRoom,plant,station}},
  {"Recycling Centre",Municipal,Corner,Portal,Sawtooth,Loading,42,33,1,7,Exhaust,{sorting,machine,crating}},
  {"Road Maintenance Yard",Municipal,Forecourt,Portal,Gable,Loading,45,30,1,6,CompressedAir,{parking,workshop,store}},
  {"Telecom Exchange",Municipal,Steps,Precast,Flat,Louvre,30,24,3,4.2,Data,{server,station,workshop}},
  {"Sanitation Depot",Municipal,Gate,Concrete,Shed,Loading,42,33,1,6,Drainage,{parking,supplyRoom,change}},

  {"Metro Station",Underground,Spine,CutCover,Flat,Arcade,48,42,2,6,SmokeExtract,{platform,gates,plant}},
  {"Cavern Garage",Underground,Twin,LinedRock,Vault,Loading,48,36,2,4,Exhaust,{parking,control,plant}},
  {"Service Gallery",Underground,Slab,CutCover,Flat,Louvre,18,42,1,5,Drainage,{station,supplyRoom,workshop}},
  {"Mine Winding Room",Underground,Corner,LinedRock,Vault,Loading,36,30,1,8,CompressedAir,{dock,motors,control}},
  {"Subsurface Laboratory",Underground,Cross,LinedRock,Vault,Screen,42,36,3,5,FilteredAir,{testCell,instruments,change}},
  {"Stormwater Cistern",Underground,Garden,CutCover,Flat,Louvre,42,30,1,9,ProcessWater,{tankFarm,supplyRoom,station}},
  {"Buried Archive",Underground,Gate,CutCover,Flat,Screen,42,30,2,4,FilteredAir,{stacks,vault,reading}},
  {"Underground Mall",Underground,Terrace,CutCover,Flat,Arcade,45,30,2,5,SmokeExtract,{retail,dining,gates}},
};
// clang-format on

void massing(ArchetypePlan &p) {
  auto &a = p.type;
  unsigned n = a.floors, mid = (n + 1) / 2;
  double z = a.category == Underground ? -double(n) * a.storey - 7. : 0.;
  auto add = [&](double left, double front, double right, double rear,
                 unsigned levels) {
    p.masses.push_back(
        {{left * p.width, front * p.depth, z},
         {right * p.width, rear * p.depth, z + levels * a.storey},
         levels});
  };
  // Recesses and lower shoulders follow the programme. The principal
  // volume always comes first, even when set back behind a forecourt.
  switch (a.massing) {
  case Slab:
    add(0, 0, 1, 1, n);
    break;
  case Corner:
    add(0, 0, 1, .56, n);
    add(0, .56, .65, 1, mid);
    break;
  case Steps:
    add(0, 0, 1, .55, mid);
    add(.22, .55, 1, 1, n);
    break;
  case Forecourt:
    add(.3, .35, .7, 1, n);
    add(0, 0, .3, 1, mid);
    add(.7, 0, 1, 1, mid);
    break;
  case Garden:
    add(.3, 0, .7, .56, n);
    add(0, 0, .3, 1, n);
    add(.7, 0, 1, 1, n);
    break;
  case Spine:
    add(.28, 0, .72, 1, n);
    add(0, 0, .28, .74, mid);
    add(.72, 0, 1, .74, mid);
    break;
  case Twin:
    add(.35, .18, .65, .82, 1);
    add(0, 0, .35, 1, n);
    add(.65, 0, 1, 1, n);
    break;
  case Terrace:
    add(.33, 0, .67, .9, n);
    add(0, .12, .33, 1, mid);
    add(.67, .22, 1, .85, 1);
    break;
  case Cross:
    add(.3, 0, .7, 1, n);
    add(0, .22, .3, .78, mid);
    add(.7, .22, 1, .78, mid);
    break;
  case Gate:
    add(.32, .45, .68, 1, n);
    add(0, 0, .32, .9, n);
    add(.68, 0, 1, .9, n);
    break;
  case Cascade:
    add(.28, .15, .72, 1, n);
    add(0, 0, .28, .76, 1);
    add(.72, 0, 1, .9, mid);
    break;
  case Pavilions:
    add(.35, 0, .65, 1, n);
    add(0, .2, .28, .87, n);
    add(.72, .2, 1, .87, n);
    break;
  }
}

// Spacing between transverse frames, section thickness, and rail height.
struct FrameRule {
  double pitch, section, rail;
};
constexpr FrameRule frameRules[] = {
    {2.4, .12, .18}, {3.6, .30, .25}, {4.5, .22, .4}, {6, .38, .45},
    {7.5, .5, .5},   {6, .32, .6},    {9, .26, .8},   {5.4, .4, .48},
    {2.1, .45, .55}, {4.8, .55, .55}};
void skeleton(ArchetypePlan &p, const Volume &m) {
  const auto rule = frameRules[std::to_underlying(p.type.structure)];
  double x = m.lo.x, y = m.lo.y, z = m.lo.z;
  Vec size = m.hi - m.lo;
  int spans = int(std::ceil(size.y / rule.pitch));
  double rise = size.x * .16;
  for (int i = 0; i <= spans; i++) {
    double v = y + size.y * i / spans;
    for (double u : {x, m.hi.x}) {
      p.frame.push_back({{u, v, z}, {u, v, m.hi.z}, rule.section});
      if (i < spans)
        p.frame.push_back(
            {{u, v, m.hi.z}, {u, v + size.y / spans, m.hi.z}, rule.rail});
    }
    for (unsigned level = 1; level <= m.floors; level++) {
      double h = z + level * p.type.storey;
      p.frame.push_back({{x, v, h}, {m.hi.x, v, h}, rule.rail});
    }
    // Knee braces for rigid portals, open-web trusses for long spans
    // and continuous longitudinal boundary beams around the shear core.
    switch (p.type.structure) {
    case Portal:
      for (double direction : {-1., 1.}) {
        double u = direction > 0 ? x : m.hi.x;
        p.frame.push_back({{u, v, m.hi.z - 1.2},
                           {u + direction * 1.8, v, m.hi.z},
                           rule.section});
      }
      break;
    case TimberTruss:
    case SpaceFrame: {
      int panels = int(std::ceil(size.x / 2.));
      for (int k = 0; k < panels; ++k) {
        double u = x + size.x * k / panels, s = size.x / panels;
        Vec lower{u + s * .5, v, m.hi.z - rule.rail};
        p.frame.push_back({{u, v, m.hi.z}, lower, rule.section * .5});
        p.frame.push_back({lower, {u + s, v, m.hi.z}, rule.section * .5});
      }
      break;
    }
    case ShearCore:
      if (i == 0)
        for (double edge : {-.98, .98}) {
          double u = x + size.x * .5 + edge;
          for (unsigned level = 1; level <= m.floors; level++) {
            double h = z + level * p.type.storey;
            p.frame.push_back({{u, y, h}, {u, m.hi.y, h}, rule.section});
          }
        }
      break;
    case Stud:
    case Concrete:
    case Precast:
    case CutCover:
    case Bearing:
    case LinedRock:
      break;
    }
    Vec last{x, v, m.hi.z};
    auto roof = [&](double s, double t) {
      Vec next{x + s * size.x, v, m.hi.z + t * rise};
      p.roofMembers.push_back({last, next, rule.section});
      last = next;
    };
    switch (p.type.roof) {
    case Flat:
      roof(1, 0);
      break;
    case Gable:
      roof(.5, 1);
      roof(1, 0);
      break;
    case Shed:
      roof(1, .7);
      break;
    case Monitor:
      roof(.36, .25);
      roof(.36, .65);
      roof(.64, .65);
      roof(.64, .25);
      roof(1, 0);
      break;
    case Sawtooth:
      for (int j = 1; j <= 3; j++) {
        roof(j / 3., .52);
        roof(j / 3., 0);
      }
      break;
    case Vault:
      for (int j = 1; j <= 8; j++) {
        double t = j / 8.;
        roof(t, 4 * t * (1 - t));
      }
      break;
    case Hip:
      roof(.5, 2. * std::min(i, spans - i) / spans);
      roof(1, 0);
      break;
    case Green:
      roof(.08, .08);
      roof(.92, .08);
      roof(1, 0);
      break;
    }
  }
}

struct BayRule {
  double pitch, glazing, sill, head, door;
};
constexpr BayRule bayRules[] = {
    {3, .52, .29, .77, 1.35}, {3.6, .74, .03, .83, 1.6},
    {3, .92, .3, .8, 1.8},    {2.1, .94, .07, .93, 1.9},
    {2.4, .4, .18, .88, 1.6}, {6, .73, .38, .7, 4.4},
    {3.6, .8, .45, .92, 2.4}, {4.5, .77, .09, .87, 3.2}};
void facade(ArchetypePlan &p, const Volume &m, unsigned floor) {
  const auto rule = bayRules[std::to_underlying(p.type.facade)];
  double w = m.hi.x - m.lo.x, h = p.type.storey;
  int count = 2 * int((w / rule.pitch - 1) / 2) + 1;
  double pitch = w / count;
  for (int i = 0; i < count; ++i) {
    bool entry = !floor && i == count / 2;
    double x = m.lo.x + pitch * (i + .5), y = m.lo.y, z = m.lo.z + floor * h;
    double half = .5 * (entry ? rule.door : pitch * rule.glazing);
    double top = entry
                     ? (p.type.facade == Loading ? std::min(4.8, h * .84) : 2.4)
                     : h * rule.head;
    p.bays.push_back({{x - half, y, z + (entry ? 0. : h * rule.sill)},
                      {x + half, y, z + top},
                      entry});
  }
}

// Physical envelope and working aisle in metres. Individual, wall-run,
// bench-row and island layouts all leave a continuous approach to the door.
enum Arrangement { Single, Wall, Rows, Islands };
struct FitRule {
  double width, depth, height, aisle;
  Arrangement layout;
};
// clang-format off
constexpr FitRule fittings[]={
  {1.3,2.1,.6,1.3,Wall},  // Bed
  {.95,2.1,1.9,1,Rows},   // Bunk
  {1.95,.9,.8,1.4,Single},// Sofa
  {.7,1.2,.92,.35,Wall},  // Range
  {.65,.8,.95,.7,Wall},   // Basin
  {1.6,.9,.75,1.7,Islands},// Table
  {1.2,.72,.78,1.2,Rows}, // Desk
  {.55,.6,1.9,.1,Wall},   // Locker
  {.7,1.8,2,1.4,Rows},    // Shelf
  {.9,1.6,1,1.35,Rows},   // Checkout
  {1.1,1.1,1.3,2,Islands},// Display
  {.58,.72,.85,.73,Rows}, // Seat
  {1.6,.9,1.3,1.5,Rows},  // Console
  {.87,2,.95,1.9,Islands},// Cot
  {.85,1.6,1.2,1.5,Islands},// Chair
  {1.9,.85,.95,1.5,Rows}, // Bench
  {.9,1.45,2.2,.5,Wall},   // Hood
  {.6,.9,2,.12,Wall},     // Cabinet
  {.9,2.1,2.5,1.8,Rows},  // Rack
  {1.2,2,2.2,1.5,Wall},   // Cooler
  {2.2,2.1,2.3,2.3,Islands},// Machine
  {2.6,2.6,2.8,2,Islands},// Robot
  {3.3,3.4,4.6,4,Islands},// Furnace
  {2.6,2.6,3.6,1.8,Islands},// Tank
  {3.4,4.8,4,4,Islands},  // Turbine
  {.9,1.1,2.4,.15,Wall},  // Switchgear
  {1.3,3.6,1.1,2,Rows},   // Conveyor
  {1.2,1,1.4,.95,Rows},   // Pallet
  {2.5,2.5,2.8,3.5,Single},// Hoist
  {.45,1.4,1.1,1,Rows},   // Turnstile
  {1.5,2.4,1.8,2,Islands},// Pump
  {1.65,1.65,2.4,1,Wall}, // Fan
  {3,2.4,.6,2,Single},    // Stage
  {2.2,4.7,2.2,2,Rows}    // Vehicle
};
// clang-format on
constexpr double diameters[] = {.05, .12, .42, .08, .025, .36, .04,
                                .2,  .06, .24, .13, .18,  .55};

void furnish(ArchetypePlan &p, std::size_t index, bool left) {
  auto &room = p.rooms[index];
  auto kind = room.use.fixture;
  auto r = fittings[std::to_underlying(kind)];
  auto extent = room.hi - room.lo;
  Vec size{r.width, r.depth, r.height};
  constexpr double path = 1.1;
  double width = extent.x - path;
  assert(width >= r.width && extent.y >= r.depth && extent.z >= r.height);
  int nx = (r.layout == Single || r.layout == Wall)
               ? 1
               : int((width + r.aisle) / (r.width + r.aisle));
  int ny =
      r.layout == Single ? 1 : int((extent.y + r.aisle) / (r.depth + r.aisle));
  // Distribute free space after reserving the full working aisle. Island
  // rows are offset to make paired equipment backs accessible.
  double freeX = (width - nx * r.width - (nx - 1) * r.aisle) / nx;
  double freeY = (extent.y - ny * r.depth - (ny - 1) * r.aisle) / ny;
  for (int i = 0; i < nx; ++i)
    for (int j = 0; j < ny; ++j) {
      double offset = r.layout == Islands ? (j % 2 ? .75 : .25) : .5;
      double u = r.layout == Wall
                     ? 0.
                     : freeX * offset + i * (freeX + r.width + r.aisle);
      Vec at{left ? room.lo.x + u : room.hi.x - u - r.width,
             room.lo.y + freeY * .5 + j * (freeY + r.aisle + r.depth),
             room.lo.z};
      p.equipment.push_back({kind, index, at, at + size});
    }
}

void fitFloor(ArchetypePlan &p, const Volume &m, unsigned floor, bool wing) {
  auto &a = p.type;
  double cx = (m.lo.x + m.hi.x) * .5, z = m.lo.z + floor * a.storey;
  double ceiling = z + a.storey - .35;
  auto service = a.supply;
  double bore = diameters[std::to_underlying(service)];
  double length = m.hi.y - m.lo.y;
  double bias = (int((p.id >> 8) % 9) - 4) * .01;
  double mid = m.lo.y + length * (length >= 14 ? .5 + bias : .5);
  bool primaryLeft = (p.id & 1) == 0;
  // A vertical riser at the rear feeds a longitudinal main on each
  // storey. Branches terminate over the in-room working aisle.
  p.services.push_back(
      {service, {cx, m.lo.y, ceiling}, {cx, m.hi.y, ceiling}, bore});
  auto zone = [&](SpaceUse use, bool left, double start, double end) {
    double inner = cx + (left ? -.98 : .98);
    double x0 = left ? m.lo.x + .25 : inner, x1 = left ? inner : m.hi.x - .25;

    // Enclose private accommodation individually along the shared corridor.
    double module = 0.;
    if (use.fixture == Bed || use.fixture == Cot || use.fixture == Sofa)
      module = 4.2;
    else if (use.fixture == Desk || use.fixture == Chair)
      module = 7.2;
    else if (use.fixture == Bunk || use.fixture == Console)
      module = 9.;
    int cells = module ? std::max(1, int((end - start) / module)) : 1;
    double step = (end - start) / cells;
    for (int j = 0; j < cells; j++) {
      double y0 = start + j * step, y1 = y0 + step;
      double y = (y0 + y1) * .5;
      p.rooms.push_back(
          {use, {x0, y0 + .15, z}, {x1, y1 - .15, ceiling}, {inner, y, z}});
      p.services.push_back({service,
                            {cx, y, ceiling},
                            {inner + (left ? -.6 : .6), y, ceiling},
                            bore * .6});
      furnish(p, p.rooms.size() - 1, left);
    }
  };
  zone(a.spaces[wing], primaryLeft, m.lo.y, m.hi.y);
  zone(a.spaces[!wing], !primaryLeft, m.lo.y, mid);
  zone(a.spaces[2], !primaryLeft, mid, m.hi.y);
}
} // namespace

std::span<const Archetype> archetypes() { return catalogue; }

ArchetypePlan generateArchetype(const Archetype &a, std::uint64_t seed) {
  std::uint64_t key = 0;
  for (unsigned char c : a.name)
    key = key * 131 + c;
  auto id = city::derive(seed, 820, key);
  ArchetypePlan p{
      a,  id, {0., 0.}, double(a.width), double(a.depth), {}, {}, {}, {},
      {}, {}, {}};
  massing(p);
  for (auto &m : p.masses) {
    skeleton(p, m);
    double x = (m.lo.x + m.hi.x) * .5;
    p.services.push_back({a.supply,
                          {x, m.hi.y, m.lo.z},
                          {x, m.hi.y, m.hi.z},
                          diameters[std::to_underlying(a.supply)]});
    for (unsigned level = 0; level < m.floors; level++) {
      facade(p, m, level);
      fitFloor(p, m, level, &m != &p.masses.front());
    }
  }
  return p;
}
std::vector<ArchetypePlan> generateDistrict(std::uint64_t seed) {
  std::vector<ArchetypePlan> lots;
  lots.reserve(std::size(catalogue));
  for (auto &a : catalogue)
    lots.push_back(generateArchetype(a, seed));
  std::ranges::sort(lots, {}, &ArchetypePlan::id);
  for (std::size_t i = 0; i < lots.size(); ++i) {
    auto &lot = lots[i];
    lot.origin = {64. * (i % 12) + (64. - lot.width) * .5, 60. * (i / 12) + 6.};
  }
  return lots;
}
} // namespace omg::architecture
namespace omg::architecture {
const Archetype &frontage(Parcel p, std::uint64_t id) {
  static const auto choices = [] {
    std::array<std::vector<const Archetype *>, 5> kits;
    using enum Category;
    for (auto &a : archetypes()) {
      if (a.category == Underground)
        continue;
      auto add = [&](Parcel zone) { kits[unsigned(zone)].push_back(&a); };
      if (a.category == Residential || a.category == Education ||
          a.category == Healthcare)
        add(Parcel::Housing);
      if (a.category == Commercial || a.category == Transit ||
          a.category == Civic)
        add(Parcel::Centre);
      if (a.category == Industrial || a.category == Logistics)
        add(Parcel::Works);
      if (a.category == Municipal || a.category == Energy)
        add(Parcel::Utilities);
      if (a.category == Research || a.category == Education)
        add(Parcel::Campus);
    }
    return kits;
  }();
  auto &pool = choices[unsigned(p)];
  return *pool[id % pool.size()];
}
} // namespace omg::architecture

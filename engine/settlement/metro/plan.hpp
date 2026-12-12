#pragma once

#include "engine/planet/coordinates.hpp"
#include "engine/settlement/global.hpp"
#include "engine/settlement/metro/options.hpp"
#include <limits>
#include <optional>

namespace omg::city::metro {
inline constexpr unsigned none = std::numeric_limits<unsigned>::max();
using Quad = std::array<Point, 4>; // CCW from the local south-west corner
using Segment = std::array<Point, 2>;
enum class Scale {
  Village,
  Town,
  SmallCity,
  MediumCity,
  LargeCity,
  Metropolis
};
struct Band {
  double minimum, maximum; // km² of gross urban fabric
};
Band band(Scale);
struct Study {
  std::string_view key;
  unsigned region;
  Identity identity;
  Id worldPopulation;
  Options options;
  Id catchment{}; // Optional measured population, see docs/METRO_REFERENCES.md
  Id seed{74821};
  // Census statistic for comparison only, not a fraction of land or FAR.
  std::optional<double> referenceUrbanPercent{};
  GlobalConfig config() const;
};
// The 2024 sown area shares distribute the citywide planning retention
// amount. Fruit and tea use end-of-year holdings, never annual sowings.
// The statistical definitions and published tables are linked in
// docs/METRO_REFERENCES.md. Each district is an independent study.
constexpr RuralReference zhuhaiHoldings(unsigned sownMu, unsigned riceMu,
                                        unsigned fruitMu, unsigned teaMu) {
  return {RuralBasis::ProtectionAndOrchards,
          2024,
          59.06 * sownMu / 230644.,
          (fruitMu + teaMu) / 1500.,
          0.,
          sownMu ? double(riceMu) / sownMu : 0.,
          fruitMu + teaMu ? double(teaMu) / (fruitMu + teaMu) : 0.};
}
inline constexpr std::array studies{
    Study{
        "guangzhou",
        142,
        Identity::Guangzhou,
        300000000,
        {.target = 1431.83,
         .development = 2135.,
         .jurisdiction = 7434.4,
         .rural = {RuralBasis::Survey, 2025, 520.196586, 1001.625366,
                   2594.655469, 322.291131 / 520.196586, .54289 / 1001.625366}},
        19101000,
        74821,
        87.56},
    Study{"river", 1394, Identity::Delta, 300000000, {}},
    Study{"coast", 1515, Identity::Xiangzhou, 4000000000, {}},
    Study{"mountain", 367, Identity::Guilin, 1500000000, {}},
    Study{"satellites", 1378, Identity::Shenzhen, 300000000, {}},
    Study{"farms", 1364, Identity::Guangdong, 300000000, {}},
    Study{"xiangzhou",
          1393,
          Identity::Xiangzhou,
          300000000,
          {.jurisdiction = 539.76, .rural = zhuhaiHoldings(5561, 340, 4098, 0)},
          1443500,
          99278,
          99.93},
    Study{"zhuhai",
          1393,
          Identity::Zhuhai,
          300000000,
          {.development = 525.16,
           .jurisdiction = 1725.07,
           .rural = zhuhaiHoldings(230644, 93111, 71789, 206)},
          2543100,
          99278,
          90.96},
    Study{"jinwan",
          373,
          Identity::Zhuhai,
          300000000,
          {.jurisdiction = 570.99,
           .rural = zhuhaiHoldings(101553, 17902, 36350, 206)},
          468000,
          74821,
          96.20},
    Study{"doumen",
          1380,
          Identity::Zhuhai,
          300000000,
          {.jurisdiction = 614.32,
           .rural = zhuhaiHoldings(123530, 74869, 31341, 0)},
          631600,
          74821,
          66.59},
    Study{"shenzhen",
          388,
          Identity::Shenzhen,
          300000000,
          {.target = 987.31,
           .development = 1130.74,
           .jurisdiction = 1997.47,
           .rural = {RuralBasis::Survey, 2019, 28.4474, 113.4551, 643.2361,
                     .4923 / 28.4474, .1733 / 113.4551}},
          18248500,
          152350,
          99.79},
    Study{"guilin",
          367,
          Identity::Guilin,
          300000000,
          {128.81, 0., 2767.},
          1444600,
          208807},
    Study{"liuzhou",
          1410,
          Identity::Liuzhou,
          300000000,
          {261.88, 0., 3555.16},
          2355500},
    Study{"nanning",
          161,
          Identity::Nanning,
          300000000,
          {464.87, 0., 9947.},
          6808900}};
const Study &study(std::string_view);

enum class GroundType { Land, Ocean, River, Wetland, Mountain, Preserve };
enum class RuralUse { None, Cropland, Garden, Woodland };
enum class Pattern {
  Outside,
  Natural,
  Farmland,
  Urban,
  Satellite,
  Village,
  Farm,
  IndustrialPark,
  LogisticsHub
};
enum class Function {
  Core,
  Historic,
  HighDensity,
  MediumDensity,
  LowDensity,
  Commercial,
  Industry,
  Logistics,
  Education,
  Health,
  Government,
  Waterfront,
  Ecology,
  Transit,
  Satellite,
  Village,
  Agriculture
};
enum class StreetClass {
  MetropolitanExpressway,
  UrbanExpressway,
  Primary,
  Secondary,
  Collector,
  Local,
  Residential,
  Ramp
};
enum class Space {
  None,
  CentralPark,
  DistrictPark,
  CommunityPark,
  NeighborhoodGreen,
  WaterfrontPark,
  GreenCorridor,
  Plaza,
  Sports
};
enum class Sector {
  Commercial,
  Industrial,
  PublicService,
  Transport,
  Agriculture,
  Count
};
std::string_view name(Scale);
std::string_view name(GroundType);
std::string_view name(Pattern);
std::string_view name(Function);
std::string_view name(StreetClass);
std::string_view name(Space);
std::string_view name(Sector);

struct Capacity {
  Id residents{};
  std::array<Id, unsigned(Sector::Count)> jobs{};
  Id employment() const;
  Capacity &operator+=(const Capacity &);
};
struct Totals {
  Capacity capacity, assigned;
  Id buildings{};
  double footprint{}, floors{}, publicSpace{}; // m²
  unsigned services{};
  Totals &operator+=(const Totals &);
};

struct Fabric {
  Architecture architecture;
  double core{}, historic{}, retail{}, high{}, low{}, fringe{}, skyline{};
  double waterfront{}, civic{}, hub{}, freight{};
  double heightFactor{1.}; // adjustment after fitting the actual street lots
};
struct Neighborhood {
  Id id{};
  Quad corners{};
  std::array<double, 4> heights{};
  Point center{};
  double elevation{}, area{}, slope{}, soil{},
      incision{};             // m, m², tangent, [0,1]
  float position{}, relief{}; // valley to ridge [-1,1], local roughness [0,1]
  float vegetation{};         // potential vegetation at this survey station
  GroundType terrain{};
  Pattern pattern{};
  RuralUse rural{};
  float canopy{}; // closure from the surrounding forest stand, [0,1]
  unsigned char preferredPairs{}; // four strip pairs per crop holding
  bool development{}, waterfront{}, frozenSoil{};
  unsigned district{none}, node{none}, fabric{none};
  double density{}, access{}, transit{};
  unsigned firstBlock{}, blockCount{};
  unsigned farmService{none}; // nearest gateway by traversable farm paths
  unsigned farmParent{none};  // next land cell toward that gateway
  bool throughRoad{};         // reserve wider strips along regional approaches
  Totals totals;
  bool built() const { return pattern >= Pattern::Urban; }
  bool urban() const { return pattern == Pattern::Urban; }
};
struct Center {
  Id id{};
  Function role{};
  unsigned cell{}, district{};
  double influence{}; // m
  bool secondary{};   // functional subcenter in the main city
};
struct District {
  Id id{};
  Function role{};
  unsigned center{}; // index in Plan::centers
  std::vector<unsigned> cells;
  std::vector<Segment> boundary; // exterior and holes, no internal shared edges
  double area{}, density{};
  unsigned streets{};
  Totals totals;
};
struct Link {
  // Connected pairs of built cells or surveyed route to an outlying settlement.
  // Ordinary adjacent cells share an entire side. River crossings may span
  // more.
  unsigned a{}, b{};
  Crossing crossing{};
  // For a bridge: surveyed deck between the two facing bank side midpoints.
  std::vector<glm::dvec3> deck{};
};
struct Node {
  Id id{};
  Point point{};
  double elevation{};
  unsigned cell{}; // unique owner even for a shared border
  bool elevated{};
};
struct Street {
  Id id{};
  unsigned a{}, b{}, cell{}; // node indices and unique owner
  StreetClass kind{};
  Crossing crossing{};
  double width{}; // total right of way, m
  bool transit{}, railReserve{}, freight{}, farmTrack{};
};
struct FarmLeg {
  // One step from a working field or intermediate junction to farmParent.
  // The four actual surface quarters can include pre-existing urban roads.
  unsigned cell{};
  std::array<unsigned, 4> streets{};
};
// Statistics of the built row along a single street, without parcel assets.
// Width is the sum of occupied widths, omitting gates and side setbacks.
struct StreetRow {
  float meanHeight{}, peakHeight{}, footprint{}, width{}, setback{};
  glm::vec3 facade{};
};
struct Block {
  Id id{};
  unsigned cell{};
  std::array<unsigned, 4> nodes{};    // CCW planar street corners
  std::array<unsigned, 4> frontage{}; // a surface street on each side
  std::array<unsigned, 4> otherFrontage{none, none, none, none};
  std::array<float, 4> halfWidth{}; // maximum half right of way on each side
  double area{};                    // spherical m² out to the road centerlines
  Zone use{};
  Space space{};
  double density{}, meanHeight{}, coverage{};
  unsigned buildings{};
  unsigned
      axis{}; // first street frontage, second row faces the opposite street
  std::array<unsigned, 2> lots{};
  std::array<StreetRow, 2> rows{};
};
struct Times {
  double survey{}, growth{}, districts{}, roads{}, parcels{}, buildings{},
      analysis{}; // ms
  double total() const;
};
struct Gradient {
  unsigned contacts{};
  double mean{}, p95{}, maximum{};
};
struct Continuity {
  // Area is computed from the union of occupied street blocks and deliberately
  // programmed public spaces. Natural gaps and rural links do not add acreage.
  double built{}, main{}, largestDry{}, development{}, jurisdiction{},
      protectedArea{}, water{}, farmland{}, publicSpace{}; // m²
  unsigned dryComponents{}, mainComponents{}, roadComponents{},
      unreachableCenters{}, disconnectedBlocks{}, crossTileEdges{},
      planetTiles{}, crossRegionEdges{}, bridges{}, ramps{};
  double nearestCenter{}, farthestCenter{}, coreDensity{}, fringeDensity{},
      roadLength{}, adjacentShare{};
  unsigned incompleteFrontages{};
  unsigned unreachableFields{};
  double farmTrackLength{};                // m
  double cropland{}, garden{}, woodland{}; // m² of gross land use
  Gradient farmHaul; // m by the allocated path to each market
  Gradient adjacentDensity, districtDensity, withinDensity;
  // Each pair straddles one shared street. Exclude parks with no buildings
  // from height and floor-area contrasts, but retain them in density.
  Gradient withinHeight, districtHeight, coreHeight, withinFar, districtFar;
  std::vector<double> componentAreas; // m², descending
};
struct CropArea {
  unsigned plots{};
  double area{}, irrigation{}; // net planted m² and requested litres/day
};
struct Plan {
  Id id{}, revision{}, source{}, profile{};
  unsigned generator{version};
  planet::Definition world;
  Place place;
  Policy policy;
  RegionProfile region;
  Agronomy agriculture;
  Scale scale{};
  double housingScale{1.}, workplaceScale{1.};
  double infill{}; // [0,1] on residential sites where floor caps bind
  std::array<CropArea, unsigned(Crop::Count)> crops{};
  double farmBudget{};    // m² reserved by regional land planning
  double initialTarget{}; // km² before detailed topographic constraints
  Options budget;         // resolved targets, km²
  planet::Tangent frame{};
  double pitch{};              // nominal neighborhood side length in metres
  unsigned side{}, core{none}; // odd dense raster side, core cell index
  // Independent rural places already carry a separate population account.
  // Keep their surveyed sites free of new construction and crop allocations.
  std::vector<Place> reserves;
  std::vector<Neighborhood> cells; // row major, y north
  std::vector<Segment> boundary, developmentBoundary;
  std::vector<Fabric> fabric;  // soft local style, indexed only for built cells
  std::vector<Center> centers; // core first
  std::vector<District> districts;
  std::vector<Link> links;
  std::vector<Node> nodes;
  std::vector<Street> streets;
  std::vector<FarmLeg> farmLegs;
  std::vector<Block> blocks; // contiguous slice per cell
  Totals totals;
  Continuity continuity;
  Times ms;
  glm::dvec3 up(Point p) const { return glm::normalize(frame.planet({p, 0.})); }
  double area(const Quad &) const; // spherical m²
  unsigned neighbor(unsigned cell,
                    unsigned sideIndex) const; // south,east,north,west
  unsigned nearest(Point) const;
  Quad outline(const Block &) const;
  std::span<const Block> blocksOf(unsigned cell) const;
};

// A metropolitan identity belongs to the regional place, never to a tile.
// Its revision includes the budget, demand, surveyed layout and local styles.
inline Id identity(Id place, Id profile) {
  return derive(derive(place, 951, version), 952, profile);
}
Plan plan(const GlobalPlan &, Id place, Options = {});
Plan plan(const Study &);
Continuity analyze(const Plan &);
} // namespace omg::city::metro

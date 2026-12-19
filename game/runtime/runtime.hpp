#pragma once

#include "engine/settlement/metro/options.hpp"
#include "engine/planet/macro_cli.hpp"
#include "engine/hillside/model/dit.hpp"
#include <cstdint>
#include <filesystem>
#include <string>
#include <optional>

namespace omg {
namespace env { enum class WeatherKind : std::uint8_t; }
struct RuntimeConfig {
    dit::Effort aiEffort{dit::Effort::High};
    bool hillsideHouse{}, housePlay{};
    bool highrise{}, highrisePlay{};
    bool shop{},shopPlay{};
    bool mixedUse{},mixedPlay{},mixedGuest{};
    std::string mixedView;
    unsigned shopFrontage{};
    std::string shopType{"cafe"},shopView;
    unsigned highriseFloors{5};
    std::string highriseMode{"apartment"}, highriseView;
    std::filesystem::path commercialWeights;
    std::string houseStyle{"urban_modern"}, houseView;
    std::filesystem::path houseWeights;
    std::string settlement;
    std::string walkableView;
    bool walkableAudit{}, xiangzhouPlay{}, characterCreator{};
    std::string xiangzhouView;
    std::filesystem::path characterAsset;
    std::string cityView;
    std::optional<std::uint64_t> building;
    std::filesystem::path homeState;
    std::filesystem::path captureAudio;
    unsigned cutaway{};
    double hour{15.75};
    bool hideHud{};
    city::metro::Options metroOptions;
    unsigned rings{1}, layers{};
    std::optional<std::uint64_t> center, population, district;
    std::optional<unsigned> regionLevel;
    std::filesystem::path cityChanges, cityPlan;
    bool industrialCity{}, industrialReplay{}, campusReplay{}, undergroundReplay{}, energyReplay{}, transitReplay{}, railReplay{}, aviationReplay{}, civilizationReplay{};
    unsigned cityQuality{2};
    bool surfacePlay{};
    std::string surfaceReplay;
    bool planet{}, planetPlay{}, tileDebug{}, environment{}, terrainOnly{};
    planet::MacroRequest planetMacro;
    unsigned worldLayer{};
    bool stormToRainbow{};
    std::string weatherAudioDemo;
    unsigned weatherHours{30},weatherSpeed{1};
    std::optional<env::WeatherKind> weather; // Empty samples the planetary climate.
    std::optional<double> planetSolarHour;
    std::filesystem::path environmentLog;
    std::string site{"globe"}, route{"fixed"};
    std::uint64_t seed{74821};
    std::filesystem::path worldSave, worldState, tileLog, planetStats;
    int width{960}, height{640};
    bool headless{};
    unsigned frames{}, fps{}, objects{12}, lights{2};
    bool visibilityTest{}, materialTest{}, farOrigin{}, moveCamera{}, stressResources{};
    double timeScale{1.0};
    bool paused{}, orthographic{}, triangle{}, validation{}, checkWindow{}, shadows{true};
    std::filesystem::path capture, sequence, profile, graph;
};
void runRuntime(const RuntimeConfig &config);
} // namespace omg

#include "engine/logging/log.hpp"
#include "engine/rhi/device.hpp"
#include "game/runtime/runtime.hpp"
#include "game/runtime/planet_street_sites.hpp"
#include "game/gameplay/home_tour.hpp"
#include "engine/environment/paths.hpp"
#include "engine/environment/weather_state.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <set>
#include <stdexcept>
#include <string_view>

namespace {
template<class T>
bool parseNumber(std::string_view text, T &result) {
    const auto last = text.data() + text.size();
    auto [end, error] = std::from_chars(text.data(), last, result);
    return error == std::errc{} && end == last;
}

omg::RuntimeConfig parse(int argc, char **argv) {
    omg::RuntimeConfig config;
    bool explicitRings = false, explicitSeed = false;
    std::set<std::string_view> metroOverrides;
    std::set<std::string_view> sceneOptions;
    bool repeatedSceneOption = false, play = false;
    std::set<std::string_view> houseOptions, highriseOptions, shopOptions, mixedOptions;
    for (int i = 1; i < argc; ++i) {
        std::string_view arg(argv[i]);
        if (arg == "--settlement" || arg == "--city-view" || arg == "--route" ||
            arg == "--center" || arg == "--district" || arg == "--home-state" ||
            arg == "--play" || arg == "--cutaway" || arg == "--hour" || arg == "--building" ||
            arg == "--no-hud" || arg == "--capture-audio")
            repeatedSceneOption |= !sceneOptions.insert(arg).second;
        if(arg=="--study"){
            if(config.industrialCity || i+1==argc || std::string_view(argv[++i])!="industrial-city")
                throw std::invalid_argument("expected one --study industrial-city");
            config.industrialCity=true;
        } else if(arg=="--city-quality"){
            if(!sceneOptions.insert(arg).second || ++i==argc) throw std::invalid_argument("expected one --city-quality");
            auto level=std::string_view(argv[i]);
            if(level=="low")config.cityQuality=0;
            else if(level=="medium")config.cityQuality=1;
            else if(level=="high")config.cityQuality=2;
            else throw std::invalid_argument("expected low, medium or high");
        } else if (arg == "--industrial-replay" || arg == "--campus-replay" ||
                   arg == "--underground-replay" || arg == "--energy-replay" || arg == "--transit-replay" || arg == "--hsr-replay" || arg == "--aviation-replay" || arg == "--civilization-replay") {
            config.civilizationReplay = arg == "--civilization-replay";
            config.aviationReplay = arg == "--aviation-replay";
            config.railReplay = arg == "--hsr-replay";
            config.transitReplay = arg == "--transit-replay";
            config.energyReplay=arg=="--energy-replay";
            config.undergroundReplay=arg=="--underground-replay";
            config.campusReplay=arg=="--campus-replay";
            if(config.industrialReplay) throw std::invalid_argument("duplicate --industrial-replay");
            config.industrialReplay=true;
        } else if(arg=="--character-asset") {
            if(!sceneOptions.insert(arg).second || i+1==argc)
                throw std::invalid_argument("duplicate or missing --character-asset");
            config.characterAsset=argv[++i];
            if(config.characterAsset.extension()!=".glb")
                throw std::invalid_argument("--character-asset requires a .glb file");
        } else if(arg=="--character-creator" || arg=="--xiangzhou-view") {
            if(!sceneOptions.insert(arg).second) throw std::invalid_argument("duplicate Xiangzhou option");
            if(arg=="--character-creator") config.characterCreator=true;
            else if(i+1<argc) config.xiangzhouView=argv[++i];
            else throw std::invalid_argument("missing --xiangzhou-view");
        } else if(arg=="--planet-ai") {
            if (!sceneOptions.insert(arg).second || i+1>=argc)
                throw std::invalid_argument("duplicate or missing --planet-ai");
            config.planetMacro.enabled=omg::planet::parsePlanetAi(argv[++i]);
        } else if(arg=="--ai-effort") {
            if (!sceneOptions.insert(arg).second || i+1>=argc)
                throw std::invalid_argument("duplicate or missing --ai-effort");
            const std::string_view value(argv[++i]);
            const auto &names=omg::dit::effort_names;
            const auto selected=std::find(names.begin(),names.end(),value);
            if (selected==names.end())
                throw std::invalid_argument("--ai-effort requires low, medium, high, very_high or ultra");
            config.aiEffort=static_cast<omg::dit::Effort>(selected-names.begin());
            config.planetMacro.effort=static_cast<unsigned>(selected-names.begin())+1u;
        } else if(arg=="--walkable-view" || arg=="--walkable-audit") {
            if(!sceneOptions.insert(arg).second) throw std::invalid_argument("duplicate walkable option");
            if(arg=="--walkable-audit") config.walkableAudit=true;
            else if(i+1<argc) config.walkableView=argv[++i];
            else throw std::invalid_argument("missing --walkable-view");
        } else if(arg=="--mixed-use" || arg=="--mixed-view" || arg=="--mixed-guest") {
            if(!mixedOptions.insert(arg).second) throw std::invalid_argument("duplicate mixed-use option");
            if(arg=="--walkable-view" || arg=="--walkable-audit") {
            if(!sceneOptions.insert(arg).second) throw std::invalid_argument("duplicate walkable option");
            if(arg=="--walkable-audit") config.walkableAudit=true;
            else if(i+1<argc) config.walkableView=argv[++i];
            else throw std::invalid_argument("missing --walkable-view");
        } else if(arg=="--mixed-use") config.mixedUse=true;
            else if(arg=="--mixed-guest") config.mixedGuest=true;
            else {
                if(i+1>=argc) throw std::invalid_argument("missing mixed-use view");
                config.mixedView=argv[++i];
            }
        } else if (arg=="--shop" || arg=="--type" || arg=="--shop-view" || arg=="--frontage-side") {
            if(!shopOptions.insert(arg).second) throw std::invalid_argument("duplicate shop option");
            if(arg=="--shop") config.shop=true;
            else {
                if(i+1>=argc) throw std::invalid_argument("missing shop option value");
                const std::string_view v(argv[++i]);
                if(arg=="--type") {
                    if(v!="cafe" && v!="store") throw std::invalid_argument("--type requires cafe or store");
                    config.shopType=v;
                } else if(arg=="--shop-view") config.shopView=v;
                else if(v=="south") config.shopFrontage=0;
                else if(v=="east") config.shopFrontage=1;
                else if(v=="north") config.shopFrontage=2;
                else if(v=="west") config.shopFrontage=3;
                else throw std::invalid_argument("--frontage-side requires south/east/north/west");
            }
        } else if (arg == "--highrise" || arg == "--mode" || arg == "--floors" ||
            arg == "--highrise-view" || arg == "--commercial-weights") {
            if (!highriseOptions.insert(arg).second)
                throw std::invalid_argument("duplicate highrise option");
            if (arg == "--highrise") config.highrise = true;
            else if (i + 1 >= argc) throw std::invalid_argument("missing highrise option value");
            else {
                const std::string_view value(argv[++i]);
                if (arg == "--floors") {
                    if (!parseNumber(value, config.highriseFloors) ||
                        config.highriseFloors < 4 || config.highriseFloors > 6)
                        throw std::invalid_argument("--floors requires 4..6");
                } else if (arg == "--mode") {
                    if (value != "apartment" && value != "office")
                        throw std::invalid_argument("--mode requires apartment or office");
                    config.highriseMode = value;
                } else if (arg == "--highrise-view") config.highriseView = value;
                else {
                    if (value.empty()) throw std::invalid_argument("empty commercial weights path");
                    config.commercialWeights = value;
                }
            }
        } else if (arg == "--hillside-house" || arg == "--style" ||
            arg == "--house-view" || arg == "--house-weights") {
            if (!houseOptions.insert(arg).second)
                throw std::invalid_argument("duplicate hillside option");
            if (arg == "--hillside-house") config.hillsideHouse = true;
            else if (i + 1 >= argc) throw std::invalid_argument("missing hillside option value");
            else if (arg == "--style") config.houseStyle = argv[++i];
            else if (arg == "--house-view") config.houseView = argv[++i];
            else {
                config.houseWeights = argv[++i];
                if (config.houseWeights.empty()) throw std::invalid_argument("empty hillside weights path");
            }
        } else if (arg == "--settlement" && i+1<argc)
            config.settlement=argv[++i];
        else if (arg == "--play")
            play = true;
        else if (arg == "--no-hud")
            config.hideHud = true;
        else if (arg == "--capture-audio" && i + 1 < argc) {
            config.captureAudio = argv[++i];
            if (config.captureAudio.empty() || std::filesystem::exists(config.captureAudio))
                throw std::invalid_argument("audio capture requires a new WAV file");
        }
        else if (arg == "--home-state" && i + 1 < argc) {
            config.homeState = argv[++i];
            if (config.homeState.empty())
                throw std::invalid_argument("empty home slot path");
        } else if (arg == "--weather-transition") {
            if(config.stormToRainbow || i+1==argc || std::string_view(argv[++i])!="storm-to-rainbow")
                throw std::invalid_argument("expected one --weather-transition storm-to-rainbow");
            config.stormToRainbow=true;
        } else if (arg == "--weather-audio-demo") {
            if(!config.weatherAudioDemo.empty() || i+1==argc)
                throw std::invalid_argument("duplicate or missing weather audio demo");
            config.weatherAudioDemo=argv[++i];
            if(config.weatherAudioDemo!="cafe" && config.weatherAudioDemo!="cockpit" && config.weatherAudioDemo!="gale")
                throw std::invalid_argument("--weather-audio-demo expects cafe, cockpit or gale");
        } else if (arg == "--weather") {
            if (!sceneOptions.insert(arg).second || i + 1 == argc)
                throw std::invalid_argument("duplicate or missing --weather");
            const std::string_view value(argv[++i]);
            if (value != "auto")
                config.weather = omg::env::parseWeatherKind(value);
        } else if (arg == "--hour" && i + 1 < argc) {
            std::string_view value(argv[++i]);
            if (!parseNumber(value, config.hour) || !(config.hour >= 0. && config.hour <= 24.))
                throw std::invalid_argument("--hour requires local solar time in [0, 24]");
        } else if (arg == "--cutaway" && i + 1 < argc) {
            std::string_view value(argv[++i]);
            if (!parseNumber(value, config.cutaway) || !config.cutaway)
                throw std::invalid_argument("--cutaway requires a one-based floor number");
        } else if ((arg == "--district" || arg == "--building") && i + 1 < argc) {
            std::string_view value(argv[++i]);
            auto &id = (arg == "--district" ? config.district : config.building).emplace();
            if (!parseNumber(value, id) || !id)
                throw std::invalid_argument(std::string(arg) + " requires a positive uint64 ID");
        }
        else if(arg=="--city-view" && i+1<argc){
            config.cityView=argv[++i];
            if(config.cityView!="street" && config.cityView!="junction" && config.cityView!="skyline" && config.cityView!="bridge" && config.cityView!="walk")
                throw std::invalid_argument("invalid city view");
        }
        else if(arg=="--city-plan" && i+1<argc)
            config.cityPlan=argv[++i];
        else if(arg=="--city-edits" && i+1<argc)
            config.cityChanges=argv[++i];
        else if((arg=="--rings"||arg=="--layers") && i+1<argc){
            std::string_view value(argv[++i]);
            explicitRings |= arg=="--rings";
            auto &n=arg=="--rings"?config.rings:config.layers;
            if (!parseNumber(value, n)||(arg=="--rings"?(!n||n>4):n>4095))
                throw std::invalid_argument("invalid settlement size or layer mask");
        }
        else if ((arg == "--target" || arg == "--development" || arg == "--jurisdiction" ||
                  arg == "--extra-centers") && i + 1 < argc) {
            if (!metroOverrides.insert(arg).second)
                throw std::invalid_argument("duplicate metropolitan option");
            auto &o = config.metroOptions;
            std::string_view value(argv[++i]);
            if (arg == "--extra-centers") {
                if (!parseNumber(value, o.extraCenters) || o.extraCenters > 32)
                    throw std::invalid_argument("expected 0..32 extra centers");
            } else {
                auto &area = arg == "--target" ? o.target :
                             arg == "--development" ? o.development : o.jurisdiction;
                if (!parseNumber(value, area) || !std::isfinite(area) || area <= 0.)
                    throw std::invalid_argument("expected a positive metropolitan area in km2");
            }
        }
        else if ((arg == "--center" || arg == "--population" || arg == "--region-level") && i+1<argc) {
            std::string_view value(argv[++i]);
            std::uint64_t n{};
            if (!parseNumber(value, n) || (arg=="--region-level" && (!n||n>6)))
                throw std::invalid_argument("invalid global settlement option");
            if (arg=="--center") config.center=n;
            else if (arg=="--population") config.population=n;
            else config.regionLevel=unsigned(n);
        }
        else if (arg=="--world-layer" && i+1<argc) {
            std::string_view s(argv[++i]);
            if (!parseNumber(s, config.worldLayer) || config.worldLayer > 7)
                throw std::invalid_argument("world layer requires 0..7");
        } else if(arg=="--terrain-only")
            config.terrainOnly=true;
        else if (arg == "--planet-play")
            config.planet = config.surfacePlay = true;
        else if (arg == "--surface-replay" && i + 1 < argc) {
            if (!config.surfaceReplay.empty()) throw std::invalid_argument("duplicate --surface-replay");
            config.surfaceReplay = argv[++i];
            static const std::set<std::string> cases{"hill", "wade", "swim", "jump", "crouch",
                                                     "before", "push", "arm", "mantle", "dive",
                                                     "walk", "walk_slow", "jog", "sprint"};
            if (!cases.contains(config.surfaceReplay)) throw std::invalid_argument("unknown --surface-replay");
        }
        else if (arg == "--planet")
            config.planet = true;
        else if ((arg == "--environment" || arg == "--weather-speed") && i+1<argc) {
            config.planet=config.environment=true;
            std::string_view s(argv[++i]);
            auto &n=arg=="--environment"?config.weatherHours:config.weatherSpeed;
            if (!parseNumber(s, n)||n>(arg=="--environment"?100000u:48u))
                throw std::invalid_argument("invalid environment time or speed");
        } else if(arg=="--environment-log" && i+1<argc) {
            config.planet=config.environment=true;
            config.environmentLog=argv[++i];
        }
        else if (arg == "--tile-debug")
            config.tileDebug = true;
        else if (arg == "--site" && i + 1 < argc)
            config.site = argv[++i];
        else if (arg == "--route" && i + 1 < argc)
            config.route = argv[++i];
        else if (arg == "--world-save" && i + 1 < argc) {
            if (!config.worldSave.empty() || !argv[i+1][0])
                throw std::invalid_argument("duplicate or empty --world-save");
            config.worldSave = argv[++i];
        } else if (arg == "--world-state" && i + 1 < argc) {
            config.worldState = argv[++i];
            if (config.worldState.empty()) throw std::invalid_argument("empty world checkpoint");
        }
        else if (arg == "--tile-log" && i + 1 < argc)
            config.tileLog = argv[++i];
        else if (arg == "--planet-stats" && i + 1 < argc)
            config.planetStats = argv[++i];
        else if (arg == "--seed" && i + 1 < argc) {
            explicitSeed = true;
            std::string_view value(argv[++i]);
            if (!parseNumber(value, config.seed))
                throw std::invalid_argument("invalid seed");
        } else if (arg == "--triangle")
            config.triangle = true;
        else if (arg == "--visibility-test")
            config.visibilityTest = true;
        else if (arg == "--graph" && i + 1 < argc)
            config.graph = argv[++i];
        else if (arg == "--material-test")
            config.materialTest = true;
        else if (arg == "--far-origin")
            config.farOrigin = true;
        else if (arg == "--move-camera")
            config.moveCamera = true;
        else if (arg == "--stress-resources")
            config.stressResources = true;
        else if ((arg == "--objects" || arg == "--lights") && i + 1 < argc) {
            std::string_view value(argv[++i]);
            auto &count = arg == "--objects" ? config.objects : config.lights;
            if (!parseNumber(value, count) ||
                (arg == "--objects" ? !count || count > 100000 : count > 16))
                throw std::invalid_argument("expected 1..100000 objects or 0..16 local lights");
        } else if (arg == "--orthographic")
            config.orthographic = true;
        else if (arg == "--paused")
            config.paused = true;
        else if (arg == "--time-scale" && i + 1 < argc) {
            std::string_view value(argv[++i]);
            if (!parseNumber(value, config.timeScale))
                throw std::invalid_argument("invalid time scale");
        } else if (arg == "--validation")
            config.validation = true;
        else if (arg == "--no-shadows")
            config.shadows = false;
        else if (arg == "--window-check")
            config.checkWindow = true;
        else if (arg == "--profile" && i + 1 < argc)
            config.profile = argv[++i];
        else if (arg == "--headless" || arg == "--hidden")
            config.headless = true;
        else if (arg == "--size" && i + 1 < argc) {
            std::string_view s(argv[++i]);
            auto end = s.data() + s.size();
            auto [next, ec] = std::from_chars(s.data(), end, config.width);
            if (ec != std::errc{} || next == end || *next != 'x')
                throw std::invalid_argument("expected window size WIDTHxHEIGHT");
            auto [pos, error] = std::from_chars(next + 1, end, config.height);
            if (error != std::errc{} || pos != end || config.width <= 0 || config.height <= 0)
                throw std::invalid_argument("invalid window dimensions");
        }
        else if (arg == "--capture-sequence" && i + 1 < argc)
            config.sequence=argv[++i];
        else if (arg == "--capture" && i + 1 < argc)
            config.capture = argv[++i];
        else if ((arg == "--frames" || arg == "--fps") && i + 1 < argc) {
            std::string_view value(argv[++i]);
            auto &limit = arg == "--frames" ? config.frames : config.fps;
            if (!parseNumber(value, limit) || !limit)
                throw std::invalid_argument(std::string(arg) + " requires a positive integer");
        } else
            throw std::invalid_argument("Unknown or incomplete option: " + std::string(arg));
    }
    if(config.settlement=="study-industrial-city"){
        if(config.planet || config.industrialCity)
            throw std::invalid_argument("choose a single industrial entry");
        config.settlement.clear();
        config.industrialCity=config.planet=play=true;
    }
    if(config.industrialCity){
        if (config.planetMacro.enabled.value_or(false))
            throw std::invalid_argument("industrial-city uses a fixed survey and cannot enable --planet-ai");
        if(!config.planet || !play || explicitSeed || config.center || config.population || config.regionLevel ||
           !config.cityPlan.empty() || !config.worldState.empty() || !config.homeState.empty() ||
           config.characterCreator || !config.xiangzhouView.empty() || !config.characterAsset.empty() ||
           config.weather || config.stormToRainbow || !config.captureAudio.empty() || !config.planetStats.empty() ||
           !config.tileLog.empty() || config.route!="fixed" || config.worldLayer || config.tileDebug ||
           config.environment || config.paused || sceneOptions.contains("--hour"))
            throw std::invalid_argument("industrial-city requires --planet --play with fixed survey and world slot options");
        if(config.industrialReplay && (!config.headless || config.worldSave.empty() || config.frames!=8 ||
            std::filesystem::exists(config.worldSave) || std::filesystem::exists(config.worldSave.string()+".prev")))
            throw std::invalid_argument("--industrial-replay requires --headless --frames 8 and a fresh --world-save");
    }else if(config.industrialReplay) throw std::invalid_argument("industrial replay requires industrial-city");
    if (config.hillsideHouse) {
        if (!config.settlement.empty() || !config.cityView.empty() || config.planet ||
            config.triangle || config.checkWindow || config.moveCamera || config.orthographic ||
            config.route != "fixed" || repeatedSceneOption)
            throw std::invalid_argument("conflicting hillside scene options");
        if (config.houseStyle != "urban_modern" && config.houseStyle != "rural_cabin" &&
            config.houseStyle != "coastal_villa")
            throw std::invalid_argument("unknown hillside style");
        static const std::set<std::string> views{
            "exterior","entry","living","flex","stairs","upstairs","terrace","return","layout-compare"};
        if (houseOptions.contains("--house-view") &&
            (!config.headless || !views.contains(config.houseView)))
            throw std::invalid_argument("--house-view requires a named headless hillside view");
        if (config.houseView=="layout-compare" && config.seed!=4)
            throw std::invalid_argument("layout-compare uses the fixed seed 4 fixture");
        config.housePlay = play;
        if (config.headless && !config.frames && !config.capture.empty())
            config.frames = 1;
    } else if (!houseOptions.empty()) {
        throw std::invalid_argument("style, house-view and house-weights require --hillside-house");
    }
    if (config.highrise) {
        if (config.hillsideHouse || !config.settlement.empty() || !config.cityView.empty() ||
            config.planet || config.triangle || config.checkWindow || config.moveCamera ||
            config.orthographic || config.route != "fixed" || repeatedSceneOption ||
            config.materialTest || config.visibilityTest || config.farOrigin || config.stressResources)
            throw std::invalid_argument("conflicting highrise scene options");
        static const std::set<std::string> views{
            "exterior","entry","lobby","frontage","stairs","corridor","apartment","office","meeting","pantry","elevator"};
        if (highriseOptions.contains("--highrise-view") &&
            (!config.headless || !views.contains(config.highriseView) ||
             (config.highriseView == "apartment" && config.highriseMode != "apartment") ||
             ((config.highriseView == "office" || config.highriseView == "meeting" || config.highriseView == "pantry") &&
              config.highriseMode != "office")))
            throw std::invalid_argument("--highrise-view requires a compatible named headless view");
        config.highrisePlay = play;
        if (config.headless && !config.frames && !config.capture.empty()) config.frames = 1;
    } else if (!config.mixedUse && !highriseOptions.empty() &&
               !(config.shop && highriseOptions.size()==1 && highriseOptions.contains("--commercial-weights"))) {
        // Keep the established diagnostic used by highrise compatibility tests.
        throw std::invalid_argument("mode, floors, highrise-view and commercial-weights require --highrise");
    }
    if(config.shop) {
        if (config.highrise || config.hillsideHouse || !config.settlement.empty() || !config.cityView.empty() ||
            config.planet || config.triangle || config.checkWindow || config.moveCamera ||
            config.orthographic || config.route!="fixed" || repeatedSceneOption || config.materialTest ||
            config.visibilityTest || config.farOrigin || config.stressResources)
            throw std::invalid_argument("conflicting shop scene options");
        if(shopOptions.contains("--shop-view") && (!config.headless ||
           (config.shopView!="exterior" && config.shopView!="interior")))
            throw std::invalid_argument("--shop-view requires named headless exterior or interior");
        config.shopPlay=play;
        if(config.headless && !config.frames && !config.capture.empty()) config.frames=1;
    } else if(!shopOptions.empty()) throw std::invalid_argument("type, frontage-side and shop-view require --shop");
    if(config.mixedUse) {
        if(config.highrise || config.shop || config.hillsideHouse || !config.settlement.empty() ||
           !config.cityView.empty() || config.planet || config.triangle || config.checkWindow ||
           config.moveCamera || config.orthographic || config.route!="fixed" || repeatedSceneOption ||
           config.materialTest || config.visibilityTest || config.farOrigin || config.stressResources ||
           highriseOptions.contains("--mode") || highriseOptions.contains("--highrise-view") ||
           highriseOptions.contains("--commercial-weights"))
            throw std::invalid_argument("conflicting mixed-use scene options");
        if(config.highriseFloors!=5) throw std::invalid_argument("mixed-use requires exactly 5 floors");
        static const std::set<std::string> views{"exterior","street","apartment2","apartment3","cafe","store","elevator"};
        if(mixedOptions.contains("--mixed-view") && (!config.headless || !views.contains(config.mixedView)))
            throw std::invalid_argument("--mixed-view requires a named headless mixed-use view");
        if(config.mixedGuest && !play) throw std::invalid_argument("--mixed-guest requires --play");
        config.mixedPlay=play;
        if(config.headless && !config.frames && !config.capture.empty()) config.frames=1;
    } else if(!mixedOptions.empty()) throw std::invalid_argument("--mixed-view requires --mixed-use");
    config.planetPlay=config.planet && play;
    if (omg::settlement::walkable::portalSite(config.site) || omg::settlement::walkable::planetStreetSite(config.site) || omg::settlement::walkable::planetHomeSite(config.site)) {
        if (!config.surfacePlay || !config.headless || !config.frames || !config.xiangzhouView.empty() ||
            !config.worldSave.empty() || !config.worldState.empty())
            throw std::invalid_argument("district site requires --planet-play --headless --frames N without a save or alternate camera");
        config.planetPlay=true;
    }
    if (config.surfacePlay && (play || config.route != "fixed" || config.center || config.characterCreator ||
        config.industrialCity || !config.settlement.empty() || config.triangle || config.moveCamera ||
        config.orthographic || config.checkWindow))
        throw std::invalid_argument("--planet-play requires a fixed planet surface session");
    if (!config.surfaceReplay.empty() && (!config.surfacePlay || !config.headless || !config.frames ||
        config.paused || config.timeScale != 1. || !config.worldState.empty() || !config.worldSave.empty() ||
        config.site != "globe" || explicitSeed || config.planetMacro.enabled.value_or(false)))
        throw std::invalid_argument("--surface-replay requires --planet-play --headless --frames N and the default planet");
    const bool weatherDrive=config.xiangzhouView=="cockpit-rain" || config.xiangzhouView=="wheel-spray";
    const bool drying=config.xiangzhouView=="transition-drying";
    if(weatherDrive && !config.stormToRainbow && !sceneOptions.contains("--weather")) config.weather=omg::env::WeatherKind::rainstorm;
    if(drying) config.stormToRainbow=true;
    if(config.stormToRainbow && (!config.planet || config.weather))
        throw std::invalid_argument("weather transition requires --planet without a static preset");
    if(!config.weatherAudioDemo.empty() && (!config.planetPlay || config.captureAudio.empty()))
        throw std::invalid_argument("weather demo requires --planet --play --capture-audio");
    if (sceneOptions.contains("--weather") && !config.planet)
        throw std::invalid_argument("--weather requires --planet");
    if (config.planet && sceneOptions.contains("--hour")) {
        if (repeatedSceneOption)
            throw std::invalid_argument("duplicate planetary scene option");
        config.planetSolarHour = config.hour == 24. ? 0. : config.hour;
    } else if (config.hour == 24.)
        throw std::invalid_argument("--hour requires local solar time in [0, 24) for walking");
    const bool handoff=config.route=="unified-handoff";
    if (!config.worldSave.empty()) {
        if (!config.planet || !config.worldState.empty() || !config.homeState.empty() ||
            !config.environmentLog.empty() || config.terrainOnly || config.center ||
            (config.route!="fixed" && !handoff))
            throw std::invalid_argument("--world-save requires --planet and conflicts with legacy checkpoints, center and benchmark routes");
        config.environment = true;
    }
    if(handoff && (!config.planetPlay || !config.headless || config.characterCreator ||
                   (!config.xiangzhouView.empty() && config.xiangzhouView!="street") ||
                   !config.worldState.empty() || (config.frames && config.frames<3)))
        throw std::invalid_argument("unified-handoff requires --planet --play --headless and at least three frames without a checkpoint or alternate view");
    if(config.planetPlay) {
        if(config.terrainOnly || !config.settlement.empty() || !config.cityView.empty() ||
           config.triangle || config.orthographic || config.moveCamera || config.checkWindow ||
           repeatedSceneOption || explicitRings || (config.route!="fixed" && !handoff))
            throw std::invalid_argument("conflicting planet play options");
        config.environment=true;
        if(handoff && !config.frames) config.frames=3;
    }
    if(config.characterCreator && !config.planet && config.settlement.empty()) config.settlement="study-xiangzhou";
    // Existing survey-house tours or address-specific runs still use
    // Neighborhood. Plain --play selects the new district when no older
    // walking program was requested.
    const bool surveyHouse=omg::city::home::Tour::supports(config.route) || config.building ||
                           config.cutaway || !config.captureAudio.empty() || sceneOptions.contains("--hour");
    config.xiangzhouPlay=config.settlement=="study-xiangzhou" &&
        (config.characterCreator || (play && !surveyHouse));
    const bool districtPlay=config.xiangzhouPlay || config.planetPlay;
    if(!config.characterAsset.empty() && !districtPlay)
        throw std::invalid_argument("--character-asset requires Xiangzhou play or creator");
    if(config.characterCreator && !districtPlay)
        throw std::invalid_argument("--character-creator requires --settlement study-xiangzhou or no settlement");
    if(districtPlay) {
        const std::set<std::string> views{"creator","front","three-quarter","female","beard","skin-macro","bust","full","street","drive","quest","aerial","audit"};
        if((config.characterCreator && (weatherDrive || drying || config.xiangzhouView=="sky" || config.xiangzhouView=="rainbow" || config.xiangzhouView=="weather")) ||
           (sceneOptions.contains("--xiangzhou-view") &&
           (!config.headless || (!views.contains(config.xiangzhouView) &&
              !(config.planetPlay && (weatherDrive || drying ||
                 (config.xiangzhouView=="sun-portrait" && !config.characterCreator && config.worldSave.empty()) ||
                 config.xiangzhouView=="roam" || config.xiangzhouView=="vehicle" ||
                 config.xiangzhouView=="vehicle-side" || config.xiangzhouView=="trail" ||
                 config.xiangzhouView=="trail-side" || config.xiangzhouView=="intersection" ||
                 config.xiangzhouView=="facades" || config.xiangzhouView=="street-fixtures" ||
                 config.xiangzhouView=="sky" || config.xiangzhouView=="rainbow" || config.xiangzhouView=="weather" ||
                 config.xiangzhouView=="survey-home"))))) || config.building || config.cutaway ||
           (config.xiangzhouPlay && (config.route!="fixed" || !config.cityPlan.empty() ||
                                     config.planet || !config.worldState.empty())) ||
           !config.cityChanges.empty() || config.triangle || config.moveCamera || config.orthographic || config.checkWindow ||
           (!config.planetPlay && !config.captureAudio.empty()) || config.district || config.layers ||
           !config.cityView.empty())
            throw std::invalid_argument("conflicting Xiangzhou play options; named views require --headless");
        play=true;
        if(config.headless && !config.frames && !config.capture.empty()) config.frames=1;
    } else if(sceneOptions.contains("--xiangzhou-view"))
        throw std::invalid_argument("--xiangzhou-view requires --settlement study-xiangzhou --play");
    if (play && !config.planetPlay && !config.hillsideHouse && !config.highrise && !config.shop && !config.mixedUse) {
        if (!config.cityView.empty() && config.cityView != "walk")
            throw std::invalid_argument("--play selects its own camera");
        config.cityView = "walk";
        if (config.settlement.empty()) config.settlement = "plain";
    }
    if (config.settlement == "walkable") {
        if (config.planet || config.triangle || config.moveCamera || config.orthographic ||
            config.checkWindow || config.building || config.cutaway || config.district || config.layers ||
            explicitRings || repeatedSceneOption || !config.cityPlan.empty() || !config.cityChanges.empty() ||
            !config.homeState.empty() || !config.captureAudio.empty() || config.route!="fixed" ||
            (!config.cityView.empty() && config.cityView!="walk"))
            throw std::invalid_argument("conflicting walkable district options");
        if (!config.walkableView.empty() &&
            (!config.headless || (config.walkableView!="overview" && config.walkableView!="street" &&
             config.walkableView!="tour" && config.walkableView!="corner")))
            throw std::invalid_argument("--walkable-view requires --headless and overview, street, tour or corner");
        if (config.walkableAudit && !config.headless)
            throw std::invalid_argument("--walkable-audit requires --headless");
        if (config.walkableView == "tour" && (!play || config.sequence.empty() || config.frames!=2))
            throw std::invalid_argument("walkable tour requires --play --headless --frames 2 --capture-sequence <new-dir>");
        if (config.headless && !config.frames && (!config.capture.empty() || config.walkableAudit))
            config.frames=1;
    } else if (!config.walkableView.empty() || config.walkableAudit) {
        throw std::invalid_argument("walkable options require --settlement walkable");
    }
    const bool walk = config.cityView == "walk";
    const bool homeTour = omg::city::home::Tour::supports(config.route);
    if (!config.captureAudio.empty()) {
        if(!config.headless || (!(walk && homeTour) && !config.planetPlay))
            throw std::invalid_argument("audio capture requires a headless walking itinerary or planet play");
        if(config.planetPlay) {
            if(config.characterCreator || config.xiangzhouView=="creator" || config.xiangzhouView=="front" ||
               config.xiangzhouView=="three-quarter" || config.xiangzhouView=="female" ||
               config.xiangzhouView=="beard" || config.xiangzhouView=="skin-macro" ||
               config.xiangzhouView=="bust" || config.xiangzhouView=="full" || handoff)
                throw std::invalid_argument("weather audio requires a district listener");
            if(!config.frames) config.frames=1;
        }
    }
    if (walk) {
        if (!config.worldState.empty())
            throw std::invalid_argument("use --home-state for walking sessions");
        if (repeatedSceneOption || config.layers || config.district || config.settlement == "metro" ||
            config.settlement.starts_with("metro-") || (config.route != "fixed" && !homeTour))
            throw std::invalid_argument("walking requires a local settlement survey and unique options");
        if (homeTour && (!config.frames || config.cutaway || config.paused || config.timeScale != 1.))
            throw std::invalid_argument("walking tour requires --frames and controls its own timing and camera");
    } else if (config.building || config.cutaway || (!config.planetPlay && (!config.homeState.empty() || (config.hideHud && !config.surfacePlay))) ||
               (!config.planet && sceneOptions.contains("--hour")) || homeTour)
        throw std::invalid_argument("walking options require --play or --city-view walk");
    const bool global = config.settlement=="global" || config.settlement=="metro";
    const bool metroStudy = config.settlement.starts_with("metro-");
    if (!metroOverrides.empty() && config.settlement != "metro")
        throw std::invalid_argument("area and center-count overrides require --settlement metro");
    if (!config.cityPlan.empty() && ((!config.planet && !global) || explicitSeed || config.population || config.regionLevel))
        throw std::invalid_argument("use --city-plan with --planet, --settlement global or --settlement metro without global overrides");
    if (config.settlement.starts_with("study-") && (explicitRings || config.seed!=74821))
        throw std::invalid_argument("study regions select their own density and seed");
    if ((global || metroStudy) && explicitRings)
        throw std::invalid_argument("global settlement size is selected by population");
    const bool metroRoute = config.route == "metro" || config.route == "metro-descent" ||
                            config.route == "metro-fringe";
    if (config.district) {
        if (!metroStudy && config.settlement != "metro")
            throw std::invalid_argument("--district requires --settlement metro or metro-<study>");
        if (repeatedSceneOption)
            throw std::invalid_argument("duplicate scene option for --district");
        if (config.route != "fixed" || config.cityView == "bridge" || config.moveCamera)
            throw std::invalid_argument("--district conflicts with a route, bridge or moving camera");
    }
    if ((metroStudy || config.settlement=="metro") && config.route!="fixed" && !metroRoute)
        throw std::invalid_argument("unknown metropolitan route");
    if ((metroStudy || config.settlement=="metro") && repeatedSceneOption &&
        sceneOptions.contains("--route"))
        throw std::invalid_argument("duplicate metropolitan scene option");
    if (metroRoute || config.cityView == "bridge") {
        if (!metroStudy && config.settlement != "metro")
            throw std::invalid_argument("metropolitan camera requires --settlement metro or metro-<study>");
        if (metroRoute && (config.frames < 2 || !config.cityView.empty() ||
                                         config.orthographic || config.moveCamera))
            throw std::invalid_argument("metro route requires --frames >= 2 and selects its own camera");
    }
    if (config.route=="land-coast" && config.headless && !config.frames && !config.capture.empty())
        config.frames=1;
    if (config.headless && !config.frames && !config.checkWindow)
        throw std::invalid_argument("--headless requires --frames or --window-check");
    if (!config.sequence.empty()) {
        if (!config.frames || !config.capture.empty())
            throw std::invalid_argument("capture sequence requires a frame count and its own output directory");
        if (std::filesystem::exists(config.sequence))
            throw std::invalid_argument("capture sequence directory must be new");
    }
    if (metroStudy && explicitSeed)
        throw std::invalid_argument("fixed metropolitan studies select their own seed");
    if ((metroStudy || config.settlement=="metro") && config.layers)
        throw std::invalid_argument("local survey layers do not apply to a metropolitan view");
    if (!config.planet && !global && (config.center || config.population || config.regionLevel))
        throw std::invalid_argument("global options require --settlement global");
    if(!config.settlement.empty()){
        if(config.planet||config.triangle)throw std::invalid_argument("conflicting scene modes");
        if(!config.cityView.empty()&&(config.moveCamera||config.orthographic))
            throw std::invalid_argument("conflicting settlement cameras");
    }else if(!config.cityView.empty()||!config.cityChanges.empty()||config.layers||config.rings!=1)
        throw std::invalid_argument("settlement options require --settlement");
    // The unqualified global entry opens the whole planet. Explicit local
    // inspector options retain the existing fixed-survey CLI.
    if (config.settlement=="global" && !config.center && config.cityChanges.empty()
        && config.cityView.empty() && !config.layers && !config.moveCamera && !config.orthographic) {
        config.settlement.clear();
        config.planet=true;
    }
    if (!config.planet && config.settlement!="global") {
        if (config.planetMacro.enabled)
            throw std::invalid_argument("--planet-ai requires --planet or --settlement global");
        config.planetMacro.effort.reset(); // Building layout profiles retain their own switch.
    } else if (!config.planetMacro.enabled.has_value() &&
               (config.surfacePlay || config.planetPlay || !config.worldSave.empty() || !config.worldState.empty())) {
        // Effort already controlled local detail in these modes. Do not change
        // the world identity of an existing play session or checkpoint.
        config.planetMacro.effort.reset();
    }
    if (config.route=="land-coast" &&
        (!config.planet || config.terrainOnly || !config.headless || config.environment ||
         config.center || !config.worldState.empty() ||
         config.site!="globe" || config.paused || config.timeScale!=1.))
        throw std::invalid_argument("--route land-coast requires a headless planetary globe with civilization and no checkpoint");
    if ((config.terrainOnly || config.worldLayer) && !config.planet)
        throw std::invalid_argument("planet layers require a planetary scene");
    if (config.terrainOnly && (config.center || config.population || config.regionLevel ||
        config.worldLayer || !config.cityPlan.empty() || config.route=="settlements"))
        throw std::invalid_argument("conflicting civilization options");
    if (config.planet && config.center && (config.route!="fixed" || !config.worldState.empty()))
        throw std::invalid_argument("planetary center conflicts with route or checkpoint");
    std::vector<std::filesystem::path> paths{config.cityPlan, config.cityChanges,
                                            config.capture, config.graph, config.profile, config.captureAudio};
    if (config.planet || !config.sequence.empty()) {
        paths.insert(paths.end(), {config.environmentLog, config.planetStats, config.tileLog});
        if (!config.tileLog.empty())
            paths.emplace_back(config.tileLog.string() + ".events.csv");
        if (!config.worldState.empty()) {
            paths.emplace_back(config.worldState.string() + ".0");
            paths.emplace_back(config.worldState.string() + ".1");
        }
    }
    if (!config.worldSave.empty()) {
        paths.push_back(config.worldSave);
        paths.emplace_back(config.worldSave.string() + ".prev");
        paths.push_back(config.characterAsset);
    }
    if (!config.homeState.empty()) {
        paths.push_back(config.homeState);
        paths.emplace_back(config.homeState.string() + ".prev");
    }
    omg::env::distinctOutputs(paths, config.sequence);
    return config;
}

} // namespace
int main(int argc, char **argv) {
    try {
        omg::runRuntime(parse(argc, argv));
        if (omg::Device::validationErrors())
            throw std::runtime_error("Graphics validation reported errors");
        return 0;
    } catch (const std::exception &error) {
        omg::log(omg::LogLevel::error, error.what());
        return 1;
    }
}

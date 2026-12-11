#include "engine/logging/log.hpp"
#include "engine/rhi/device.hpp"
#include "game/runtime/runtime.hpp"
#include "engine/environment/paths.hpp"
#include <charconv>
#include <stdexcept>
#include <string_view>

namespace {
omg::RuntimeConfig parse(int argc, char **argv) {
    omg::RuntimeConfig config;
    for (int i = 1; i < argc; ++i) {
        std::string_view arg(argv[i]);
        if (arg == "--planet")
            config.planet = true;
        else if ((arg == "--environment" || arg == "--weather-speed") && i+1<argc) {
            config.planet=config.environment=true;
            std::string_view s(argv[++i]);
            auto &n=arg=="--environment"?config.weatherHours:config.weatherSpeed;
            auto [p,e]=std::from_chars(s.begin(),s.end(),n);
            if(e!=std::errc{}||p!=s.end()||n>(arg=="--environment"?100000u:48u))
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
        else if (arg == "--world-state" && i + 1 < argc)
            config.worldState = argv[++i];
        else if (arg == "--tile-log" && i + 1 < argc)
            config.tileLog = argv[++i];
        else if (arg == "--planet-stats" && i + 1 < argc)
            config.planetStats = argv[++i];
        else if (arg == "--seed" && i + 1 < argc) {
            std::string_view value(argv[++i]);
            auto [end, err] = std::from_chars(value.begin(), value.end(), config.seed);
            if (err != std::errc{} || end != value.end())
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
            auto [end, err] = std::from_chars(value.begin(), value.end(), count);
            if (err != std::errc{} || end != value.end() ||
                (arg == "--objects" ? !count || count > 100000 : count > 16))
                throw std::invalid_argument("expected 1..100000 objects or 0..16 local lights");
        } else if (arg == "--orthographic")
            config.orthographic = true;
        else if (arg == "--paused")
            config.paused = true;
        else if (arg == "--time-scale" && i + 1 < argc) {
            std::string_view value(argv[++i]);
            auto [end, err] = std::from_chars(value.begin(), value.end(), config.timeScale);
            if (err != std::errc{} || end != value.end())
                throw std::invalid_argument("invalid time scale");
        } else if (arg == "--validation")
            config.validation = true;
        else if (arg == "--no-shadows")
            config.shadows = false;
        else if (arg == "--window-check")
            config.checkWindow = true;
        else if (arg == "--profile" && i + 1 < argc)
            config.profile = argv[++i];
        else if (arg == "--capture" && i + 1 < argc)
            config.capture = argv[++i];
        else if ((arg == "--frames" || arg == "--fps") && i + 1 < argc) {
            std::string_view value(argv[++i]);
            auto &limit = arg == "--frames" ? config.frames : config.fps;
            auto [end, err] = std::from_chars(value.begin(), value.end(), limit);
            if (err != std::errc{} || end != value.end() || !limit)
                throw std::invalid_argument(std::string(arg) + " requires a positive integer");
        } else
            throw std::invalid_argument("Unknown or incomplete option: " + std::string(arg));
    }
    if(config.environment){
        std::vector<std::filesystem::path> paths{config.environmentLog,config.capture,config.planetStats,config.tileLog,config.graph,config.profile};
        if(!config.tileLog.empty())paths.emplace_back(config.tileLog.string()+".events.csv");
        if(!config.worldState.empty()){
            paths.emplace_back(config.worldState.string()+".0");
            paths.emplace_back(config.worldState.string()+".1");
        }
        omg::env::distinctOutputs(paths);
    }
    return config;
}

} // namespace
int main(int argc, char **argv) {
    try {
        omg::runRuntime(parse(argc, argv));
        if (omg::Device::validationErrors())
            throw std::runtime_error("Vulkan validation reported errors");
        return 0;
    } catch (const std::exception &error) {
        omg::log(omg::LogLevel::error, error.what());
        return 1;
    }
}

#pragma once
#include <filesystem>
#include <stdexcept>
#include <utility>
#include <vector>
namespace omg::env {
inline void distinctOutputs(const std::vector<std::filesystem::path> &paths,
                            const std::filesystem::path &reservedDirectory = {}) {
    namespace fs = std::filesystem;
    auto canonicalName = [](const fs::path &path) {
        if (fs::is_symlink(path))
            throw std::invalid_argument("symlink environment output");
        // A missing directory can be created by the capture itself. Keep
        // resolving links even after 'missing/..', beyond the prefix that
        // weakly_canonical inspects. Resolve each live link before any '..'.
        const auto full = fs::absolute(path);
        auto name = full.root_path();
        for (const auto &part : full.relative_path()) {
            if (part.empty() || part == ".")
                continue;
            if (part == "..") {
                name = name.parent_path();
                continue;
            }
            name /= part;
            if (!fs::is_symlink(name))
                continue;
            if (!fs::exists(name))
                throw std::invalid_argument("dangling output directory symlink");
            name = fs::canonical(name);
        }
        return name;
    };
    auto contains = [](const fs::path &parent, const fs::path &path) {
        const auto relative = path.lexically_relative(parent);
        return !relative.empty() && *relative.begin() != "..";
    };
    const auto directory = reservedDirectory.empty() ? fs::path{} : canonicalName(reservedDirectory);
    std::vector<fs::path> names;
    for (const auto &path : paths) {
        if (path.empty())
            continue;
        auto name = canonicalName(path);
        if (!directory.empty() && (contains(directory, name) || contains(name, directory)))
            throw std::invalid_argument("conflicting capture sequence path");
        for (const auto &other : names) {
            if (name == other || (fs::exists(name) && fs::exists(other) && fs::equivalent(name, other)))
                throw std::invalid_argument("conflicting environment output paths");
        }
        names.push_back(std::move(name));
    }
}
} // namespace omg::env

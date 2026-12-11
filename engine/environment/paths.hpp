#pragma once
#include <filesystem>
#include <stdexcept>
#include <vector>
namespace omg::env {
inline void distinctOutputs(const std::vector<std::filesystem::path> &paths) {
    namespace fs = std::filesystem;
    for (auto i = paths.begin(); i != paths.end(); ++i) {
        if (i->empty())
            continue;
        if (fs::is_symlink(*i))
            throw std::invalid_argument("symlink environment output");
        for (auto j = paths.begin(); j != i; ++j) {
            if (j->empty())
                continue;
            if (fs::weakly_canonical(fs::absolute(*i)) == fs::weakly_canonical(fs::absolute(*j)) ||
                (fs::exists(*i) && fs::exists(*j) && fs::equivalent(*i, *j)))
                throw std::invalid_argument("conflicting environment output paths");
        }
    }
}
} // namespace omg::env

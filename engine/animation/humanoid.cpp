#include "engine/animation/humanoid.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace omg::animation {
namespace {
using V = glm::vec3;
using Q = glm::quat;
constexpr std::string_view names[]{"idle",        "walk",      "jog",  "sprint", "crouch_idle",
                                   "crouch_walk", "jump",      "fall", "slide",  "mantle",
                                   "vault",       "swim_idle", "swim", "dive",   "seated"};
std::string key(std::string_view raw) {
    std::string s;
    raw.remove_prefix(raw.find_last_of(":|") + 1);
    for (char c : raw) {
        if (c >= 'A' && c <= 'Z')
            c = char(c - 'A' + 'a');
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
            s += c;
    }
    if (s.starts_with("mixamorig"))
        s.erase(0, 9);
    return s;
}
std::optional<Action> action(std::string_view label) {
    auto s = key(label);
    for (unsigned i = 0; i < std::size(names); ++i)
        if (key(names[i]) == s)
            return Action(i);
    if (s == "walking")
        return Action::walk;
    if (s == "running" || s == "run" || s == "jogging")
        return Action::jog;
    if (s == "sprinting")
        return Action::sprint;
    if (s == "swimming")
        return Action::swim;
    return {};
}
} // namespace
std::string_view name(Action a) { return names[unsigned(a)]; }
std::optional<unsigned> jointIndex(std::string_view label) {
    auto s = key(label);
    if (s == "hips" || s == "pelvis")
        return 0;
    if (s == "neck")
        return 1;
    if (s == "head")
        return 2;
    if (s.empty() || (s[0] != 'l' && s[0] != 'r'))
        return {};
    const bool right = s[0] == 'r';
    const bool humanoid = s.starts_with("right") || s.starts_with("left");
    s.erase(0, humanoid ? (right ? 5 : 4) : 1);
    const unsigned offset = right ? 5 : 0, wrist = right ? 29 : 13;
    // LeftShoulder in Humanoid is the clavicle, upstream of LeftUpperArm.
    if ((!humanoid && s == "shoulder") || s == "arm" || s == "upperarm")
        return offset + 3;
    if (s == "elbow" || s == "forearm" || s == "lowerarm")
        return offset + 4;
    if (s == "upperleg" || s == "upleg" || s == "thigh")
        return offset + 5;
    if (s == "knee" || s == "leg" || s == "lowerleg")
        return offset + 6;
    if (s == "ankle" || s == "foot")
        return offset + 7;
    if (s == "hand" || s == "wrist")
        return wrist;
    if (s.starts_with("finger") && s.size() == 8 && s[6] >= '1' && s[6] <= '5' && s[7] >= '1' && s[7] <= '3')
        return wrist + 3 * (s[6] - '1') + s[7] - '0';
    if (s.starts_with("hand"))
        s.erase(0, 4);
    constexpr std::string_view fingers[]{"thumb", "index", "middle", "ring", "pinky", "little"};
    for (unsigned i = 0; i < std::size(fingers); ++i)
        if (s.starts_with(fingers[i])) {
            s.erase(0, fingers[i].size());
            const unsigned base = wrist + std::min(i, 4u) * 3;
            if (s == "1" || s == "proximal")
                return base + 1;
            if (s == "2" || s == "intermediate")
                return base + 2;
            if (s == "3" || s == "distal")
                return base + 3;
        }
    return {};
}
namespace {
using Map = std::array<int, jointCapacity>;
using Points = std::array<V, jointCapacity>;
using Rotations = std::array<Q, jointCapacity>;
void forward(const Library &lib, std::span<Transform> pose) {
    for (unsigned i : lib.order) {
        int p = lib.nodes[i].parent;
        if (p < 0)
            continue;
        auto &x = pose[i];
        const auto &root = pose[p];
        x.translation = root.translation + root.rotation * (root.scale * x.translation);
        x.rotation = root.rotation * x.rotation;
        x.scale *= root.scale;
    }
}
std::vector<Transform> rest(const Library &lib) {
    std::vector<Transform> result;
    for (auto &node : lib.nodes)
        result.push_back(node.rest);
    return result;
}
Map mapping(const Library &lib) {
    Map m;
    m.fill(-1);
    for (unsigned i = 0; i < lib.nodes.size(); ++i)
        if (auto j = jointIndex(lib.nodes[i].name)) {
            if (m[*j] != -1)
                throw std::runtime_error("ambiguous humanoid node: " + lib.nodes[i].name);
            m[*j] = int(i);
        }
    if (std::find(m.begin(), m.begin() + 13, -1) != m.begin() + 13)
        throw std::runtime_error("incomplete humanoid body hierarchy");
    return m;
}
V unit(V axis) {
    float len = glm::length(axis);
    if (!(len > 1.e-6f && std::isfinite(len)))
        throw std::runtime_error("degenerate humanoid bind axes");
    return axis / len;
}
Q basis(const Points &p) {
    const V y = unit(p[1] - p[0]), z = unit(glm::cross(p[5] - p[10], y));
    return glm::quat_cast(glm::mat3(glm::cross(y, z), y, z));
}
Points centres(const Map &m, const std::vector<Transform> &world) {
    Points p;
    p.fill(V(0));
    for (unsigned j = 0; j < m.size(); ++j)
        if (m[j] >= 0)
            p[j] = world[m[j]].translation;
    return p;
}
// The analytic two-bone chain is rigid up to uniform stretch. A cubic
// segment stays inside the convex hull of its four Bezier control values.
void validateScale(const Channel &c, const Node &node) {
    const auto id = jointIndex(node.name);
    const bool leg = id && (*id == 0 || (*id >= 5 && *id <= 7) || (*id >= 10 && *id <= 12));
    auto check = [&](V v) {
        v /= node.rest.scale;
        if (!(glm::all(glm::greaterThan(v, V(0))) && std::isfinite(v.x + v.y + v.z)))
            throw std::runtime_error("singular humanoid scale track: " + node.name);
        if (leg && std::max(std::abs(v.x - v.y), std::abs(v.x - v.z)) > 1.e-5f)
            throw std::runtime_error("foot IK requires uniform leg scales: " + node.name);
    };
    const bool cubic = c.interpolation == Interpolation::cubicSpline;
    for (unsigned k = 0; k < c.times.size(); ++k) {
        const auto i = cubic ? k * 3 + 1 : k;
        check(V(c.values[i]));
        if (cubic && k + 1 < c.times.size()) {
            const float dt = (c.times[k + 1] - c.times[k]) / 3.f;
            check(V(c.values[i] + dt * c.values[i + 1]));
            check(V(c.values[i + 3] - dt * c.values[i + 2]));
        }
    }
}
struct Source {
    Library library;
    Map map;
    std::vector<Transform> local, world;
    bool native;
    Q axes;
    Rotations back;
    float ratio;

    Source(Library file, const Points &target)
        : library(std::move(file)), map(mapping(library)), local(rest(library)), world(local), native(true) {
        forward(library, world);
        for (const auto &node : world)
            if (!glm::all(glm::greaterThan(node.scale, V(0))))
                throw std::runtime_error("non-positive humanoid bind scale");
        const auto src = centres(map, world);
        axes = basis(target) * glm::conjugate(basis(src));
        const auto length = [](const Points &p) {
            return glm::distance(p[5], p[6]) + glm::distance(p[6], p[7]);
        };
        ratio = length(target) / length(src);
        if (!(ratio > 0 && std::isfinite(ratio)))
            throw std::runtime_error("invalid retarget scale");
        for (unsigned j = 0; j < map.size(); ++j) {
            int i = map[j];
            if (i < 0)
                continue;
            int p = parent(j);
            if (library.nodes[i].parent != (p < 0 ? -1 : map[p]) || local[i].rotation != Q(1, 0, 0, 0) ||
                local[i].scale != V(1) || glm::distance(target[j], src[j]) > 1.e-4f)
                native = false;
            // Absolute bind rotation removes bone roll and unmapped ancestor axes.
            // Align each outgoing limb in model space for T-pose to A-pose transfers.
            back[j] = glm::conjugate(axes * world[i].rotation);
            int next = -1;
            if (j == 3 || j == 8 || j == 5 || j == 6 || j == 10 || j == 11)
                next = int(j) + 1;
            if (j == 4 || j == 9)
                next = j == 4 ? 13 : 29;
            if (next >= 0 && map[next] >= 0 && (next < 13 || target[next] != V(0))) {
                const V a = unit(target[next] - target[j]), b = axes * unit(src[next] - src[j]);
                const float d = 1 + glm::dot(a, b);
                if (d < 1.e-5f)
                    throw std::runtime_error("reversed humanoid limb");
                back[j] = back[j] * glm::normalize(Q(d, glm::cross(a, b)));
            }
        }
        for (const auto &clip : library.clips)
            for (const auto &channel : clip.channels) {
                const auto &node = library.nodes[channel.node];
                if (channel.path == Path::scale)
                    validateScale(channel, node);
                if (!jointIndex(node.name))
                    native = false;
            }
        // Remap once. Translation spline tangents are derivatives, not positions.
        if (native)
            for (auto &clip : library.clips)
                for (auto &channel : clip.channels) {
                    if (channel.path == Path::translation)
                        for (unsigned k = 0; k < channel.values.size(); ++k)
                            if (channel.interpolation != Interpolation::cubicSpline || k % 3 == 1)
                                channel.values[k] -= glm::vec4(local[channel.node].translation, 0);
                    channel.node = *jointIndex(library.nodes[channel.node].name);
                }
    }
    LocalPose evaluate(const Clip &clip, float seconds, std::span<Transform> work) const {
        LocalPose result{};
        if (native) {
            detail::sampleBound(clip, seconds, result);
            result[0].translation.x = result[0].translation.z = 0;
            return result;
        }
        std::ranges::copy(local, work.begin());
        detail::sampleBound(clip, seconds, work);
        for (unsigned j = 0; j < map.size(); ++j) {
            if (map[j] < 0)
                continue;
            const unsigned i = unsigned(map[j]);
            result[j].scale = work[i].scale / local[i].scale;
        }
        forward(library, work);
        Rotations global;
        for (unsigned j = 0; j < map.size(); ++j) {
            const int i = map[j], p = parent(j);
            const auto previous = p < 0 ? Q(1, 0, 0, 0) : global[p];
            if (i < 0) {
                global[j] = previous; // Untracked fingers retain their local bind transform.
                continue;
            }
            auto &out = result[j];
            global[j] = glm::normalize(axes * work[i].rotation * back[j]);
            out.rotation = glm::conjugate(previous) * global[j];
            if (j == 0) {
                // Planet owns traversal. Strip planar root motion from foreign takes.
                out.translation.y = (axes * (work[i].translation - world[i].translation)).y * ratio;
            }
        }
        return result;
    }
};
} // namespace
struct MotionBank::Data {
    struct Entry {
        unsigned source, clip;
    };
    std::vector<Source> sources;
    std::array<std::optional<Entry>, std::size(names)> slots;
    size_t workspace{};
};
MotionBank::MotionBank(const std::filesystem::path &directory, const Library &target) {
    auto data = std::make_shared<Data>();
    auto world = rest(target);
    forward(target, world);
    const auto positions = centres(mapping(target), world);
    std::array<int, std::size(names)> priority{};
    auto load = [&](Library lib, const std::string &stem, int rank) {
        const auto index = unsigned(data->sources.size());
        bool used = false;
        for (unsigned k = 0; k < lib.clips.size(); ++k) {
            const auto &clip = lib.clips[k];
            auto slot = lib.clips.size() == 1 ? action(stem) : std::nullopt;
            if (!slot)
                slot = action(clip.name);
            if (!slot)
                continue;
            if (!(clip.duration > 0) || !std::ranges::any_of(clip.channels, [&](auto &c) {
                    auto j = jointIndex(lib.nodes[c.node].name);
                    return j && *j < 13 && c.path == Path::rotation;
                }))
                throw std::runtime_error("missing timed body rotation: " + clip.name);
            const auto id = unsigned(*slot);
            if (priority[id] == rank)
                throw std::runtime_error("ambiguous action: " + std::string(name(*slot)));
            priority[id] = rank;
            data->slots[id] = Data::Entry{index, k};
            used = true;
        }
        if (used) {
            auto &source = data->sources.emplace_back(std::move(lib), positions);
            if (!source.native)
                data->workspace = std::max(data->workspace, source.local.size());
        } else if (rank == 3)
            throw std::runtime_error("no named character action in " + stem);
    };
    const auto pack = directory / "locomotion.glb";
    if (std::filesystem::exists(pack))
        load(loadLibrary(pack), "locomotion", 1);
    if (!target.clips.empty())
        load(target, "", 2);
    std::vector<std::filesystem::path> files;
    if (std::filesystem::exists(directory))
        for (const auto &file : std::filesystem::directory_iterator(directory))
            if (file.path().extension() == ".glb" && file.path() != pack)
                files.push_back(file.path());
    std::ranges::sort(files);
    for (auto &path : files)
        load(loadLibrary(path), path.stem().string(), 3);
    for (unsigned i = 0; i < data->slots.size(); ++i)
        if (!data->slots[i])
            throw std::runtime_error("missing required clip: " + std::string(names[i]));
    data_ = std::move(data);
}
std::size_t MotionBank::workspace() const { return data_->workspace; }
float MotionBank::duration(Action a) const {
    const auto [src, k] = *data_->slots[unsigned(a)];
    return data_->sources[src].library.clips[k].duration;
}
LocalPose MotionBank::pose(Action a, float phase, std::span<Transform> work) const {
    const auto [src, k] = *data_->slots[unsigned(a)];
    const auto &source = data_->sources[src];
    if (!source.native && work.size() < source.local.size())
        throw std::invalid_argument("retarget workspace too small");
    const auto &clip = source.library.clips[k];
    return source.evaluate(clip, phase * clip.duration, work);
}
} // namespace omg::animation

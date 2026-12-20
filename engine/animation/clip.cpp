#include "engine/animation/clip.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <stdexcept>

namespace omg::animation {
namespace {
glm::quat quaternion(glm::vec4 v) {
    return {v.w,v.x,v.y,v.z};
}

glm::vec4 evaluate(const Channel& c, float seconds) {
    const auto& keys = c.times;
    const auto& values = c.values;
    const bool cubic = c.interpolation == Interpolation::cubicSpline;
    if (seconds <= keys.front()) return values[cubic ? 1 : 0];
    if (seconds >= keys.back()) return values[values.size() - (cubic ? 2 : 1)];
    const auto i = std::upper_bound(keys.begin(), keys.end(), seconds) - keys.begin() - 1;
    if (c.interpolation == Interpolation::step) return values[i];
    const float dt = keys[i+1] - keys[i];
    const float t = (seconds - keys[i]) / dt;
    if (cubic) {
        // glTF Appendix C.5: tangents are derivatives per second. Quaternion
        // splines use the signed components as authored, then normalize.
        const auto j = 3*i + 1;
        const float t2 = t*t, t3 = t2*t;
        auto value = (2*t3 - 3*t2 + 1)*values[j] + (dt*(t3 - 2*t2 + t))*values[j+1]
                   + (3*t2 - 2*t3)*values[j+3] + (dt*(t3 - t2))*values[j+2];
        if (c.path == Path::rotation) {
            const float norm = glm::length(value);
            if (!(norm > 0 && std::isfinite(norm)))
                throw std::domain_error("undefined cubic rotation");
            value /= norm;
        }
        return value;
    }
    if (c.path == Path::rotation) {
        auto q = glm::slerp(quaternion(values[i]), quaternion(values[i+1]), t);
        return {q.x,q.y,q.z,q.w};
    }
    return glm::mix(values[i], values[i+1], t);
}
} // namespace

void detail::sampleBound(const Clip& clip, float seconds, std::span<Transform> pose) {
    if(!std::isfinite(seconds)) throw std::invalid_argument("non-finite clip time");
    for (const auto& channel : clip.channels) {
        assert(channel.node<pose.size());
        auto& local = pose[channel.node];
        const auto value = evaluate(channel, seconds);
        switch (channel.path) {
            case Path::translation: local.translation = glm::vec3(value); break;
            case Path::rotation: local.rotation = quaternion(value); break;
            case Path::scale: local.scale = glm::vec3(value); break;
        }
    }
}
void sample(const Clip& clip,float seconds,std::span<Transform> pose) {
    if(std::ranges::any_of(clip.channels,[&](const Channel& c){return c.node>=pose.size();}))
        throw std::invalid_argument("clip pose buffer too small");
    detail::sampleBound(clip,seconds,pose);
}
} // namespace omg::animation

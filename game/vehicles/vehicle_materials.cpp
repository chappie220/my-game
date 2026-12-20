#include "game/vehicles/vehicle_materials.hpp"
#include "game/runtime/nature_maps.hpp"

namespace omg::vehicles {
namespace {
// Only the city steel source is 1K. Reduce it before publishing a vehicle
// texture, averaging reflectance in linear space and unit normals as vectors.
enum class Channels { color, normal, orm };
std::shared_ptr<const TextureImage> half(const TextureImage &source, Channels channels) {
    auto image = std::make_shared<TextureImage>();
    const auto n = source.width / 2;
    image->width = image->height = n;
    image->srgb = source.srgb;
    image->rgba.resize(n * n * 4);
    auto decode = [](float x) { return x <= .04045f ? x / 12.92f : std::pow((x + .055f) / 1.055f, 2.4f); };
    auto encode = [](float x) {
        return x <= .0031308f ? x * 12.92f : 1.055f * std::pow(x, 1.f / 2.4f) - .055f;
    };
    for (unsigned y = 0; y < n; ++y)
        for (unsigned x = 0; x < n; ++x) {
            glm::vec3 sum{};
            for (unsigned k = 0; k < 4; ++k) {
                const auto start = ((2 * y + k / 2) * source.width + 2 * x + k % 2) * 4;
                for (unsigned c = 0; c < 3; ++c) {
                    const float value = source.rgba[start + c] / 255.f;
                    sum[c] += channels == Channels::color ? decode(value) : value;
                }
            }
            auto mean = sum * .25f;
            if (channels == Channels::normal) {
                const auto v = 2.f * mean - 1.f;
                if (!(v.z > 0))
                    throw std::runtime_error("invalid steel normal");
                mean = .5f * glm::normalize(v) + .5f;
            }
            auto index = (y * n + x) * 4;
            for (unsigned c = 0; c < 3; ++c)
                image->rgba[index + c] = std::uint8_t(
                    std::round(255.f * (channels == Channels::color ? encode(mean[c]) : mean[c])));
            image->rgba[index + 3] = 255;
        }
    return image;
}
Material steel() {
    auto m = env::planetMaterial("steel", 1024);
    m.albedoMap = half(*m.albedoMap, Channels::color);
    m.normalMap = half(*m.normalMap, Channels::normal);
    m.ormMap = half(*m.ormMap, Channels::orm);
    return m;
}
} // namespace
const Material &vehicleTrim(std::string_view recipe) {
    static const Material leather = env::planetMaterial("interior_leather", 512);
    static const Material linen = env::planetMaterial("interior_linen", 512);
    static const Material carpet = env::planetMaterial("interior_rug", 512);
    static const Material rubber = env::planetMaterial("vehicle_rubber", 512);
    static const Material alloy = steel();
    if (recipe == "interior_leather")
        return leather;
    if (recipe == "interior_linen")
        return linen;
    if (recipe == "interior_rug")
        return carpet;
    if (recipe == "vehicle_rubber")
        return rubber;
    if (recipe == "steel")
        return alloy;
    throw std::invalid_argument("unknown vehicle scan " + std::string(recipe));
}
} // namespace omg::vehicles

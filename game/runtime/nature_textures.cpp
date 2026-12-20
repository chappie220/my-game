#include "game/runtime/nature_assets.hpp"
#include "game/runtime/nature_maps.hpp"
#include <array>
#include <fstream>
#include <png.h>

namespace omg::env {
namespace {
// libpng errors unwind to read(). Keep all allocation owners outside its jump region.
struct Sheet {
    std::ifstream file;
    png_structp reader;
    png_infop info{};
    std::shared_ptr<TextureImage> image;
    std::vector<png_bytep> rows;

    explicit Sheet(const std::filesystem::path &path)
        : file(path, std::ios::binary), reader(png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr)) {}
    ~Sheet() { png_destroy_read_struct(&reader, &info, nullptr); }
    static void pull(png_structp ctx, png_bytep out, png_size_t bytes) {
        auto &in = *static_cast<std::ifstream *>(png_get_io_ptr(ctx));
        if (!in.read(reinterpret_cast<char *>(out), bytes))
            png_error(ctx, "incomplete texture");
    }
    std::shared_ptr<const TextureImage> read(const std::filesystem::path &path, unsigned side, bool color, bool clamp) {
        if (!file) throw std::runtime_error("Missing nature sheet " + path.string());
        if (!reader) throw std::bad_alloc();
        if (setjmp(png_jmpbuf(reader))) throw std::runtime_error("Damaged nature sheet " + path.string());
        info = png_create_info_struct(reader);
        if (!info) throw std::bad_alloc();
        png_set_user_limits(reader, side, side);
        png_set_crc_action(reader, PNG_CRC_ERROR_QUIT, PNG_CRC_ERROR_QUIT);
        png_set_read_fn(reader, &file, pull);
        png_read_info(reader, info);
        png_fixed_point gamma{};
        int intent{};
        const bool srgb = png_get_sRGB(reader, info, &intent) != 0;
        const bool linear = png_get_gAMA_fixed(reader, info, &gamma) && gamma == 100000;
        if (png_get_image_width(reader,info) != side || png_get_image_height(reader,info) != side ||
            png_get_color_type(reader,info) != PNG_COLOR_TYPE_RGBA || png_get_bit_depth(reader,info) != 8 ||
            png_get_interlace_type(reader,info) != PNG_INTERLACE_NONE || srgb != color || linear == color)
            throw std::runtime_error("Invalid format or color space in " + path.string());
        image = std::make_shared<TextureImage>(side, side, color, clamp, std::vector<uint8_t>(4 * side * side));
        rows.resize(side);
        for (unsigned y = 0; y < side; ++y) rows[y] = image->rgba.data() + 4 * side * y;
        png_read_image(reader, rows.data());
        png_read_end(reader, nullptr);
        if (file.peek() != std::ifstream::traits_type::eof())
            throw std::runtime_error("Trailing bytes in " + path.string());
        return image;
    }
};
} // namespace

Material readNatureMaps(const std::filesystem::path &directory, unsigned side, bool cutout) {
    auto load = [&](const char *file, bool color) {
        const auto path = directory / file;
        return Sheet(path).read(path, side, color, cutout);
    };
    Material material;
    material.albedoMap = load("albedo.png", true);
    material.normalMap = load("normal.png", false);
    material.ormMap = load("orm.png", false);
    material.roughness = material.albedoWeight = 1.f;
    material.normalScale = cutout ? .67f : 1.f;
    material.alphaCutoff = cutout ? .34f : 0.f;
    material.validate();
    return material;
}

Material planetMaterial(const char *recipe, unsigned side, bool cutout) {
    return readNatureMaps(std::filesystem::path(OMG_POLYHAVEN_DIR) / recipe, side, cutout);
}

Material natureMaterial(Surface kind) {
    static const std::array<Material, unsigned(Surface::count)> materials{
        planetMaterial("coniferBark", 1024), planetMaterial("deciduousBark", 512),
        planetMaterial("pine", 1024, true), planetMaterial("broadleaf", 1024, true),
        planetMaterial("sprig", 512, true), planetMaterial("frond", 512, true),
        planetMaterial("grass", 512, true), planetMaterial("granite", 1024),
        planetMaterial("coastal", 512), planetMaterial("decay", 1024), planetMaterial("rings", 512)};
    return materials[unsigned(kind)];
}
} // namespace omg::env

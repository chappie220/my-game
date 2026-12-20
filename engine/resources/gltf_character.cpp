#include "engine/resources/gltf_character.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <csetjmp>
#include <cstring>
#include <fstream>
#include <glm/matrix.hpp>
#include <json-c/json.h>
#include <map>
#include <numeric>
#include <png.h>
#include <set>
#include <string_view>
#include <unordered_map>

namespace omg {
namespace {
using Json = json_object*; // Borrowed from the root for the duration of the import.
using Bytes = std::span<const std::uint8_t>;
using Image = std::shared_ptr<const TextureImage>;

[[noreturn]] void fail(const std::string& message) {
    throw std::runtime_error("character GLB: " + message);
}
void require(bool condition, const char* message) {
    if (!condition) fail(message);
}

Json member(Json obj, const char* name) {
    require(json_object_is_type(obj, json_type_object), "expected object");
    Json value{};
    if (!json_object_object_get_ex(obj, name, &value)) return nullptr;
    if (!value) fail(std::string("null field ") + name);
    return value;
}
Json field(Json obj, const char* name) {
    if (auto value = member(obj, name)) return value;
    fail(std::string("missing field ") + name);
}
std::size_t length(Json array) {
    require(json_object_is_type(array, json_type_array), "expected array");
    return json_object_array_length(array);
}
Json item(Json array, std::size_t index) {
    require(index < length(array), "array index out of range");
    auto value = json_object_array_get_idx(array, index);
    require(value, "null array entry");
    return value;
}
std::string_view stringValue(Json value) {
    require(json_object_is_type(value, json_type_string), "expected string");
    return {json_object_get_string(value), static_cast<std::size_t>(json_object_get_string_len(value))};
}
unsigned number(Json value) {
    require(json_object_is_type(value, json_type_int), "expected integer");
    auto n = json_object_get_int64(value);
    require(n >= 0 && n <= UINT32_MAX, "out-of-range unsigned integer");
    return static_cast<unsigned>(n);
}
unsigned integer(Json obj, const char* key, unsigned defaultValue = 0) {
    if (auto v = member(obj, key)) return number(v);
    return defaultValue;
}
float scalar(Json value) {
    require(json_object_is_type(value, json_type_double) || json_object_is_type(value, json_type_int),
            "expected number");
    float x = static_cast<float>(json_object_get_double(value));
    require(std::isfinite(x), "non-finite number");
    return x;
}
glm::vec3 triple(Json array) {
    require(length(array) == 3, "expected vec3");
    return {scalar(item(array, 0)), scalar(item(array, 1)), scalar(item(array, 2))};
}
float factor(Json obj, const char* key, float defaultValue = 1.f) {
    if (auto value = member(obj, key)) return scalar(value);
    return defaultValue;
}
template<class T> T little(const std::uint8_t* p) {
    T value;
    std::memcpy(&value, p, sizeof(T));
    if constexpr (std::endian::native == std::endian::big) return std::byteswap(value);
    return value;
}
std::vector<std::uint8_t> readFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) fail("cannot open " + path.string());
    auto size = file.tellg();
    require(size >= 28 && size <= 128 * 1024 * 1024, "invalid or oversized file");
    std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
    if (!file.seekg(0).read(reinterpret_cast<char*>(data.data()), size)) fail("read failed");
    return data;
}
Bytes chunk(Bytes& data, unsigned expected) {
    require(data.size() >= 8 && little<std::uint32_t>(data.data() + 4) == expected,
            "expected JSON followed by BIN");
    auto size = little<std::uint32_t>(data.data());
    require(size && !(size % 4) && size <= data.size() - 8, "invalid chunk length");
    auto result = data.subspan(8, size);
    data = data.subspan(8 + size);
    return result;
}
auto parseJson(Bytes bytes) {
    require(bytes.size() <= 4 * 1024 * 1024, "oversized JSON chunk");
    std::unique_ptr<json_tokener, decltype(&json_tokener_free)> parser(json_tokener_new(), json_tokener_free);
    if (!parser) throw std::bad_alloc();
    json_tokener_set_flags(parser.get(), JSON_TOKENER_STRICT | JSON_TOKENER_VALIDATE_UTF8);
    auto obj = json_tokener_parse_ex(parser.get(), reinterpret_cast<const char*>(bytes.data()),
                                     static_cast<int>(bytes.size()));
    std::unique_ptr<json_object, decltype(&json_object_put)> root(obj, json_object_put);
    require(json_tokener_get_error(parser.get()) == json_tokener_success &&
            json_tokener_get_parse_end(parser.get()) == bytes.size() && root, "invalid JSON chunk");
    return root;
}

constexpr unsigned s8 = 5120, u8 = 5121, s16 = 5122, u16 = 5123, u32 = 5125, f32 = 5126;
unsigned width(unsigned type) {
    switch (type) {
        case s8: case u8: return 1;
        case s16: case u16: return 2;
        case u32: case f32: return 4;
        default: fail("unsupported componentType");
    }
}

// Layout and bounds are checked once before the first component is read.
struct Stream {
    const std::uint8_t* data;
    unsigned stride, type;
    unsigned raw(unsigned i, unsigned c = 0) const {
        auto p = data + i * stride;
        if (type == s8 || type == u8) return p[c];
        if (type == s16 || type == u16) return little<std::uint16_t>(p + c * 2);
        return little<std::uint32_t>(p + c * 4);
    }
    float get(unsigned i, unsigned c) const {
        auto bits = raw(i, c);
        if (type == s8) return std::max(-1.f, float(std::int8_t(bits)) / 127.f);
        if (type == s16) return std::max(-1.f, float(std::int16_t(bits)) / 32767.f);
        if (type != f32) return float(bits) / (type == u8 ? 255.f : 65535.f);
        auto x = std::bit_cast<float>(bits);
        require(std::isfinite(x), "non-finite accessor component");
        return x;
    }
    glm::vec3 vec(unsigned i) const { return {get(i, 0), get(i, 1), get(i, 2)}; }
};
struct View {
    Bytes bytes;
    unsigned stride, offset;
};

enum class Encoding { floating, index, joint, normalized, rotation };
enum class Content { character, animations };
struct Reader {
    Json root;
    Bytes bin;
    std::map<std::pair<unsigned, bool>, Image> images;
    // Aggregate limits include repeated references to the same accessor.
    std::size_t remaining = 384u << 20;
    void charge(std::size_t count, std::size_t size) {
        require(count <= remaining / size, "decoded character exceeds budget");
        remaining -= count * size;
    }
    View view(Json ref) const {
        auto obj = item(field(root, "bufferViews"), number(ref));
        require(!number(field(obj, "buffer")), "expected embedded buffer");
        auto offset = integer(obj, "byteOffset"), size = number(field(obj, "byteLength"));
        require(size && offset <= bin.size() && size <= bin.size() - offset, "bufferView outside BIN");
        auto stride = integer(obj, "byteStride");
        require(!stride || (!(stride % 4) && stride <= 252), "invalid byteStride");
        return {bin.subspan(offset, size), stride, offset};
    }
    Stream stream(Json obj, unsigned count, unsigned components, unsigned type, bool packed) const {
        auto data = view(field(obj, "bufferView"));
        require(!packed || !data.stride, "unexpected byteStride for packed data");
        const unsigned offset = integer(obj, "byteOffset");
        unsigned size = components * width(type);
        auto stride = data.stride ? data.stride : size;
        require(stride >= size && offset % width(type) == 0 && data.offset % width(type) == 0,
                "invalid stride or component alignment");
        require(count && offset <= data.bytes.size() && size <= data.bytes.size() - offset &&
                count - 1 <= (data.bytes.size() - offset - size) / stride, "accessor outside bufferView");
        return {data.bytes.data() + offset, stride, type};
    }
    Json accessor(Json ref) const { return item(field(root, "accessors"), number(ref)); }
    unsigned layout(Json obj, unsigned count, unsigned components, Encoding encoding) const {
        constexpr std::string_view shapes[]{"", "SCALAR", "VEC2", "VEC3", "VEC4"};
        require(number(field(obj, "count")) == count && stringValue(field(obj, "type")) == shapes[components],
                "wrong accessor count or shape");
        unsigned type = number(field(obj, "componentType"));
        bool normalized = false;
        if (auto n = member(obj, "normalized")) {
            require(json_object_is_type(n, json_type_boolean), "expected boolean normalized");
            normalized = json_object_get_boolean(n);
        }
        bool small = type == u8 || type == u16;
        switch (encoding) {
            case Encoding::floating: require(!normalized && type == f32, "expected float data"); break;
            case Encoding::index: require(!normalized && (small || type == u32), "invalid index format"); break;
            case Encoding::joint: require(!normalized && small, "invalid joint format"); break;
            case Encoding::rotation:
                require((normalized && (small || type == s8 || type == s16)) || (!normalized && type == f32),
                        "invalid quaternion encoding");
                break;
            case Encoding::normalized:
                require((normalized && small) || (!normalized && type == f32), "invalid attribute format");
                break;
        }
        return type;
    }
    Stream dense(Json obj, unsigned count, unsigned components, Encoding encoding = Encoding::floating) const {
        require(!member(obj, "sparse"), "unsupported sparse mesh attribute");
        auto type = layout(obj, count, components, encoding);
        return stream(obj, count, components, type, encoding == Encoding::index);
    }
    template<class Write>
    void overrides(Json sparse, unsigned n, unsigned count, unsigned components, unsigned type, Write write) const {
        auto indices = field(sparse, "indices");
        auto indexType = number(field(indices, "componentType"));
        require(indexType == u8 || indexType == u16 || indexType == u32, "invalid sparse index type");
        auto ids = stream(indices, n, 1, indexType, true);
        auto values = stream(field(sparse, "values"), n, components, type, true);
        unsigned previous{};
        for (unsigned i = 0; i < n; ++i) {
            auto id = ids.raw(i);
            require(id < count && (!i || id > previous), "invalid sparse index order or range");
            previous = id;
            write(id, values, i);
        }
    }
    // Animation accessors expand once, including glTF zero bases and sparse overrides.
    template<class T, class Decode>
    unsigned keys(Json obj, unsigned count, unsigned components, Encoding encoding,
                  std::vector<T>& out, Decode decode) {
        auto type = layout(obj, count, components, encoding);
        charge(count, sizeof(T));
        if (member(obj, "bufferView")) {
            auto source = stream(obj, count, components, type, true);
            out.reserve(count);
            for (unsigned i = 0; i < count; ++i) out.push_back(decode(source, i));
        } else {
            require(!integer(obj, "byteOffset"), "animation offset without bufferView");
            out.assign(count, T(0));
        }
        if (auto sparse = member(obj, "sparse")) {
            auto n = number(field(sparse, "count"));
            require(n && n <= count, "invalid sparse key count");
            overrides(sparse, n, count, components, type, [&](unsigned id, Stream values, unsigned i) {
                out[id] = decode(values, i);
            });
        }
        return type;
    }
    GltfDelta delta(Json ref, unsigned count) {
        auto obj = accessor(ref);
        layout(obj, count, 3, Encoding::floating);
        GltfDelta result;
        bool base = member(obj, "bufferView");
        if (base) {
            auto s = stream(obj, count, 3, f32, false);
            charge(count, sizeof(glm::vec3));
            result.values.reserve(count);
            for (unsigned i = 0; i < count; ++i) result.values.push_back(s.vec(i));
        } else {
            require(!integer(obj, "byteOffset"), "offset without bufferView");
        }
        if (auto sparse = member(obj, "sparse")) {
            auto n = number(field(sparse, "count"));
            require(n && n <= count, "invalid sparse count");
            if (!base) {
                charge(n, sizeof(unsigned) + sizeof(glm::vec3));
                result.indices.reserve(n);
                result.values.reserve(n);
            }
            overrides(sparse, n, count, 3, f32, [&](unsigned id, Stream values, unsigned i) {
                if (base) result.values[id] = values.vec(i);
                else {
                    result.indices.push_back(id);
                    result.values.push_back(values.vec(i));
                }
            });
        }
        return result;
    }

    Image texture(Json info, bool srgb);
    void material(GltfPrimitive& p, Json obj);
    GltfPrimitive primitive(Json source);
    void hierarchy(GltfCharacter&);
    void animations(animation::Library&);
    GltfCharacter read(Content content);
};

// glTF determines the transfer function by texture role. Use the native
// PNG reader to preserve 16-bit data, straight alpha and raw ORM channels.
// All owners live outside the libpng setjmp frame, including the row table.
struct PngReader {
    Bytes input;
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    png_infop info{};
    std::vector<png_bytep> rows;
    std::vector<std::uint16_t> samples;

    explicit PngReader(Bytes bytes) : input(bytes) {}
    PngReader(const PngReader&) = delete;
    ~PngReader() { png_destroy_read_struct(&png, &info, nullptr); }

    static void readBytes(png_structp ctx, png_bytep dest, png_size_t size) {
        auto& data = *static_cast<Bytes*>(png_get_io_ptr(ctx));
        if (size > data.size()) png_error(ctx, "truncated PNG");
        std::memcpy(dest, data.data(), size);
        data = data.subspan(size);
    }

    void decode(Reader& reader, TextureImage& image) {
        if (!png) throw std::bad_alloc();
        if (setjmp(png_jmpbuf(png))) fail("invalid embedded PNG");
        info = png_create_info_struct(png);
        if (!info) throw std::bad_alloc();
        png_set_user_limits(png, 4096, 4096);
        png_set_read_fn(png, &input, readBytes);
        png_read_info(png, info);
        image.width = png_get_image_width(png, info);
        image.height = png_get_image_height(png, info);
        const bool high = png_get_bit_depth(png, info) == 16;
        const auto color = png_get_color_type(png, info);
        png_set_expand(png);
        if (!(color & PNG_COLOR_MASK_COLOR)) png_set_gray_to_rgb(png);
        if (!(color & PNG_COLOR_MASK_ALPHA) && !png_get_valid(png, info, PNG_INFO_tRNS))
            png_set_add_alpha(png, high ? 65535 : 255, PNG_FILLER_AFTER);
        if constexpr (std::endian::native == std::endian::little)
            if (high) png_set_swap(png);
        png_set_interlace_handling(png);
        png_read_update_info(png, info);

        const std::size_t count = image.width * image.height * 4;
        reader.charge(count, high ? sizeof(float) : 1);
        const auto scratch = image.height * sizeof(png_bytep) + (high ? count * sizeof(std::uint16_t) : 0);
        reader.charge(scratch, 1);
        if (high) samples.resize(count);
        else image.rgba.resize(count);
        auto start = high ? reinterpret_cast<png_bytep>(samples.data()) : image.rgba.data();
        rows.resize(image.height);
        const auto stride = png_get_rowbytes(png, info);
        for (unsigned row = 0; row < image.height; ++row) rows[row] = start + row * stride;
        png_read_image(png, rows.data());
        png_read_end(png, nullptr);
        require(input.empty(), "trailing PNG data");
        if (high) {
            image.rgba32f.resize(count);
            for (std::size_t i = 0; i < count; ++i) {
                float x = samples[i] / 65535.f;
                if (image.srgb && i % 4 != 3)
                    x = x <= .04045f ? x / 12.92f : std::pow((x + .055f) / 1.055f, 2.4f);
                image.rgba32f[i] = x;
            }
        }
        reader.remaining += scratch;
    }
};

Image Reader::texture(Json info, bool srgb) {
    require(!integer(info, "texCoord"), "only TEXCOORD_0 supported");
    auto ref = item(field(root, "textures"), number(field(info, "index")));
    const auto source = number(field(ref, "source"));
    auto key = std::pair{source, srgb};
    if (auto found = images.find(key); found != images.end()) return found->second;
    auto obj = item(field(root, "images"), source);
    require(!member(obj, "uri") && stringValue(field(obj, "mimeType")) == "image/png",
            "expected embedded PNG");
    auto data = view(field(obj, "bufferView"));
    require(!data.stride, "interleaved PNG data");
    auto image = std::make_shared<TextureImage>();
    image->srgb = srgb;
    image->clamp = true;
    PngReader(data.bytes).decode(*this, *image);
    images.emplace(key, image);
    return image;
}

void Reader::material(GltfPrimitive& p, Json obj) {
    auto& m = p.material;
    m.roughness = m.metallic = 1.f;
    if (!obj) return;
    if (auto extras = member(obj, "extras")) {
        if (auto group = member(extras, "group")) {
            auto name = stringValue(group);
            require(!name.empty() && name.size() <= 128, "invalid group");
            p.group = name;
        }
        if (auto tag = member(extras, "surfaceTag")) {
            p.surfaceTag = number(tag);
            require(p.surfaceTag >= 4 && p.surfaceTag <= 8, "invalid OMG surfaceTag");
        }
    }
    float alpha = 1.f;
    if (auto pbr = member(obj, "pbrMetallicRoughness")) {
        m.roughness = factor(pbr, "roughnessFactor");
        m.metallic = factor(pbr, "metallicFactor");
        if (auto color = member(pbr, "baseColorFactor")) {
            require(length(color) == 4, "invalid baseColorFactor");
            for (unsigned i = 0; i < 3; ++i) m.baseColor[i] = scalar(item(color, i));
            alpha = scalar(item(color, 3));
            require(alpha >= 0 && alpha <= 1, "invalid alpha factor");
        }
        if (auto tex = member(pbr, "baseColorTexture")) {
            m.albedoMap = texture(tex, true);
            m.albedoWeight = 1.f;
        }
        if (auto tex = member(pbr, "metallicRoughnessTexture")) m.ormMap = texture(tex, false);
    }
    if (auto tex = member(obj, "normalTexture")) {
        m.normalMap = texture(tex, false);
        m.normalScale = factor(tex, "scale");
    }
    auto occlusion = member(obj, "occlusionTexture");
    auto ao = occlusion ? texture(occlusion, false) : Image{};
    const float strength = occlusion ? factor(occlusion, "strength") : 1.f;
    require(strength >= 0 && strength <= 1, "invalid occlusion strength");
    // Only a shared binding supplies packed ORM. glTF ignores the spare
    // channels on separate maps, so absent factors must multiply by one.
    if (ao != m.ormMap || strength != 1.f) {
        const auto& sheet = m.ormMap ? m.ormMap : ao;
        if (ao) require(ao->width == sheet->width && ao->height == sheet->height, "AO size mismatch");
        const bool high = sheet->floating() || (ao && ao->floating());
        const std::size_t count = sheet->width * sheet->height * 4;
        charge(count, high ? sizeof(float) : 1);
        auto merged = std::make_shared<TextureImage>();
        merged->width = sheet->width;
        merged->height = sheet->height;
        merged->clamp = true;
        if (high) {
            auto channel = [](const TextureImage& t, std::size_t i) {
                return t.floating() ? t.rgba32f[i] : t.rgba[i] / 255.f;
            };
            auto& dst = merged->rgba32f;
            dst.resize(count);
            for (std::size_t i = 0; i < count; i += 4) {
                dst[i] = ao ? std::lerp(1.f, channel(*ao, i), strength) : 1.f;
                dst[i+1] = m.ormMap ? channel(*sheet, i+1) : 1.f;
                dst[i+2] = m.ormMap ? channel(*sheet, i+2) : 1.f;
                dst[i+3] = channel(*sheet, i+3);
            }
        } else {
            merged->rgba = sheet->rgba;
            for (std::size_t i = 0; i < count; i += 4) {
                merged->rgba[i] = ao ? static_cast<std::uint8_t>(std::lround(
                    std::lerp(255.f, float(ao->rgba[i]), strength))) : 255;
                if (!m.ormMap) merged->rgba[i+1] = merged->rgba[i+2] = 255;
            }
        }
        m.ormMap = merged;
    }
    if (auto mode = member(obj, "alphaMode")) {
        auto name = stringValue(mode);
        require(name == "OPAQUE" || name == "MASK", "unsupported alphaMode");
        if (name == "MASK") {
            m.alphaCutoff = factor(obj, "alphaCutoff", .5f);
            require(m.albedoMap && m.alphaCutoff >= 0 && m.alphaCutoff <= 1,
                    "MASK requires an albedo sheet and cutoff in [0,1]");
            if (alpha != 1.f) {
                charge(m.albedoMap->bytes().size(), 1);
                auto scaled = std::make_shared<TextureImage>(*m.albedoMap);
                if (scaled->floating()) {
                    for (std::size_t i = 3; i < scaled->rgba32f.size(); i += 4)
                        scaled->rgba32f[i] *= alpha;
                } else {
                    for (std::size_t i = 3; i < scaled->rgba.size(); i += 4)
                        scaled->rgba[i] = static_cast<std::uint8_t>(std::lround(scaled->rgba[i] * alpha));
                }
                m.albedoMap = scaled;
            }
        }
    }
    m.validate();
}

struct PositionHash {
    std::size_t operator()(const glm::vec3& p) const {
        std::hash<float> hash;
        return hash(p.x) ^ std::rotl(hash(p.y), 11) ^ std::rotl(hash(p.z), 22);
    }
};
GltfPrimitive Reader::primitive(Json source) {
    require(integer(source, "mode", 4) == 4, "expected TRIANGLES");
    GltfPrimitive p;
    auto ref = member(source, "material");
    material(p, ref ? item(field(root, "materials"), number(ref)) : nullptr);
    auto attributes = field(source, "attributes");
    auto pos = accessor(field(attributes, "POSITION"));
    unsigned count = number(field(pos, "count"));
    auto positions = dense(pos, count, 3);
    charge(count, sizeof(Vertex) + sizeof(unsigned));
    p.vertices.resize(count);
    p.weld.reserve(count);
    std::unordered_map<glm::vec3, unsigned, PositionHash> points;
    points.reserve(count);
    for (unsigned i = 0; i < count; ++i) {
        auto& vertex = p.vertices[i];
        vertex.position = positions.vec(i);
        vertex.metalRough = {p.surfaceTag==6 ? 1.f : 0.f, float(p.surfaceTag)};
        p.weld.push_back(points.try_emplace(vertex.position, i).first->second);
    }
    if (auto normal = member(attributes, "NORMAL")) {
        p.hasNormals = true;
        auto s = dense(accessor(normal), count, 3);
        for (unsigned i = 0; i < count; ++i) {
            auto n = s.vec(i);
            require(std::abs(glm::dot(n, n) - 1.f) < .01f, "invalid NORMAL");
            p.vertices[i].normal = n;
        }
    }
    if (auto tangent = member(attributes, "TANGENT")) {
        p.hasTangents = true;
        auto s = dense(accessor(tangent), count, 4);
        for (unsigned i = 0; i < count; ++i) {
            auto t = s.vec(i);
            auto sign = s.get(i, 3);
            require(std::abs(glm::dot(t, t) - 1.f) < .01f && std::abs(sign) == 1.f, "invalid TANGENT");
            p.vertices[i].tangent = {t, sign};
        }
    }
    if (auto uv = member(attributes, "TEXCOORD_0")) {
        auto s = dense(accessor(uv), count, 2, Encoding::normalized);
        for (unsigned i = 0; i < count; ++i) p.vertices[i].uv = {s.get(i, 0), s.get(i, 1)};
    } else require(!p.material.textured(), "textured primitive missing TEXCOORD_0");
    if (auto color = member(attributes, "COLOR_0")) {
        auto obj = accessor(color);
        unsigned components = stringValue(field(obj, "type")) == "VEC4" ? 4 : 3;
        auto s = dense(obj, count, components, Encoding::normalized);
        for (unsigned i = 0; i < count; ++i) {
            auto rgb = s.vec(i);
            float alpha = components == 4 ? s.get(i, 3) : 1.f;
            require(glm::all(glm::greaterThanEqual(rgb, glm::vec3(0))) &&
                    glm::all(glm::lessThanEqual(rgb, glm::vec3(1))) && alpha >= 0 && alpha <= 1,
                    "COLOR_0 outside [0,1]");
            if (p.surfaceTag==6) p.vertices[i].metalRough.x = alpha;
            else require(!p.material.alphaCutoff || alpha == 1.f, "vertex alpha requires a strand mask");
            p.vertices[i].albedo = rgb;
        }
    }
    if (auto joints = member(attributes, "JOINTS_0")) {
        auto js = dense(accessor(joints), count, 4, Encoding::joint);
        auto ws = dense(accessor(field(attributes, "WEIGHTS_0")), count, 4, Encoding::normalized);
        charge(count, sizeof(glm::vec4) + sizeof(glm::uvec4));
        p.joints.resize(count);
        p.weights.resize(count);
        for (unsigned i = 0; i < count; ++i) {
            float sum = 0.f;
            for (unsigned k = 0; k < 4; ++k) {
                auto joint = js.raw(i, k);
                auto w = ws.get(i, k);
                require(w >= 0 && w <= 1, "invalid joint weight");
                sum += w;
                p.jointCount = std::max(p.jointCount, joint + 1);
                p.joints[i][k] = joint;
                p.weights[i][k] = w;
            }
            require(std::abs(sum - 1.f) <= .01f, "non-unit joint weights");
            p.weights[i] /= sum;
        }
    } else require(!member(attributes, "WEIGHTS_0"), "missing JOINTS_0");
    if (auto indices = member(source, "indices")) {
        auto obj = accessor(indices);
        auto n = number(field(obj, "count"));
        auto s = dense(obj, n, 1, Encoding::index);
        charge(n, sizeof(unsigned));
        p.indices.reserve(n);
        for (unsigned i = 0; i < n; ++i) {
            auto index = s.raw(i);
            require(index < count, "index outside primitive");
            p.indices.push_back(index);
        }
    } else {
        charge(count, sizeof(unsigned));
        p.indices.resize(count);
        std::iota(p.indices.begin(), p.indices.end(), 0u);
    }
    require(p.indices.size() % 3 == 0, "incomplete triangle");
    for (std::size_t i = 0; i < p.indices.size(); i += 3) {
        auto a = p.vertices[p.indices[i]].position;
        auto area = glm::cross(p.vertices[p.indices[i+1]].position - a,
                               p.vertices[p.indices[i+2]].position - a);
        auto area2 = glm::dot(area, area);
        require(area2 > 0 && std::isfinite(area2), "degenerate character triangle");
    }
    if (auto targets = member(source, "targets")) {
        auto n = length(targets);
        require(n && n <= 256, "invalid morph target count");
        p.targets.reserve(n);
        for (unsigned i = 0; i < n; ++i) {
            auto target = item(targets, i);
            auto& morph = p.targets.emplace_back();
            morph.positions = delta(field(target, "POSITION"), count);
            if (auto normal = member(target, "NORMAL")) {
                require(p.hasNormals, "normal delta without base normals");
                morph.normals = delta(normal, count);
            }
        }
    }
    return p;
}

animation::Transform restPose(Json node) {
    animation::Transform pose;
    if (auto matrix = member(node, "matrix")) {
        require(!member(node, "translation") && !member(node, "rotation") && !member(node, "scale") &&
                length(matrix) == 16, "invalid node matrix or conflicting TRS");
        glm::mat4 m;
        for (unsigned c = 0; c < 16; ++c) m[c/4][c%4] = scalar(item(matrix, c));
        require(m[0].w == 0 && m[1].w == 0 && m[2].w == 0 && m[3].w == 1, "non-affine node");
        pose.translation = glm::vec3(m[3]);
        glm::mat3 frame(m);
        for (int c = 0; c < 3; ++c) {
            const float scale = glm::length(frame[c]);
            require(scale > 0 && std::isfinite(scale), "singular node matrix");
            pose.scale[c] = scale;
            frame[c] /= scale;
        }
        if (glm::determinant(frame) < 0) {
            pose.scale.x = -pose.scale.x;
            frame[0] = -frame[0];
        }
        require(std::abs(glm::dot(frame[0], frame[1])) < 1.e-5f &&
                std::abs(glm::dot(frame[0], frame[2])) < 1.e-5f &&
                std::abs(glm::dot(frame[1], frame[2])) < 1.e-5f, "sheared node transform");
        pose.rotation = glm::normalize(glm::quat_cast(frame));
    } else {
        if (auto t = member(node, "translation")) pose.translation = triple(t);
        if (auto s = member(node, "scale")) pose.scale = triple(s);
        if (auto q = member(node, "rotation")) {
            require(length(q) == 4, "expected rotation quaternion");
            glm::quat r{scalar(item(q, 3)), scalar(item(q, 0)), scalar(item(q, 1)), scalar(item(q, 2))};
            require(std::abs(glm::length(r) - 1.f) < 1.e-4f, "non-unit node rotation");
            pose.rotation = glm::normalize(r);
        }
    }
    return pose;
}

void Reader::hierarchy(GltfCharacter& result) {
    auto& lib = result.library;
    auto nodes = member(root, "nodes");
    const auto n = nodes ? length(nodes) : 0;
    require(n <= 65536, "too many nodes");
    charge(n, sizeof(animation::Node) + sizeof(unsigned) + sizeof(glm::mat4));
    lib.nodes.resize(n);
    lib.order.reserve(n);
    for (unsigned i = 0; i < n; ++i) {
        auto src = item(nodes, i);
        auto& node = lib.nodes[i];
        if (auto name = member(src, "name")) node.name = stringValue(name);
        node.rest = restPose(src);
        if (auto children = member(src, "children")) {
            for (unsigned j = 0; j < length(children); ++j) {
                unsigned index = number(item(children, j));
                require(index < n && lib.nodes[index].parent == -1, "invalid or repeated child node");
                lib.nodes[index].parent = int(i);
            }
        }
    }

    // Iterative traversal also bounds stack use for deep or cyclic assets.
    std::vector<glm::mat4> global(n);
    for (unsigned i = 0; i < n; ++i)
        if (lib.nodes[i].parent == -1) lib.order.push_back(i);
    for (unsigned j = 0; j < lib.order.size(); ++j) {
        const auto i = lib.order[j];
        const auto& node = lib.nodes[i];
        auto local = glm::mat4_cast(node.rest.rotation);
        for (int c = 0; c < 3; ++c) local[c] *= node.rest.scale[c];
        local[3] = glm::vec4(node.rest.translation, 1.f);
        global[i] = node.parent == -1 ? local : global[node.parent] * local;
        for (int c = 0; c < 4; ++c)
            for (int r = 0; r < 3; ++r)
                require(std::isfinite(global[i][c][r]), "node hierarchy overflow");
        if (auto children = member(item(nodes, i), "children"))
            for (unsigned k = 0; k < length(children); ++k) lib.order.push_back(number(item(children, k)));
    }
    require(lib.order.size() == n, "node cycle");

    auto skins = member(root, "skins");
    if (!skins) return;
    require(length(skins) == 1, "expected one shared character skin");
    auto skin = item(skins, 0);
    auto joints = field(skin, "joints");
    const auto count = length(joints);
    require(count && count <= n, "invalid skin joint count");
    std::vector<bool> descendant(n);
    if (auto skeleton = member(skin, "skeleton")) {
        const auto index = number(skeleton);
        require(index < n, "invalid skeleton index");
        for (auto i : lib.order) {
            const int p = lib.nodes[i].parent;
            descendant[i] = index == i || (p >= 0 && descendant[p]);
        }
    } else {
        std::fill(descendant.begin(), descendant.end(), true);
    }
    charge(count, sizeof(unsigned) + sizeof(glm::mat4) + sizeof(glm::vec3));
    for (unsigned i = 0; i < count; ++i) {
        const auto index = number(item(joints, i));
        require(index < n && descendant[index], "repeated joint or joint outside skeleton");
        descendant[index] = false;
        lib.joints.push_back(index);
        result.jointOrigins.emplace_back(global[index][3]);
    }
    if (auto ref = member(skin, "inverseBindMatrices")) {
        auto obj = accessor(ref);
        const auto size = number(field(obj, "count"));
        require(size >= count && stringValue(field(obj, "type")) == "MAT4" &&
                number(field(obj, "componentType")) == f32 && !member(obj, "sparse"),
                "expected inverse bind matrices");
        auto data = stream(obj, size, 16, f32, true);
        for (unsigned i = 0; i < count; ++i) {
            auto& m = lib.inverseBindMatrices.emplace_back();
            for (unsigned c = 0; c < 16; ++c) m[c/4][c%4] = data.get(i, c);
            const float determinant = glm::determinant(glm::mat3(m));
            require(m[0].w == 0 && m[1].w == 0 && m[2].w == 0 && m[3].w == 1 &&
                    std::isfinite(determinant) && determinant != 0, "invalid inverse bind transform");
        }
    } else {
        // glTF 2.0 defines identity for a skin with no inverseBindMatrices accessor.
        lib.inverseBindMatrices.assign(count, glm::mat4(1));
    }
}

animation::Path targetPath(std::string_view name) {
    if (name == "translation") return animation::Path::translation;
    if (name == "rotation") return animation::Path::rotation;
    if (name == "scale") return animation::Path::scale;
    fail("unsupported skeletal animation path");
}
animation::Interpolation interpolation(Json sampler) {
    auto mode = member(sampler, "interpolation");
    if (!mode) return animation::Interpolation::linear;
    const auto name = stringValue(mode);
    if (name == "LINEAR") return animation::Interpolation::linear;
    if (name == "STEP") return animation::Interpolation::step;
    if (name == "CUBICSPLINE") return animation::Interpolation::cubicSpline;
    fail("unknown interpolation");
}

void Reader::animations(animation::Library& lib) {
    auto entries = field(root, "animations");
    require(length(entries) && length(entries) <= 4096, "invalid animation count");
    charge(length(entries), sizeof(animation::Clip));
    lib.clips.reserve(length(entries));
    for (unsigned i = 0; i < length(entries); ++i) {
        auto entry = item(entries, i);
        auto& clip = lib.clips.emplace_back();
        if (auto name = member(entry, "name")) clip.name = stringValue(name);
        auto samplers = field(entry, "samplers");
        auto channels = field(entry, "channels");
        require(length(channels) && length(channels) <= 3 * lib.nodes.size(), "invalid channel count");
        charge(length(channels), sizeof(animation::Channel));
        clip.channels.reserve(length(channels));
        std::set<std::pair<unsigned, animation::Path>> targets;
        for (unsigned j = 0; j < length(channels); ++j) {
            auto src = item(channels, j);
            auto target = field(src, "target");
            auto sampler = item(samplers, number(field(src, "sampler")));
            auto& c = clip.channels.emplace_back();
            c.node = number(field(target, "node"));
            auto node = item(field(root, "nodes"), c.node);
            require(!member(node, "matrix"), "animation requires TRS node");
            c.path = targetPath(stringValue(field(target, "path")));
            require(targets.emplace(c.node, c.path).second, "duplicate animation target");
            c.interpolation = interpolation(sampler);
            const bool cubic = c.interpolation == animation::Interpolation::cubicSpline;
            auto input = accessor(field(sampler, "input"));
            auto count = number(field(input, "count"));
            require(count >= (cubic ? 2u : 1u), "insufficient sampler keys");
            keys(input, count, 1, Encoding::floating, c.times, [](Stream data, unsigned k) {
                return data.get(k, 0);
            });
            require(c.times[0] >= 0, "negative animation time");
            for (unsigned k = 1; k < count; ++k)
                require(c.times[k] > c.times[k-1], "non-increasing animation time");
            auto min = field(input, "min"), max = field(input, "max");
            require(length(min) == 1 && length(max) == 1 &&
                    scalar(item(min, 0)) == c.times.front() && scalar(item(max, 0)) == c.times.back(),
                    "incorrect time range");
            clip.duration = std::max(clip.duration, c.times.back());

            const bool rotation = c.path == animation::Path::rotation;
            const unsigned outputs = cubic ? 3 * count : count;
            auto output = accessor(field(sampler, "output"));
            auto type = keys(output, outputs, rotation ? 4 : 3, rotation ? Encoding::rotation : Encoding::floating,
                             c.values, [rotation](Stream data, unsigned k) {
                return glm::vec4(data.vec(k), rotation ? data.get(k, 3) : 0.f);
            });
            if (rotation) {
                const float error = width(type) == 1 ? .01f : .0001f;
                for (unsigned k = cubic ? 1 : 0; k < outputs; k += cubic ? 3 : 1) {
                    const float norm = glm::length(c.values[k]);
                    require(std::abs(norm - 1.f) < error, "non-unit rotation key");
                    c.values[k] /= norm;
                }
            }
        }
    }
}

GltfCharacter Reader::read(Content content) {
    require(stringValue(field(field(root, "asset"), "version")) == "2.0", "expected glTF 2.0");
    if (auto required = member(root, "extensionsRequired"))
        require(!length(required), "unsupported required glTF extension");
    auto buffers = field(root, "buffers");
    require(length(buffers) == 1, "expected one buffer");
    auto buffer = item(buffers, 0);
    unsigned size = number(field(buffer, "byteLength"));
    require(!member(buffer, "uri") && size <= bin.size() && bin.size() - size < 4,
            "invalid embedded buffer length or source");
    bin = bin.first(size);

    GltfCharacter result;
    hierarchy(result);
    if (member(root, "animations")) animations(result.library);
    if (content == Content::animations) {
        require(!result.library.clips.empty(), "empty animation library");
        return result;
    }
    if (auto skins = member(root, "skins")) {
        auto skin = item(skins, 0);
        auto joints = field(skin, "joints");
        if (auto extras = member(skin, "extras")) {
            if (auto morphs = member(extras, "jointMorphs")) {
                require(json_object_is_type(morphs, json_type_object) && json_object_object_length(morphs) <= 256,
                        "invalid jointMorphs");
                json_object_iter entry{};
                json_object_object_foreachC(morphs, entry) {
                    require(*entry.key && std::strlen(entry.key) <= 128 && length(entry.val) == length(joints),
                            "invalid joint morph name or size");
                    auto& values = result.jointMorphs[entry.key];
                    charge(length(joints), sizeof(glm::vec3));
                    values.reserve(length(joints));
                    for (unsigned i = 0; i < length(joints); ++i)
                        values.push_back(triple(item(entry.val, i)));
                }
            }
        }
    }
    auto meshes = field(root, "meshes");
    require(length(meshes), "missing character mesh");
    // Import all meshes exactly once, including unselected wardrobe options.
    // Individual mesh transforms must be baked into the shared bind space.
    if (auto nodes = member(root, "nodes")) {
        for (unsigned i = 0; i < length(nodes); ++i) {
            auto node = item(nodes, i);
            if (auto mesh = member(node, "mesh")) {
                require(number(mesh) < length(meshes), "node mesh index out of range");
                require(!member(node, "translation") && !member(node, "matrix") &&
                        !member(node, "rotation") && !member(node, "scale"), "unbaked mesh transform");
            }
            if (auto skin = member(node, "skin"))
                require(!result.jointOrigins.empty() && !number(skin), "invalid skin reference");
        }
    }
    for (unsigned i = 0; i < length(meshes); ++i) {
        auto mesh = item(meshes, i);
        std::vector<std::string> names;
        if (auto extras = member(mesh, "extras")) {
            if (auto array = member(extras, "targetNames")) {
                require(length(array) <= 256, "too many target names");
                for (unsigned k = 0; k < length(array); ++k) {
                    auto name = stringValue(item(array, k));
                    require(!name.empty() && name.size() <= 128 &&
                            std::ranges::find(names, name) == names.end(), "empty or duplicate target name");
                    names.emplace_back(name);
                }
            }
        }
        auto primitives = field(mesh, "primitives");
        require(length(primitives) && length(primitives) <= 256 - result.primitives.size(),
                "invalid primitive count");
        auto first = result.primitives.size();
        for (unsigned j = 0; j < length(primitives); ++j) {
            auto p = primitive(item(primitives, j));
            require(result.jointOrigins.empty() || p.jointCount <= result.jointOrigins.size(),
                    "joint outside skin");
            require((names.empty() || names.size() == p.targets.size()) &&
                    (!j || result.primitives[first].targets.size() == p.targets.size()),
                    "inconsistent morph count");
            p.targetNames = names;
            result.primitives.push_back(std::move(p));
        }
    }
    return result;
}

GltfCharacter load(const std::filesystem::path& path, Content content) {
    const auto file = readFile(path);
    require(little<std::uint32_t>(file.data()) == 0x46546c67 &&
            little<std::uint32_t>(file.data() + 4) == 2 &&
            little<std::uint32_t>(file.data() + 8) == file.size(), "invalid GLB header");
    Bytes data = Bytes(file).subspan(12);
    auto root = parseJson(chunk(data, 0x4e4f534a));
    auto bin = chunk(data, 0x004e4942);
    require(data.empty(), "unexpected trailing chunks");
    return Reader{root.get(), bin, {}}.read(content);
}
} // namespace

GltfCharacter loadGltfCharacter(const std::filesystem::path& path) {
    return load(path, Content::character);
}

animation::Library animation::loadLibrary(const std::filesystem::path& path) {
    return load(path, Content::animations).library;
}

namespace {
void apply(std::vector<Vertex>& vertices, glm::vec3 Vertex::*attribute, const GltfDelta& delta, float weight) {
    for (unsigned i = 0; i < delta.values.size(); ++i) {
        auto id = delta.indices.empty() ? i : delta.indices[i];
        vertices[id].*attribute += weight * delta.values[i];
    }
}
glm::vec3 unit(glm::vec3 v) {
    float norm = glm::dot(v, v);
    if (!(norm > 0 && std::isfinite(norm))) throw std::domain_error("undefined character normal or tangent");
    return v / std::sqrt(norm);
}

// Position seams share area-weighted normals. Tangents remain chart-local.
void frames(Mesh& mesh, const GltfPrimitive& p, bool rebuildNormals, bool rebuildTangents) {
    auto& v = mesh.vertices;
    std::vector<glm::vec3> normals, tangents, bitangents;
    if (rebuildNormals) normals.resize(v.size(), glm::vec3(0));
    if (rebuildTangents) {
        tangents.resize(v.size(), glm::vec3(0));
        bitangents.resize(v.size(), glm::vec3(0));
    }
    if (rebuildNormals || rebuildTangents) {
        for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
            auto a = mesh.indices[i], b = mesh.indices[i+1], c = mesh.indices[i+2];
            glm::vec3 e = v[b].position - v[a].position, f = v[c].position - v[a].position;
            if (rebuildNormals) {
                auto area = glm::cross(e, f);
                for (auto id : {a, b, c}) normals[p.weld[id]] += area;
            }
            if (rebuildTangents) {
                auto u = v[b].uv - v[a].uv, w = v[c].uv - v[a].uv;
                float det = u.x * w.y - u.y * w.x;
                if (std::abs(det) > 1.e-12f) {
                    auto t = (w.y * e - u.y * f) / det;
                    auto bit = (u.x * f - w.x * e) / det;
                    for (auto id : {a, b, c}) {
                        tangents[id] += t;
                        bitangents[id] += bit;
                    }
                }
            }
        }
    }
    for (unsigned i = 0; i < v.size(); ++i) {
        auto& vertex = v[i];
        auto n = unit(rebuildNormals ? normals[p.weld[i]] : vertex.normal);
        auto t = rebuildTangents ? tangents[i] : glm::vec3(vertex.tangent);
        // Cross twice to remove N without subtracting nearly parallel vectors.
        t = glm::cross(glm::cross(n, t), n);
        // A collapsed UV chart (or an untextured mesh) has no preferred U axis.
        if (rebuildTangents && glm::dot(t, t) < 1.e-16f)
            t = glm::cross(std::abs(n.x) < .8f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0), n);
        t = unit(t);
        float sign = rebuildTangents ? (glm::dot(glm::cross(n, t), bitangents[i]) < 0 ? -1.f : 1.f)
                                     : vertex.tangent.w;
        vertex.normal = n;
        vertex.tangent = {t, sign};
    }
}

// A skin always uses the welded frame of the morphed bind geometry. UV
// splits retain their own tangent while sharing the same geometric normal.
Mesh morph(const GltfPrimitive& p, std::span<const float> morphWeights, bool skin) {
    if (morphWeights.size() != p.targets.size()) throw std::invalid_argument("incorrect morph weight count");
    Mesh mesh;
    mesh.vertices = p.vertices;
    mesh.indices = p.indices;
    bool rebuildNormals = !p.hasNormals || skin;
    bool rebuildTangents = !p.hasTangents || skin;
    for (unsigned i = 0; i < morphWeights.size(); ++i) {
        auto weight = morphWeights[i];
        if (!std::isfinite(weight)) throw std::invalid_argument("non-finite morph weight");
        if (weight == 0.f) continue;
        auto& target = p.targets[i];
        apply(mesh.vertices, &Vertex::position, target.positions, weight);
        rebuildTangents = true;
        rebuildNormals |= target.normals.values.empty();
        if (!rebuildNormals) apply(mesh.vertices, &Vertex::normal, target.normals, weight);
    }
    frames(mesh, p, rebuildNormals, rebuildTangents);
    return mesh;
}
} // namespace

Mesh bindGltf(const GltfPrimitive& p, std::span<const float> morphWeights, unsigned jointCount) {
    auto mesh = morph(p, morphWeights, p.jointCount != 0);
    if (p.jointCount) {
        mesh.jointCount = jointCount;
        mesh.skin.reserve(mesh.vertices.size());
        for (std::size_t i = 0; i < mesh.vertices.size(); ++i)
            mesh.skin.push_back({glm::u16vec4(p.joints[i]), p.weights[i]});
    }
    mesh.finalize();
    return mesh;
}

Mesh evaluateGltf(const GltfPrimitive& p, std::span<const float> morphWeights,
                  std::span<const glm::mat4> jointMatrices) {
    if (!jointMatrices.empty() && jointMatrices.size() < p.jointCount)
        throw std::invalid_argument("missing skin matrix");
    const bool skin = p.jointCount && !jointMatrices.empty();
    auto mesh = morph(p, morphWeights, skin);
    if (skin) {
        for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
            auto& v = mesh.vertices[i];
            const auto j = p.joints[i];
            const auto w = p.weights[i];
            const auto blend = w.x * jointMatrices[j.x] + w.y * jointMatrices[j.y] +
                               w.z * jointMatrices[j.z] + w.w * jointMatrices[j.w];
            const glm::mat3 basis(blend);
            v.position = glm::vec3(blend * glm::vec4(v.position, 1.f));
            v.normal = unit(glm::transpose(glm::inverse(basis)) * v.normal);
            v.tangent = {unit(basis * glm::vec3(v.tangent)), v.tangent.w * glm::sign(glm::determinant(basis))};
        }
    }
    mesh.finalize();
    return mesh;
}
} // namespace omg

#pragma once
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <string_view>
#include <filesystem>
#include <fstream>
#include <glm/vec3.hpp>
#include <json-c/json.h>
#include <memory>
#include <span>
#include <stdexcept>
#include <vector>

namespace omg::glb {
using Json = json_object*; // Borrowed from the root for the duration of the import.
using Bytes = std::span<const std::uint8_t>;

[[noreturn]] inline void fail(const std::string& message) {
    throw std::runtime_error("GLB: " + message);
}
inline void require(bool condition, const char* message) {
    if (!condition) fail(message);
}

inline Json member(Json obj, const char* name) {
    require(json_object_is_type(obj, json_type_object), "expected object");
    Json value{};
    if (!json_object_object_get_ex(obj, name, &value)) return nullptr;
    if (!value) fail(std::string("null field ") + name);
    return value;
}
inline Json field(Json obj, const char* name) {
    if (auto value = member(obj, name)) return value;
    fail(std::string("missing field ") + name);
}
inline std::size_t length(Json array) {
    require(json_object_is_type(array, json_type_array), "expected array");
    return json_object_array_length(array);
}
inline Json item(Json array, std::size_t index) {
    require(index < length(array), "array index out of range");
    auto value = json_object_array_get_idx(array, index);
    require(value, "null array entry");
    return value;
}
inline std::string_view stringValue(Json value) {
    require(json_object_is_type(value, json_type_string), "expected string");
    return {json_object_get_string(value), static_cast<std::size_t>(json_object_get_string_len(value))};
}
inline unsigned number(Json value) {
    require(json_object_is_type(value, json_type_int), "expected integer");
    auto n = json_object_get_int64(value);
    require(n >= 0 && n <= UINT32_MAX, "out-of-range unsigned integer");
    return static_cast<unsigned>(n);
}
inline unsigned integer(Json obj, const char* key, unsigned defaultValue = 0) {
    if (auto v = member(obj, key)) return number(v);
    return defaultValue;
}
inline float scalar(Json value) {
    require(json_object_is_type(value, json_type_double) || json_object_is_type(value, json_type_int),
            "expected number");
    float x = static_cast<float>(json_object_get_double(value));
    require(std::isfinite(x), "non-finite number");
    return x;
}
inline glm::vec3 triple(Json array) {
    require(length(array) == 3, "expected vec3");
    return {scalar(item(array, 0)), scalar(item(array, 1)), scalar(item(array, 2))};
}
inline float factor(Json obj, const char* key, float defaultValue = 1.f) {
    if (auto value = member(obj, key)) return scalar(value);
    return defaultValue;
}
template<class T> T little(const std::uint8_t* p) {
    T value;
    std::memcpy(&value, p, sizeof(T));
    if constexpr (std::endian::native == std::endian::big) return std::byteswap(value);
    return value;
}
inline std::vector<std::uint8_t> readFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) fail("cannot open " + path.string());
    auto size = file.tellg();
    require(size >= 28 && size <= 128 * 1024 * 1024, "invalid or oversized file");
    std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
    if (!file.seekg(0).read(reinterpret_cast<char*>(data.data()), size)) fail("read failed");
    return data;
}
inline Bytes chunk(Bytes& data, unsigned expected) {
    require(data.size() >= 8 && little<std::uint32_t>(data.data() + 4) == expected,
            "expected JSON followed by BIN");
    auto size = little<std::uint32_t>(data.data());
    require(size && !(size % 4) && size <= data.size() - 8, "invalid chunk length");
    auto result = data.subspan(8, size);
    data = data.subspan(8 + size);
    return result;
}
inline auto parseJson(Bytes bytes) {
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
inline unsigned width(unsigned type) {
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
struct Accessors {
    Json root;
    Bytes bin;
    // Aggregate limits include repeated references to the same accessor.
    std::size_t remaining = 384u << 20;
    void charge(std::size_t count, std::size_t size) {
        require(count <= remaining / size, "decoded GLB exceeds budget");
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

};

template<class Decode>
inline auto read(const std::filesystem::path& path,Decode decode) {
    const auto file = readFile(path);
    require(little<std::uint32_t>(file.data()) == 0x46546c67 &&
            little<std::uint32_t>(file.data() + 4) == 2 &&
            little<std::uint32_t>(file.data() + 8) == file.size(), "invalid GLB header");
    Bytes data = Bytes(file).subspan(12);
    auto root = parseJson(chunk(data, 0x4e4f534a));
    auto bin = chunk(data, 0x004e4942);
    require(data.empty(), "unexpected trailing chunks");
    require(stringValue(field(field(root.get(), "asset"), "version")) == "2.0", "expected glTF 2.0");
    if (auto required = member(root.get(), "extensionsRequired"))
        require(!length(required), "unsupported required glTF extension");
    auto buffers = field(root.get(), "buffers");
    require(length(buffers) == 1, "expected one buffer");
    auto buffer = item(buffers, 0);
    unsigned size = number(field(buffer, "byteLength"));
    require(!member(buffer, "uri") && size <= bin.size() && bin.size() - size < 4,
            "invalid embedded buffer length or source");
    bin = bin.first(size);

    return decode(Accessors{root.get(),bin});
}
} // namespace omg::glb

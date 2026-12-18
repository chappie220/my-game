#include "engine/resources/gltf_character.hpp"

#include <array>
#include <algorithm>
#include <bit>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <random>
#include <source_location>

namespace {
using namespace omg;
using Data = std::vector<std::uint8_t>;

void check(bool valid, std::source_location line = std::source_location::current()) {
    if (!valid) throw std::runtime_error("GLB test failed on line " + std::to_string(line.line()));
}
template<class F> void rejected(F action, std::source_location line = std::source_location::current()) {
    try {
        action();
    } catch (const std::exception&) {
        return;
    }
    check(false, line);
}
void word(Data& data, std::uint32_t value) {
    for (unsigned i = 0; i < 32; i += 8) data.push_back(static_cast<std::uint8_t>(value >> i));
}
void vec(Data& data, glm::vec3 value) {
    for (unsigned i = 0; i < 3; ++i) word(data, std::bit_cast<std::uint32_t>(value[i]));
}

// Two perpendicular triangles share positions across a UV split. All
// vertices are blended between two joints. The PNG pixel is (100,150,90,51).
Data payload() {
    Data bytes;
    const glm::vec3 points[]{{0,0,0}, {1,0,0}, {0,1,0}, {0,0,0}, {0,1,0}, {0,0,1}};
    for (unsigned i = 0; i < 6; ++i) {
        vec(bytes, points[i]);
        word(bytes, i % 3 == 1 ? 65535 : (i % 3 == 2 ? 0xffff0000 : 0));
        bytes.insert(bytes.end(), {128,64,0,255, 0,1,0,0, 128,127,0,0, 0,0,0,0});
    }
    bytes.insert(bytes.end(), {0,0,1,0,2,0,3,0,4,0,5,0});
    word(bytes, 1);
    vec(bytes, {0,0,1});
    bytes.insert(bytes.end(), {
        137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,1,0,0,0,1,8,6,0,0,0,31,21,196,137,
        0,0,0,13,73,68,65,84,120,156,99,72,153,22,101,12,0,4,62,1,136,166,207,147,141,
        0,0,0,0,73,69,78,68,174,66,96,130,0,0
    });
    for (unsigned i = 0; i < 6; ++i) vec(bytes, i < 3 ? glm::vec3(0,0,1) : glm::vec3(1,0,0));
    for (unsigned i = 0; i < 6; ++i) {
        vec(bytes, i < 3 ? glm::vec3(1,0,0) : glm::vec3(0,1,0));
        word(bytes, std::bit_cast<std::uint32_t>(-1.f));
    }
    check(bytes.size() == 460);
    return bytes;
}
constexpr const char* json = R"({
 "asset":{"version":"2.0"},"buffers":[{"byteLength":460}],
 "bufferViews":[
  {"buffer":0,"byteLength":192,"byteStride":32},
  {"buffer":0,"byteOffset":192,"byteLength":12},
  {"buffer":0,"byteOffset":204,"byteLength":4},
  {"buffer":0,"byteOffset":208,"byteLength":12},
  {"buffer":0,"byteOffset":220,"byteLength":70},
  {"buffer":0,"byteOffset":292,"byteLength":72},
  {"buffer":0,"byteOffset":364,"byteLength":96}],
 "accessors":[
  {"bufferView":0,"componentType":5126,"type":"VEC3","count":6,"min":[0,0,0],"max":[1,1,1]},
  {"bufferView":0,"componentType":5123,"type":"VEC2","count":6,"normalized":true,"byteOffset":12},
  {"bufferView":0,"componentType":5121,"type":"VEC4","count":6,"normalized":true,"byteOffset":16},
  {"bufferView":0,"componentType":5121,"type":"VEC4","count":6,"byteOffset":20},
  {"bufferView":0,"componentType":5121,"type":"VEC4","count":6,"normalized":true,"byteOffset":24},
  {"bufferView":1,"componentType":5123,"type":"SCALAR","count":6},
  {"componentType":5126,"type":"VEC3","count":6,"min":[0,0,0],"max":[0,0,1],
   "sparse":{"count":1,"indices":{"bufferView":2,"componentType":5123},"values":{"bufferView":3}}},
  {"bufferView":5,"componentType":5126,"type":"VEC3","count":6},
  {"bufferView":6,"componentType":5126,"type":"VEC4","count":6}],
 "images":[{"bufferView":4,"mimeType":"image/png"}],"textures":[{"source":0}],
 "materials":[{"extras":{"surfaceTag":6,"group":"hair0"},"alphaMode":"MASK","alphaCutoff":0.25,
    "pbrMetallicRoughness":{"baseColorFactor":[1,0.5,0.75,0.5],"metallicFactor":0.2,
     "roughnessFactor":0.7,"baseColorTexture":{"index":0},"metallicRoughnessTexture":{"index":0}},
    "normalTexture":{"index":0,"scale":0.4},"occlusionTexture":{"index":0}}],
 "nodes":[{"translation":[0,0,0]},{"translation":[0,1,0]},{"mesh":0,"skin":0},{"children":[0,1]}],
 "skins":[{"skeleton":3,"joints":[0,1],"extras":{"jointMorphs":{"bend":[[0,0,0],[0,0,0.25]]}}}],
 "meshes":[{"extras":{"targetNames":["bend","grow"]},"primitives":[{
    "attributes":{"POSITION":0,"TEXCOORD_0":1,"COLOR_0":2,"JOINTS_0":3,"WEIGHTS_0":4,"NORMAL":7,"TANGENT":8},
    "indices":5,"material":0,"targets":[{"POSITION":6},{"POSITION":0,"NORMAL":0}]}]}]
})";
Data glb(std::string source = json, const Data& bin = payload()) {
    while (source.size() % 4) source += ' ';
    Data out;
    word(out, 0x46546c67);
    word(out, 2);
    word(out, static_cast<unsigned>(28 + source.size() + bin.size()));
    word(out, static_cast<unsigned>(source.size()));
    word(out, 0x4e4f534a);
    out.insert(out.end(), source.begin(), source.end());
    word(out, static_cast<unsigned>(bin.size()));
    word(out, 0x004e4942);
    out.insert(out.end(), bin.begin(), bin.end());
    return out;
}
struct Fixture {
    std::filesystem::path folder = std::filesystem::temp_directory_path() /
                                   ("omg-glb-" + std::to_string(std::random_device{}()));
    std::filesystem::path path = folder / "test.glb";
    Fixture() { check(std::filesystem::create_directory(folder)); }
    ~Fixture() {
        std::error_code ec;
        std::filesystem::remove(path, ec);
        std::filesystem::remove(folder, ec);
    }
    GltfCharacter load(const Data& file) const {
        {
            std::ofstream output(path, std::ios::binary);
            check(bool(output.write(reinterpret_cast<const char*>(file.data()), file.size())));
        }
        return loadGltfCharacter(path);
    }
};
void positive(const Fixture& f) {
    auto asset = f.load(glb());
    check(asset.primitives.size() == 1 && asset.jointOrigins.at(1).y == 1);
    check(asset.jointMorphs.at("bend").at(1).z == .25f);
    const auto& p = asset.primitives.front();
    check(p.group == "hair0" && p.surfaceTag == 6 && p.targetNames.at(1) == "grow");
    check(p.targets.at(0).positions.values.size() == 1 && p.vertices[1].uv.x == 1.f);
    check(p.vertices[0].albedo.r == 128.f/255 && p.vertices[0].tangent.w == -1.f);
    auto feathered = payload();
    feathered[19] = 83; // First normalized COLOR_0 alpha.
    auto card = f.load(glb(json, feathered));
    check(card.primitives[0].vertices[0].metalRough.x == 83.f/255);
    auto& m = p.material;
    check(m.albedoMap && m.normalMap && m.ormMap == m.normalMap);
    check(m.albedoMap->srgb && !m.normalMap->srgb && m.albedoMap->clamp && m.normalMap->clamp);
    check(m.albedoMap->rgba == Data({100,150,90,26}) && m.ormMap->rgba[3] == 51);
    check(m.roughness == .7f && m.metallic == .2f && m.alphaCutoff == .25f &&
          m.normalScale == .4f && m.baseColor == glm::vec3(1,.5f,.75f));

    for (bool onlyAO : {false, true}) {
        std::string input = json;
        const std::string remove = onlyAO ? R"(,"metallicRoughnessTexture":{"index":0})"
                                          : R"(,"occlusionTexture":{"index":0})";
        input.erase(input.find(remove), remove.size());
        const auto map = f.load(glb(input)).primitives.front().material.ormMap;
        check(map->rgba == (onlyAO ? Data{100,255,255,51} : Data{255,150,90,51}));
    }
    auto grown = evaluateGltf(p, std::array{0.f,.5f});
    check(grown.vertices[1].position.x == 1.5f && grown.vertices[1].normal.x > .4f);
    std::array matrices{glm::mat4(1.f), glm::mat4(1.f)};
    matrices[1][3].y = 1;
    auto deformed = evaluateGltf(p, std::array{.5f,.25f}, matrices);
    auto& v = deformed.vertices;
    check(glm::distance(v[1].position, glm::vec3(1.25f,127.f/255,.5f)) < 1.e-6f);
    check(v[0].normal == v[3].normal && v[0].normal.x > .4f && v[0].normal.z > .8f);
    for (auto& vertex : v) {
        auto t = glm::vec3(vertex.tangent);
        check(std::abs(glm::dot(vertex.normal, t)) < 1.e-5f && std::abs(glm::length(t)-1.f) < 1.e-5f);
    }
    rejected([&]{ evaluateGltf(p, std::array{1.f}); });
    rejected([&]{ evaluateGltf(p, std::array{0.f,0.f}, std::span(matrices).first(1)); });
    rejected([&]{ evaluateGltf(p, std::array{0.f, std::numeric_limits<float>::infinity()}); });
}
void precision(const Fixture& f) {
    // Straight RGBA16 pixel (32768,32769,1000,1337). The low alpha exposes
    // accidental premultiplication, and R/G differ by just one source LSB.
    auto bin = payload();
    bin.insert(bin.end(), {
        137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,1,0,0,0,1,16,6,0,0,0,79,133,24,202,
        0,0,0,17,73,68,65,84,120,156,99,104,96,104,96,100,126,193,106,9,0,10,21,2,43,199,36,20,51,
        0,0,0,0,73,69,78,68,174,66,96,130,0,0
    });
    std::string input = json;
    input.replace(input.find("460"), 3, "536");
    input.insert(input.find("],", input.find("bufferViews")),
                 R"(,{"buffer":0,"byteOffset":460,"byteLength":74})");
    input.insert(input.find("],", input.find("images")), R"(,{"bufferView":7,"mimeType":"image/png"})");
    input.insert(input.find("],", input.find("textures")), R"(,{"source":1})");
    auto high = [&](const char* role) {
        input[input.find('0', input.find(role))] = '1';
    };
    high("baseColorTexture");
    high("normalTexture");
    high("occlusionTexture");
    auto mixed = f.load(glb(input, bin)).primitives.front().material;
    const auto& orm = mixed.ormMap->rgba32f;
    check(orm.size()==4 && orm[0]==32768.f/65535 && orm[1]==150.f/255 && orm[3]==51.f/255);
    high("metallicRoughnessTexture");
    auto m = f.load(glb(input, bin)).primitives.front().material;
    check(m.ormMap == m.normalMap && m.normalMap->bytes().size()==16);
    const auto& raw = m.normalMap->rgba32f;
    check(raw[0]==32768.f/65535 && raw[1]==32769.f/65535 && raw[2]==1000.f/65535 && raw[3]==1337.f/65535);
    const auto& linear = m.albedoMap->rgba32f;
    check(linear.size()==4 && std::abs(linear[0]-.21404820f)<1.e-6f &&
          std::abs(linear[1]-.21406233f)<1.e-6f && std::abs(linear[2]-.00118104f)<1.e-7f);
    check(linear[3]==.5f*raw[3]);
    bin[460+44] ^= 1;
    rejected([&]{ f.load(glb(input, bin)); });
}
void negative(const Fixture& f) {
    rejected([&]{ loadGltfCharacter(f.path); });
    auto bytes = glb();
    for (std::size_t offset : std::array<std::size_t, 7>{0,4,8,12,16,bytes.size()-468,bytes.size()-464}) {
        auto file = bytes;
        file[offset] ^= 1;
        rejected([&]{ f.load(file); });
    }
    for (unsigned offset : {3,20,24,192,204,220}) {
        auto bin = payload();
        bin[offset] = offset == 24 ? 0 : 255;
        if (offset == 3) bin[2] = 255;
        rejected([&]{ f.load(glb(json, bin)); });
    }
    auto corrupt = [&](const std::string& from, const std::string& to) {
        std::string text = json;
        text.replace(text.find(from), from.size(), to);
        rejected([&]{ f.load(glb(text)); });
    };
    corrupt("{", "!");
    corrupt("192", "4294967295");
    corrupt("Stride\":32", "Stride\":8");
    corrupt("count\":6", "count\":4294967295");
    corrupt("WEIGHTS_0", "WEIGHTS_1");
    corrupt("POSITION\":0", "POSITION\":88");
    corrupt("surfaceTag\":6", "surfaceTag\":9");
    corrupt("baseColorTexture\":{\"index\":0", "baseColorTexture\":{\"index\":9");
    corrupt("grow", "bend");
    corrupt(R"("children":[0,1])", R"("children":[1,1])");
    corrupt("0,0,0.25", "0,0");
    corrupt("MASK", "BLEND");
    corrupt("mesh\":0", "mesh\":1");
    corrupt("skin\":0", "skin\":0,\"scale\":[2,1,1]");
    corrupt("Length\":70", "Length\":67");
    auto collapsed = payload();
    collapsed[194] = 0;
    rejected([&]{ f.load(glb(json, collapsed)); });
}
void baked(const std::filesystem::path& path) {
    auto asset = loadGltfCharacter(path);
    // Both wrists and all 30 phalanges must actually influence the skin.
    check(asset.jointOrigins.size()==45);
    const auto skin=std::ranges::find(asset.primitives,"skin",&GltfPrimitive::group);
    check(skin!=asset.primitives.end() && skin->jointCount==45);
    std::array<unsigned,45> influenced{};
    unsigned blended=0;
    for(std::size_t i=0;i<skin->joints.size();++i) {
        const auto joint=skin->joints[i][0];
        if(joint<13) continue;
        ++influenced[joint];
        if(skin->weights[i][1]>.05f) ++blended;
    }
    for(unsigned j=13;j<45;++j) check(influenced[j]>0);
    check(blended>100);
    for(unsigned wrist:{13u,29u}) {
        for(unsigned digit=0;digit<5;++digit) {
            const unsigned root=wrist+1+digit*3;
            for(unsigned k=1;k<3;++k) {
                const auto length=glm::distance(asset.jointOrigins[root+k-1],asset.jointOrigins[root+k]);
                check(length>.01f && length<.06f);
            }
        }
        check(glm::length(asset.jointMorphs.at("height")[wrist])>.01f);
    }
    std::size_t triangles{};
    for (auto& primitive : asset.primitives) {
        std::vector<float> weights(primitive.targets.size(), .1f);
        auto mesh = evaluateGltf(primitive, weights);
        triangles += mesh.indices.size() / 3;
    }
    std::cout << asset.primitives.size() << " primitives, " << triangles << " triangles across all styles\n";
}
} // namespace

int main(int argc, char** argv) {
    Fixture fixture;
    negative(fixture);
    positive(fixture);
    precision(fixture);
    if (argc == 2) baked(argv[1]);
}

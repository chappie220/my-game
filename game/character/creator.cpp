#include "creator.hpp"

#include <algorithm>
#include <cassert>
#include <cstdlib>
#include <stdexcept>

namespace omg::character {
namespace {
using V = std::array<float,3>;
struct Tone { const char* name; V color; };
constexpr Tone skins[]{
    {"Warm Ivory",{.63f,.354f,.242f}}, {"Porcelain",{.78f,.49f,.38f}},
    {"Peach",{.67f,.37f,.29f}}, {"Olive",{.46f,.272f,.14f}},
    {"Golden Tan",{.385f,.183f,.091f}}, {"Chestnut",{.26f,.109f,.055f}},
    {"Umber",{.156f,.062f,.035f}}, {"Deep Brown",{.084f,.034f,.021f}}
};
constexpr Tone hairTones[]{
    {"Espresso",{.038f,.019f,.013f}}, {"Black",{.012f,.010f,.012f}},
    {"Chestnut",{.136f,.054f,.024f}}, {"Auburn",{.20f,.055f,.022f}},
    {"Honey Blond",{.42f,.239f,.094f}}, {"Ash Blond",{.48f,.356f,.218f}},
    {"Dark Brown",{.075f,.034f,.022f}}, {"Silver",{.38f,.36f,.34f}}
};
constexpr Tone irises[]{
    {"Dark Brown",{.112f,.049f,.022f}}, {"Amber",{.31f,.145f,.037f}},
    {"Hazel",{.157f,.133f,.053f}}, {"Green",{.085f,.173f,.107f}},
    {"Blue",{.065f,.156f,.25f}}, {"Grey",{.148f,.184f,.201f}}
};
constexpr Tone fabric[]{
    {"Petrol",{.043f,.145f,.17f}}, {"Merlot",{.221f,.051f,.045f}},
    {"Sage",{.146f,.197f,.116f}}, {"Sand",{.55f,.416f,.256f}},
    {"Indigo",{.053f,.074f,.136f}}, {"Graphite",{.058f,.063f,.073f}}
};
constexpr const char* styles[]{"Short Crop","Side Part","Layered Bob","Long Waves","Low Ponytail","Buzz Cut"};
constexpr const char* beards[]{"None","Light Stubble","Short Beard","Full Beard"};
constexpr const char* categories[]{"Face","Features","Hair / Skin","Body / Style"};
struct Control {
    Category tab;
    const char* name;
    int options{};
};
constexpr Control controls[]{
    {Category::face,"Face width"}, {Category::face,"Jawline"}, {Category::face,"Chin"},
    {Category::face,"Cheekbones"}, {Category::face,"Brow ridge"},
    {Category::features,"Eye spacing"}, {Category::features,"Eye shape"},
    {Category::features,"Eye color",std::size(irises)}, {Category::features,"Eyebrows"},
    {Category::features,"Nose bridge"}, {Category::features,"Nose width"},
    {Category::features,"Lip fullness"}, {Category::features,"Mouth width"},
    {Category::hair_skin,"Hairstyle",std::size(styles)}, {Category::hair_skin,"Hair color",std::size(hairTones)},
    {Category::hair_skin,"Facial hair",std::size(beards)}, {Category::hair_skin,"Skin tone",std::size(skins)},
    {Category::body_style,"Height"}, {Category::body_style,"Build"}, {Category::body_style,"Shoulders"},
    {Category::body_style,"Top",std::size(fabric)}, {Category::body_style,"Trousers",std::size(fabric)},
    {Category::body_style,"Archetype"}, {Category::body_style,"Age"}
};
static_assert(std::size(controls)==unsigned(Field::count));
static_assert(std::size(categories)==unsigned(Category::count));
constexpr int trouserTone(int value) { return (value+5)%std::size(fabric); }
}
const char* category_label(Category c) noexcept { return categories[unsigned(c)]; }
Category category(Field f) noexcept { return controls[unsigned(f)].tab; }
const char* label(Field f) noexcept { return controls[unsigned(f)].name; }
int minimum(Field f) noexcept { return controls[unsigned(f)].options ? 0 : -10; }
int maximum(Field f) noexcept {
    const int n=controls[unsigned(f)].options;
    return n ? n-1 : 10;
}
std::string value_label(Field f,int value) {
    assert(value>=minimum(f) && value<=maximum(f));
    switch(f){
        case Field::eye_color: return irises[value].name;
        case Field::hair: return styles[value];
        case Field::hair_color: return hairTones[value].name;
        case Field::facial_hair: return beards[value];
        case Field::skin: return skins[value].name;
        case Field::top: return fabric[value].name;
        case Field::trousers: return fabric[trouserTone(value)].name;
        case Field::gender:
            if(value==0) return "Neutral";
            return (value<0?"Feminine ":"Masculine ")+std::to_string(10*std::abs(value))+"%";
        case Field::age:
            if(value==0) return "Young adult";
            return (value<0?"Younger ":"Older ")+std::to_string(std::abs(value));
        default: return (value>0?"+":"")+std::to_string(value);
    }
}
bool valid(const Profile& p) noexcept {
    for(unsigned i=0;i<p.values.size();++i){
        auto f=static_cast<Field>(i);
        if(p.values[i]<minimum(f) || p.values[i]>maximum(f)) return false;
    }
    return true;
}
void adjust(Profile& p,Field f,int delta) noexcept {
    auto& value=p.values[unsigned(f)];
    const auto sum=static_cast<long long>(value)+delta;
    const auto n=controls[unsigned(f)].options;
    value=n ? int((sum%n+n)%n) : int(std::clamp<long long>(sum,minimum(f),maximum(f)));
}
Profile randomize(std::uint64_t seed) noexcept {
    Profile p;
    for(unsigned i=0;i<p.values.size();++i){
        seed+=0x9e3779b97f4a7c15ULL;
        auto x=seed;
        x=(x^(x>>30))*0xbf58476d1ce4e5b9ULL;
        x=(x^(x>>27))*0x94d049bb133111ebULL;
        x^=x>>31;
        auto f=static_cast<Field>(i);
        p.values[i]=minimum(f)+int(x%unsigned(maximum(f)-minimum(f)+1));
    }
    return p;
}

std::array<float,3> tint(Field f,int value) {
    assert(value>=minimum(f) && value<=maximum(f));
    switch(f){
        case Field::eye_color: return irises[value].color;
        case Field::hair_color: return hairTones[value].color;
        case Field::skin: return skins[value].color;
        case Field::top: return fabric[value].color;
        case Field::trousers: return fabric[trouserTone(value)].color;
        default: throw std::logic_error("character field has no palette");
    }
}
} // namespace omg::character

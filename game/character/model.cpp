#include "game/character/model.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <glm/ext/quaternion_trigonometric.hpp>

namespace omg::character {
namespace {
using enum Field;
using glm::vec3;
using glm::mat4;

float weight(const Profile& profile, std::string_view name) {
    static constexpr std::pair<std::string_view,Field> controls[]{
        {"face_width",face_width},{"jaw",jaw},{"chin",chin},{"cheekbones",cheekbones},
        {"brow_ridge",brow_ridge},{"eye_spacing",eye_spacing},{"eye_shape",eye_shape},
        {"eyebrows",eyebrows},{"nose_bridge",nose_bridge},{"nose_width",nose_width},
        {"lip_fullness",lip_fullness},{"mouth_width",mouth_width},{"height",height},
        {"build",build},{"shoulders",shoulders},{"gender",gender},{"age",age}
    };
    for(auto [key,f]:controls) {
        if(key==name) {
            const float value=profile.values[unsigned(f)]*.1f;
            // Negative age values stay within the young adult range.
            return f==age && value<0 ? value*.22f : value;
        }
    }
    // Extra custom targets (e.g. expressions) are neutral in the creator.
    return 0.f;
}

// The original 13 body joints are followed by a wrist and 3 joints for each
// of thumb, index, middle, ring and little finger, first left then right.
constexpr unsigned bodyJoints=13, handJoints=16, fullRig=bodyJoints+2*handJoints;

vec3 jointAxis(vec3 a,vec3 b) {
    const auto axis=glm::cross(a,b);
    const auto length=glm::length(axis);
    if(!(length>0 && std::isfinite(length))) throw std::domain_error("degenerate hand joint axis");
    return axis/length;
}

// Forward kinematics in bind space. A joint centre follows the parent,
// while its orientation also includes its own rotation. This avoids
// forming T(p) R T(-p) and multiplying full 4x4 matrices for every pivot.
struct Rig {
    std::span<const vec3> bind;
    std::span<mat4> m;
    std::array<glm::quat,fullRig> rotations;

    void place(unsigned index,glm::quat orientation,vec3 centre) {
        rotations[index]=orientation;
        auto& joint=m[index];
        joint=glm::mat4_cast(orientation);
        joint[3]=glm::vec4(centre-glm::mat3(joint)*bind[index],1.f);
    }
    void root(unsigned index,glm::quat rotation,float pelvis) {
        place(index,rotation,bind[index]+vec3(0,pelvis,0));
    }
    void child(unsigned index,unsigned parent,glm::quat local) {
        const vec3 centre=vec3(m[parent]*glm::vec4(bind[index],1.f));
        place(index,rotations[parent]*local,centre);
    }
};

void poseHand(Rig& rig,unsigned elbow,
              unsigned wrist,float sign,float swing,float idle,const Pose& pose) {
    const auto bind=rig.bind;
    const auto origin=bind[wrist];
    const auto index=bind[wrist+4], little=bind[wrist+13];
    // Derive axes in morphed bind space. Both palms face inward, so only
    // the palm normal needs a handedness correction.
    const auto palm=-sign*jointAxis(index-origin,little-origin);
    const auto bend=jointAxis(bind[wrist+7]-origin,palm);
    // Let the wrist straighten at rest while retaining the finger cascade.
    const float flex=pose.seated?.14f:.07f+.06f*swing-idle*(.065f+.018f*sign);
    rig.child(wrist,elbow,glm::angleAxis(flex,bend));

    // Relaxed grip deepens towards the little finger. The thumb opposes
    // the fingers instead of rotating about their knuckle axis.
    constexpr float curl[]{.42f,.72f,.86f,1.f,1.06f};
    for(unsigned digit=0;digit<5;++digit) {
        const unsigned root=wrist+1+digit*3;
        const auto direction=bind[root+1]-bind[root];
        const auto axis=jointAxis(direction,digit==0?index-bind[root]:palm);
        const float grip=curl[digit]*(pose.seated?1.55f:1.f+.16f*pose.gait_weight+.08f*swing);
        const auto flexion=glm::angleAxis(.19f*grip,axis);
        rig.child(root,wrist,flexion);
        rig.child(root+1,root,glm::angleAxis(.36f*grip,axis));
        rig.child(root+2,root+1,flexion);
    }
}

// Wrist and finger angles depend only on grip (seat, stride and gait
// weight). Cache the exact relaxed chain relative to each elbow. Turning,
// IK and arm motion still move all 32 joints through their posed parents.
void bindHands(std::span<const vec3> bind,std::span<mat4> relaxed) {
    std::array<mat4,fullRig> local;
    Rig rig{bind,local,{}};
    for(unsigned side=0;side<2;++side) {
        const auto elbow=side==0?4u:9u;
        rig.root(elbow,glm::quat(1,0,0,0),0);
        poseHand(rig,elbow,bodyJoints+side*handJoints,side==0?1.f:-1.f,0,1,Pose{});
    }
    std::copy_n(local.begin()+bodyJoints,relaxed.size(),relaxed.begin());
}

void origins(const GltfCharacter& model,const Profile& profile,std::span<vec3> bind) {
    std::ranges::copy(model.jointOrigins,bind.begin());
    for(const auto& [name,deltas]:model.jointMorphs) {
        const float w=weight(profile,name);
        for(unsigned i=0;i<bind.size();++i) bind[i]+=w*deltas[i];
    }
}

void articulate(std::span<const vec3> bind,const Profile& profile,const Pose& pose,std::span<mat4> m,
                std::span<const mat4> relaxed={}) {
    if(bind.empty()) return;
    Rig rig{bind,m,{}};
    using glm::angleAxis;
    constexpr vec3 x{1,0,0},y{0,1,0},z{0,0,1};
    const float cycle=std::sin(pose.gait_phase);
    const float stride=cycle*pose.gait_weight;
    // The torso is one rigid channel from pelvis to clavicles. Lean from
    // the hips with both feet planted and counter-tilt at the neck.
    const float idle=pose.seated || bind.size()!=fullRig ? 0.f : 1.f-pose.gait_weight;
    auto torso=angleAxis(.021f*idle,z);
    // Keep the shoulders near the waterline as the legs trail behind.
    const float pelvis=pose.motion ? pose.motion->pelvis+.12f*pose.motion->swim : 0.f;
    if(pose.motion) {
        const auto& a=*pose.motion;
        const float lean=.47f*a.crouch+.52f*a.swim+.18f*a.climb-.13f*a.slide+.05f*a.air;
        torso=torso*angleAxis(lean,x)*angleAxis(.16f*a.turn,y);
    }
    rig.root(0,torso,pelvis);
    rig.child(1,0,angleAxis(-.034f*idle,z)*angleAxis(stride*.045f,y));
    const float headPitch=.013f*idle-(pose.motion?.42f*pose.motion->swim:0.f);
    rig.child(2,1,angleAxis(-.023f*stride,y)*angleAxis(headPitch,x));
    // Keep curled tips clear of denim as shoulder span, arm length and
    // thigh volume change. Preserve the body-only rig's original arm angles.
    const auto shape=[&](Field f) { return profile.values[unsigned(f)]*.1f; };
    const float armDrop=bind.size()==fullRig ?
        .44f+.114f*idle+std::min(.06f,.05f*shape(gender)+.04f*shape(shoulders)
                           +.02f*shape(height)-.02f*shape(build)) : .58f;
    for(unsigned i:{3u,8u}) {
        const float sign=i==3?1.f:-1.f;
        const float swing=sign*stride;
        const float lift=pose.gait_weight*std::max(0.f,sign*std::cos(pose.gait_phase));
        // The bind forearms already point forward. Retain more of that
        // flexion at rest to let the hands hang just ahead of the thighs.
        const float pitch=swing*.31f+idle*(.035f+.03f*sign);
        const float elbow=.49f-.18f*pose.gait_weight-idle*(.255f+.02f*sign);
        auto shoulder=angleAxis(pose.seated?-.65f:pitch,x)*angleAxis(-sign*(pose.seated?.73f:armDrop),z);
        if(pose.motion) {
            const auto& a=*pose.motion;
            const float pull=sign*cycle;
            shoulder=shoulder*angleAxis(-2.2f*a.climb-(1.84f+.66f*pull)*a.swim+.7f*sign*a.air,x)
                             *angleAxis(sign*(.17f*a.swim+.25f*a.air),z);
        }
        rig.child(i,0,shoulder);
        rig.child(i+1,i,angleAxis(pose.seated?-.38f:elbow,x)
            *angleAxis(-sign*(.10f-.032f*idle),z)*angleAxis(.14f*sign,y));
        if(bind.size()==fullRig) {
            const auto wrist=bodyJoints+(i==3?0:handJoints);
            if(!relaxed.empty() && !pose.seated && pose.gait_weight==0) {
                for(unsigned j=wrist;j<wrist+handJoints;++j)
                    m[j]=m[i+1]*relaxed[j-bodyJoints];
            } else {
                poseHand(rig,i+1,wrist,sign,swing,idle,pose);
            }
        }
        if(pose.motion) {
            const auto& leg=pose.motion->legs[i==3?0:1];
            rig.root(i+2,leg.hip,pelvis);
            rig.child(i+3,i+2,leg.knee);
            rig.child(i+4,i+3,leg.ankle);
            continue;
        }
        rig.root(i+2,angleAxis(pose.seated?-1.43f:-.41f*swing-.15f*lift,x)*angleAxis(-sign*.064f,z),0);
        rig.child(i+3,i+2,angleAxis(pose.seated?1.17f:.58f*lift,x));
        rig.child(i+4,i+3,angleAxis(pose.seated?.25f:.29f*swing-.2f*lift,x));
    }
}

vec3 palette(const Profile& p,Field f) {
    auto [r,g,b]=tint(f,p.values[unsigned(f)]);
    return {r,g,b};
}
void customize(Part& part,const Profile& p) {
    auto& multiplier=part.material.baseColor;
    if(part.group=="skin") multiplier*=glm::min(vec3(1),palette(p,skin)/vec3(.78f,.49f,.38f));
    if(part.group=="top") multiplier*=glm::min(vec3(1),palette(p,top)*1.42f);
    if(part.group=="trousers") multiplier*=glm::sqrt(palette(p,trousers));
    if(part.surfaceTag==6) multiplier*=glm::min(vec3(1),palette(p,hair_color)*2.2f);
    // Reserve [0,1] for single-pass strand masks. The double-pass
    // groom carries opacity in [2,3] along V, [4,5] along U, or [6,7]
    // for the short groom with a diffuse support beneath its glossy locks.
    if(part.surfaceTag==6 && part.material.alphaCutoff>0.f)
        for(auto& v:part.mesh.vertices) v.metalRough.x+=part.group=="brows"?4.f:part.group=="hair0"?6.f:2.f;
    if(part.group=="eyes" || part.group=="eye_occlusion" || part.group=="tearline") {
        const auto iris=glm::min(vec3(1),palette(p,eye_color)*vec3(4.6f,4.6f,4.6f));
        // Tint the iris after refraction, leaving the sclera untinted.
        for(auto& v:part.mesh.vertices) {
            // The wet layer has its own Fresnel profile. On the shell the
            // positive range encodes lost light at the aperture perimeter.
            if(part.group=="eye_occlusion") {
                v.metalRough.x=1.f-v.albedo.x;
                v.albedo=iris;
            } else {
                if(part.group=="tearline") v.metalRough.x=-.5f;
                v.albedo*=iris;
            }
        }
    }
}
}

Model::Model(const std::filesystem::path& overridePath) {
    const std::filesystem::path directory(OMG_CHARACTER_DIR);
    auto path=overridePath;
    if(path.empty()) {
        const auto custom=directory/"custom.glb";
        path=std::filesystem::exists(custom)?custom:directory/"human.glb";
    }
    asset=loadGltfCharacter(path);
    if(!asset.jointOrigins.empty() && asset.jointOrigins.size()!=bodyJoints &&
       asset.jointOrigins.size()!=fullRig)
        throw std::runtime_error("expected OMG 13- or 45-joint character rig");
    rigOrigins.resize(asset.jointOrigins.size());
    matrices.resize(rigOrigins.size());
    if(rigOrigins.size()==fullRig) relaxedHands.resize(2*handJoints);
    for(const auto& part:asset.primitives)
        if(part.jointCount && asset.jointOrigins.empty())
            throw std::runtime_error("missing character skin bind origins");
}

BindLegs Model::legs(const Profile& profile) const {
    assert(valid(profile));
    if(asset.jointOrigins.empty()) throw std::logic_error("leg animation requires a skinned model");
    std::vector<vec3> b(asset.jointOrigins.size());
    origins(asset,profile,b);
    return {{{b[5],b[6],b[7]},{b[10],b[11],b[12]}}};
}

std::span<const mat4> Model::joints(const Profile& profile,const Pose& pose) {
    assert(valid(profile));
    if(rigProfile!=profile) {
        origins(asset,profile,rigOrigins);
        if(!relaxedHands.empty()) bindHands(rigOrigins,relaxedHands);
        rigProfile=profile;
    }
    articulate(rigOrigins,profile,pose,matrices,relaxedHands);
    // Conjugate by the glTF-to-character basis R = R^-1, including translation.
    auto rotate=[](glm::vec4 v) { return glm::vec4(-v.x,v.z,v.y,v.w); };
    for(auto& m:matrices)
        m={-rotate(m[0]),rotate(m[2]),rotate(m[1]),rotate(m[3])};
    return matrices;
}

namespace {
enum class Geometry { Bind, Animated, Preview };
std::vector<Part> partsFor(const GltfCharacter& asset,const Profile& profile,
                           std::span<const mat4> matrices,Geometry mode) {
    const auto style="hair"+std::to_string(profile.values[unsigned(hair)]);
    const auto beard="beard"+std::to_string(profile.values[unsigned(facial_hair)]);
    std::vector<Part> parts;
    float floor=std::numeric_limits<float>::max();
    for(const auto& p:asset.primitives) {
        if((p.group.starts_with("hair") && p.group.size()==5 && p.group!=style) ||
           (p.group.starts_with("beard") && p.group.size()==6 && p.group!=beard)) continue;
        std::vector<float> mix(p.targets.size());
        for(unsigned i=0;i<p.targetNames.size();++i) mix[i]=weight(profile,p.targetNames[i]);
        auto geometry=mode==Geometry::Bind
            ? bindGltf(p,mix,unsigned(asset.jointOrigins.size())) : evaluateGltf(p,mix,matrices);
        auto& part=parts.emplace_back(std::move(geometry),p.material,p.group,p.surfaceTag);
        floor=std::min(floor,part.mesh.bounds.minimum.y);
        customize(part,profile);
    }
    if(parts.empty()) throw std::runtime_error("character has no geometry for selected style");
    // Animated feet are already relative to the simulation sole plane.
    // Recentering on the lowest vertex would erase steps and pelvis travel.
    if(mode!=Geometry::Preview) floor=0;
    // Right-handed glTF (+Y up, +Z facing viewer) to the Z-up walkable world.
    auto rotate=[](vec3 v){return vec3(-v.x,v.z,v.y);};
    for(auto& part:parts) {
        auto& b=part.mesh.bounds;
        for(auto& v:part.mesh.vertices) {
            v.position=rotate(v.position)-vec3(0,0,floor);
            v.normal=rotate(v.normal);
            v.tangent={rotate(vec3(v.tangent)),v.tangent.w};
        }
        b={{-b.maximum.x,b.minimum.z,b.minimum.y-floor},{-b.minimum.x,b.maximum.z,b.maximum.y-floor}};
    }
    return parts;
}

} // namespace

std::vector<Part> Model::bind(const Profile& profile) const {
    assert(valid(profile));
    return partsFor(asset,profile,{},Geometry::Bind);
}

std::vector<Part> Model::evaluate(const Profile& profile,Pose pose) const {
    assert(valid(profile));
    std::vector<vec3> b(asset.jointOrigins.size());
    std::vector<mat4> transforms(b.size());
    origins(asset,profile,b);
    articulate(b,profile,pose,transforms);
    return partsFor(asset,profile,transforms,pose.motion ? Geometry::Animated : Geometry::Preview);
}

std::vector<Part> mesh(const Profile& p,Pose pose) {
    static const Model standard(std::filesystem::path(OMG_CHARACTER_DIR)/"human.glb");
    return standard.evaluate(p,pose);
}
} // namespace omg::character

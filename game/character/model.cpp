#include "game/character/model.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <glm/ext/matrix_transform.hpp>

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

mat4 around(vec3 origin,float angle,vec3 axis) {
    return glm::translate(glm::rotate(glm::translate(mat4(1),origin),angle,axis),-origin);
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

void poseHand(std::span<mat4> m,std::span<const vec3> bind,unsigned elbow,
              unsigned wrist,float sign,float swing,float idle,const Pose& pose) {
    const auto origin=bind[wrist];
    const auto index=bind[wrist+4], little=bind[wrist+13];
    // Derive axes in morphed bind space. Both palms face inward, so only
    // the palm normal needs a handedness correction.
    const auto palm=-sign*jointAxis(index-origin,little-origin);
    const auto bend=jointAxis(bind[wrist+7]-origin,palm);
    // Let the wrist straighten at rest while retaining the finger cascade.
    const float flex=pose.seated?.14f:.07f+.06f*swing-idle*(.065f+.018f*sign);
    m[wrist]=m[elbow]*around(origin,flex,bend);

    // Relaxed grip deepens towards the little finger. The thumb opposes
    // the fingers instead of rotating about their knuckle axis.
    constexpr float curl[]{.42f,.72f,.86f,1.f,1.06f};
    constexpr float radians[]{.19f,.36f,.19f};
    for(unsigned digit=0;digit<5;++digit) {
        const unsigned root=wrist+1+digit*3;
        const auto direction=bind[root+1]-bind[root];
        const auto axis=jointAxis(direction,digit==0?index-bind[root]:palm);
        const float grip=curl[digit]*(pose.seated?1.55f:1.f+.16f*pose.gait_weight+.08f*swing);
        for(unsigned k=0;k<3;++k) {
            const unsigned joint=root+k;
            m[joint]=m[k==0?wrist:joint-1]*around(bind[joint],grip*radians[k],axis);
        }
    }
}

void origins(const GltfCharacter& model,const Profile& profile,std::span<vec3> bind) {
    std::ranges::copy(model.jointOrigins,bind.begin());
    for(const auto& [name,deltas]:model.jointMorphs) {
        const float w=weight(profile,name);
        for(unsigned i=0;i<bind.size();++i) bind[i]+=w*deltas[i];
    }
}

mat4 pivot(vec3 origin,glm::quat q) {
    return glm::translate(glm::translate(mat4(1),origin)*glm::mat4_cast(q),-origin);
}

void articulate(std::span<const vec3> bind,const Profile& profile,const Pose& pose,std::span<mat4> m) {
    if(bind.empty()) return;
    const vec3 x{1,0,0},y{0,1,0},z{0,0,1};
    const float stride=std::sin(pose.gait_phase)*pose.gait_weight;
    // The torso is one rigid channel from pelvis to clavicles. Lean from
    // the hips with both feet planted and counter-tilt at the neck.
    const float idle=pose.seated || bind.size()!=fullRig ? 0.f : 1.f-pose.gait_weight;
    m[0]=around(bind[0],.021f*idle,z);
    // Keep the shoulders near the waterline as the legs trail behind.
    const float pelvis=pose.motion ? pose.motion->pelvis+.12f*pose.motion->swim : 0.f;
    if(pose.motion) {
        const auto& a=*pose.motion;
        const float lean=.47f*a.crouch+.52f*a.swim+.18f*a.climb-.13f*a.slide+.05f*a.air;
        m[0]=glm::translate(mat4(1),y*pelvis)*m[0]*around(bind[0],lean,x)*around(bind[0],.16f*a.turn,y);
    }
    m[1]=m[0]*around(bind[1],-.034f*idle,z)*around(bind[1],stride*.045f,y);
    m[2]=m[1]*around(bind[2],-.023f*stride,y)*around(bind[2],.013f*idle,x);
    if(pose.motion) m[2]=m[2]*around(bind[2],-.42f*pose.motion->swim,x);
    // Keep curled tips clear of denim as shoulder span, arm length and
    // thigh volume change. Preserve the body-only rig's original arm angles.
    const float armDrop=bind.size()==fullRig ?
        .44f+.114f*idle+std::min(.06f,.05f*weight(profile,"gender")+.04f*weight(profile,"shoulders")
                           +.02f*weight(profile,"height")-.02f*weight(profile,"build")) : .58f;
    for(unsigned i:{3u,8u}) {
        const float sign=i==3?1.f:-1.f;
        const float swing=sign*stride;
        const float lift=pose.gait_weight*std::max(0.f,sign*std::cos(pose.gait_phase));
        // The bind forearms already point forward. Retain more of that
        // flexion at rest to let the hands hang just ahead of the thighs.
        const float pitch=swing*.31f+idle*(.035f+.03f*sign);
        const float elbow=.49f-.18f*pose.gait_weight-idle*(.255f+.02f*sign);
        m[i]=m[0]*around(bind[i],pose.seated?-.65f:pitch,x)
            *around(bind[i],-sign*(pose.seated?.73f:armDrop),z);
        if(pose.motion) {
            const auto& a=*pose.motion;
            const float pull=sign*std::sin(pose.gait_phase);
            m[i]=m[i]*around(bind[i],-2.2f*a.climb-(1.84f+.66f*pull)*a.swim+.7f*sign*a.air,x)
                     *around(bind[i],sign*(.17f*a.swim+.25f*a.air),z);
        }
        m[i+1]=m[i]*around(bind[i+1],pose.seated?-.38f:elbow,x)
            *around(bind[i+1],-sign*(.10f-.032f*idle),z)
            *around(bind[i+1],.14f*sign,y);
        if(bind.size()==fullRig)
            poseHand(m,bind,i+1,bodyJoints+(i==3?0:handJoints),sign,swing,idle,pose);
        if(pose.motion) {
            const auto& leg=pose.motion->legs[i==3?0:1];
            m[i+2]=glm::translate(mat4(1),y*pelvis)*pivot(bind[i+2],leg.hip);
            m[i+3]=m[i+2]*pivot(bind[i+3],leg.knee);
            m[i+4]=m[i+3]*pivot(bind[i+4],leg.ankle);
            continue;
        }
        m[i+2]=around(bind[i+2],pose.seated?-1.43f:-.41f*swing-.15f*lift,x)
            *around(bind[i+2],-sign*.064f,z);
        m[i+3]=m[i+2]*around(bind[i+3],pose.seated?1.17f:.58f*lift,x);
        m[i+4]=m[i+3]*around(bind[i+4],pose.seated?.25f:.29f*swing-.2f*lift,x);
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
        rigProfile=profile;
    }
    articulate(rigOrigins,profile,pose,matrices);
    // Conjugate by the glTF-to-character basis R = R^-1, including translation.
    constexpr mat4 R{{-1,0,0,0},{0,0,1,0},{0,1,0,0},{0,0,0,1}};
    for(auto& m:matrices) m=R*m*R;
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

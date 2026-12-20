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

void origins(const GltfCharacter& model,const Profile& profile,std::span<vec3> bind) {
    std::ranges::copy(model.jointOrigins,bind.begin());
    for(const auto& [name,deltas]:model.jointMorphs) {
        const float w=weight(profile,name);
        for(unsigned i=0;i<bind.size();++i) bind[i]+=w*deltas[i];
    }
}

// Convert glTF bind axes to the canonical model-space axes once per profile.
// Morph deltas move the centres of rotation, never the skin joint order.
void prepare(const GltfCharacter& asset, std::span<const vec3> bind, std::span<mat4> inverseBind) {
    const auto& lib=asset.library;
    std::vector<mat4> world(lib.nodes.size());
    for(unsigned i:lib.order) {
        const auto& node=lib.nodes[i];
        auto m=glm::mat4_cast(node.rest.rotation);
        for(unsigned k=0;k<3;++k) m[k]*=node.rest.scale[k];
        m[3]={node.rest.translation,1};
        world[i]=node.parent<0 ? m : world[node.parent]*m;
    }
    for(unsigned j=0;j<bind.size();++j) {
        auto basis=world[lib.joints[j]];
        basis[3]={asset.jointOrigins[j]-bind[j],1};
        inverseBind[j]=basis*lib.inverseBindMatrices[j];
    }
}

// Preview callers supply a phase and blend weight instead of a live graph.
animation::LocalPose preview(const animation::MotionBank& bank,const Pose& pose) {
    using enum animation::Action;
    std::vector<animation::Transform> scratch(bank.workspace());
    const float phase=pose.gait_phase/glm::two_pi<float>();
    if(pose.seated) return bank.pose(seated,0,scratch);
    auto local=bank.pose(idle,phase,scratch);
    if(pose.gait_weight>0) animation::blend(local,bank.pose(walk,phase,scratch),pose.gait_weight);
    if(pose.motion) {
        const auto& motion=*pose.motion;
        auto mix=[&](animation::Action action,float w) {
            if(w>0) animation::blend(local,bank.pose(action,phase,scratch),w);
        };
        mix(crouchIdle,motion.crouch);
        mix(swim,motion.swim);
        mix(mantle,motion.climb);
        mix(slide,motion.slide);
        mix(jump,motion.air);
        local[0].translation.y=motion.pelvis;
        for(unsigned i=0;i<2;++i) {
            const auto& q=motion.legs[i];
            const unsigned hip=5+5*i;
            local[hip].rotation=glm::conjugate(local[0].rotation)*q.hip;
            local[hip+1].rotation=q.knee;
            local[hip+2].rotation=q.ankle;
        }
    }
    return local;
}

void articulate(const animation::MotionBank& bank,std::span<const vec3> bind,const Profile& profile,
                const Pose& pose,std::span<const mat4> inverseBind,std::span<mat4> matrices) {
    animation::LocalPose sampled;
    const auto& local=pose.motion && pose.motion->sampled ? *pose.motion->sampled : (sampled=preview(bank,pose));
    // Fit the authored arm spacing to narrow shoulders and thicker clothing.
    auto shape=[&](Field f){return profile.values[unsigned(f)]*.1f;};
    const float correction=std::min(0.f,.05f*shape(gender)+.04f*shape(shoulders)
                                                 +.02f*shape(height)-.02f*shape(build));
    for(unsigned j=0;j<bind.size();++j) {
        const auto& t=local[j];
        auto q=t.rotation;
        if(correction<0 && (j==3 || j==8))
            q*=glm::angleAxis(j==3?-correction:correction,vec3(0,0,1));
        auto m=glm::mat4_cast(q);
        for(unsigned k=0;k<3;++k) m[k]*=t.scale[k];
        const auto p=animation::parent(j);
        m[3]={t.translation+(p<0?bind[j]:bind[j]-bind[p]),1};
        matrices[j]=p<0?m:matrices[p]*m;
    }
    for(unsigned j=0;j<bind.size();++j) matrices[j]*=inverseBind[j];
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
    if(!asset.jointOrigins.empty() && asset.jointOrigins.size()!=13 &&
       asset.jointOrigins.size()!=animation::jointCapacity)
        throw std::runtime_error("expected OMG 13- or 45-joint character rig");
    rigOrigins.resize(asset.jointOrigins.size());
    matrices.resize(rigOrigins.size());
    inverseBind.resize(rigOrigins.size());
    if(!rigOrigins.empty()) {
        for(unsigned j=0;j<rigOrigins.size();++j)
            if(animation::jointIndex(asset.library.nodes[asset.library.joints[j]].name)!=j)
                throw std::runtime_error("unexpected OMG skin joint order");
        // The stock groom is head-rigid. Bind its hanging lengths to the
        // back below the nape so a diving head cannot drive them through
        // the chest. Preserve artist-painted multi-joint hair.
        for(auto& part:asset.primitives) {
            if(!part.group.starts_with("hair") || part.jointCount!=3) continue;
            const float neck=asset.jointOrigins[1].y, head=asset.jointOrigins[2].y;
            for(unsigned i=0;i<part.vertices.size();++i) {
                if(part.joints[i].x!=2 || part.weights[i].x!=1) continue;
                const auto point=part.vertices[i].position;
                const float back=1.f-glm::smoothstep(-.10f,.035f,point.z);
                const float w=glm::mix(1.f,glm::smoothstep(neck-.015f,head+.04f,point.y),back);
                part.joints[i]={2,0,0,0};
                part.weights[i]={w,1-w,0,0};
            }
        }
        bank.emplace(directory/"animations",asset.library);
    }
    for(const auto& part:asset.primitives)
        if(part.jointCount && asset.jointOrigins.empty())
            throw std::runtime_error("missing character skin bind origins");
}

animation::MotionBank defaultMotions() {
    static const auto directory=std::filesystem::path(OMG_CHARACTER_DIR)/"animations";
    static const animation::MotionBank bank=[] {
        auto target=animation::loadLibrary(directory/"locomotion.glb");
        target.clips.clear();
        return animation::MotionBank(directory,target);
    }();
    return bank;
}

animation::MotionBank Model::motions() const {return bank.value();}
animation::MotionBank Model::reloadMotions() {
    bank=animation::MotionBank(std::filesystem::path(OMG_CHARACTER_DIR)/"animations",asset.library);
    return *bank;
}

BindLegs Model::legs(const Profile& profile) const {
    assert(valid(profile));
    if(asset.jointOrigins.empty()) throw std::logic_error("leg animation requires a skinned model");
    std::vector<vec3> b(asset.jointOrigins.size());
    origins(asset,profile,b);
    return {{{b[5],b[6],b[7],b[0]},{b[10],b[11],b[12],b[0]}}};
}

std::span<const mat4> Model::joints(const Profile& profile,const Pose& pose) {
    assert(valid(profile));
    if(rigProfile!=profile) {
        origins(asset,profile,rigOrigins);
        prepare(asset,rigOrigins,inverseBind);
        rigProfile=profile;
    }
    if(bank) articulate(*bank,rigOrigins,profile,pose,inverseBind,matrices);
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
    if(bank) {
        std::vector<mat4> inverse(b.size());
        prepare(asset,b,inverse);
        articulate(*bank,b,profile,pose,inverse,transforms);
    }
    return partsFor(asset,profile,transforms,pose.motion ? Geometry::Animated : Geometry::Preview);
}

std::vector<Part> mesh(const Profile& p,Pose pose) {
    static const Model standard(std::filesystem::path(OMG_CHARACTER_DIR)/"human.glb");
    return standard.evaluate(p,pose);
}
} // namespace omg::character

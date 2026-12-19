#include "game/character/animation.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace omg::character {
namespace {
namespace r = physics::rigid;
using State = physics::LocomotionState;
using V = glm::vec3;
using D = glm::dvec3;
constexpr V up{0,1,0}, front{0,0,1};
constexpr float pi = std::numbers::pi_v<float>;

glm::quat align(V from, V to) {
    const auto a=glm::normalize(from), b=glm::normalize(to);
    const float w=1+glm::dot(a,b);
    if(w<1.e-6f) {
        const V other=std::abs(a.y)<.9f ? up : front;
        return glm::quat(0.f,glm::normalize(glm::cross(a,other)));
    }
    return glm::normalize(glm::quat(w,glm::cross(a,b)));
}

// Law of cosines in the sagittal bend plane. Project unreachable targets
// onto the limb's reachable shell, without stretching either segment.
LegRotations solve(const BindLeg& bind, float a, float b, float pelvis, V target, V normal) {
    const V toAnkle=target-bind.hip-up*pelvis;
    const float d=glm::length(toAnkle);
    const V axis=d>1.e-6f ? toAnkle/d : -up;
    const float reach=std::clamp(d,std::max(std::abs(a-b),1.e-6f),a+b);
    const float along=(reach*reach+a*a-b*b)/(2*reach);
    const V pole=std::abs(axis.z)<.999f ? front : up;
    const V bend=glm::normalize(pole-axis*glm::dot(pole,axis));
    const V thigh=axis*along+bend*std::sqrt(std::max(0.f,a*a-along*along));
    const auto hip=align(bind.knee-bind.hip,thigh);
    const auto shin=align(bind.ankle-bind.knee,axis*reach-thigh);
    return {hip,glm::conjugate(hip)*shin,glm::conjugate(shin)*align(up,normal)};
}

FootContact probe(const r::StaticView& scene, const physics::CharacterSnapshot& snap,
                  double alpha, D sole, D vertical) {
    const r::WorldRay ray{sole+.55*vertical,-vertical,1.1};
    const auto result=r::cast(scene,ray);
    if(std::holds_alternative<r::Pending>(result))
        return {FootProbe::pending};
    const auto* hit=std::get_if<r::Hit>(&result);
    const auto deck=snap.deck ? snap.deck->probe(ray,alpha) : std::nullopt;
    const bool onDeck=deck && (!hit || deck->distance<hit->distance);
    if(onDeck) hit=&*deck;
    if(!hit || std::abs(glm::dot(hit->normal,vertical))<.5)
        return {};
    FootContact contact{FootProbe::hit,hit->object,{},hit->point,V(hit->normal),hit->distance};
    if(glm::dot(contact.normal,V(vertical))<0) contact.normal=-contact.normal;
    if(onDeck) {
        const auto pose=snap.deck->sample(alpha);
        contact.body=snap.deck->state().handle;
        contact.localAnchor=glm::inverse(glm::dquat(pose.rotation))*(hit->point-pose.center);
    }
    return contact;
}

D anchor(const FootContact& foot,const physics::CharacterSnapshot& snap,double alpha) {
    if(!foot.body) return foot.localAnchor;
    const auto p=snap.deck->sample(alpha);
    return p.center+glm::dquat(p.rotation)*foot.localAnchor;
}
} // namespace

// Rounded neutral human.glb bind origins for callers without a loaded model.
CharacterAnimationDriver::CharacterAnimationDriver()
    : CharacterAnimationDriver(BindLegs{{
        {{.106177f,.920691f,-.023521f},{.149304f,.507508f,.010516f},{.186896f,.086953f,-.00461f}},
        {{-.106177f,.920691f,-.023521f},{-.149304f,.507508f,.010516f},{-.186896f,.086953f,-.00461f}}
    }}) {}

CharacterAnimationDriver::CharacterAnimationDriver(BindLegs bind) : bind_(bind) {
    for(unsigned i=0;i<2;++i) {
        const auto& leg=bind[i];
        thigh_[i]=glm::length(leg.knee-leg.hip);
        shin_[i]=glm::length(leg.ankle-leg.knee);
        if(!(thigh_[i]>1.e-5f && shin_[i]>1.e-5f && std::isfinite(thigh_[i]+shin_[i]) &&
             leg.ankle.y>0))
            throw std::invalid_argument("invalid leg bind geometry");
    }
    output_.pose.motion.emplace();
}

AnimationFrame CharacterAnimationDriver::update(const physics::CharacterSnapshot& snap,
                                                const r::StaticView& scene,double alpha,double dt) {
    if(!(dt>0 && std::isfinite(float(dt))))
        throw std::invalid_argument("invalid animation time step");
    const auto sample=snap.sample(alpha);
    const auto& p=snap.current;
    const glm::mat3 model{glm::cross(sample.up,sample.forward),sample.up,sample.forward};
    const auto local=glm::transpose(model);
    const auto state=snap.state;
    const bool walk=snap.support==physics::Support::grounded &&
                    (state==State::Grounded || state==State::Wading);
    auto& frame=output_;
    const bool fresh=lastTick_!=snap.tick;
    lastTick_=snap.tick;
    frame.jumped=fresh && snap.action==physics::Action::jumped;
    frame.landed=fresh && snap.landed;
    frame.completed=fresh && snap.action==physics::Action::completed;
    V speed=snap.velocity;
    V previous=snap.previous.forward;
    if(snap.deck) {
        const auto& b=snap.deck->state();
        speed-=b.velocity+glm::cross(b.spin,V(p.foot-b.current.center));
        previous=b.current.rotation*(glm::conjugate(b.previous.rotation)*previous);
    }
    speed-=p.up*glm::dot(p.up,speed);
    frame.speed=glm::length(speed);
    const float angle=std::atan2(glm::dot(p.up,glm::cross(previous,p.forward)),
                                 glm::dot(previous,p.forward));
    const float response=-std::expm1(-16.f*float(dt));
    auto blend=[&](float& value,float goal){ value+=(goal-value)*response; };
    blend(frame.turn,std::clamp(angle/(snap.fixedDelta*2*pi),-1.f,1.f));
    auto& pose=frame.pose;
    auto& motion=*pose.motion;
    motion.turn=frame.turn;
    blend(motion.crouch,p.stance==physics::Stance::crouching);
    blend(motion.swim,state==State::Swimming || state==State::Underwater);
    blend(motion.climb,state==State::Mantle || state==State::Vault);
    blend(motion.slide,state==State::Sliding);
    blend(motion.air,state==State::Airborne);
    blend(pose.gait_weight,walk ? std::min(1.f,frame.speed/.8f) : 0.f);
    constexpr float stride=.96f;
    if (p.foot!=snap.previous.foot && (walk || state==State::Swimming || state==State::Underwater)) {
        const float frequency = walk ? frame.speed/stride : .48f + frame.speed*.17f;
        pose.gait_phase=float(std::fmod(pose.gait_phase+dt*frequency*2*pi,2*pi));
    }

    const V travel=frame.speed>1.e-4f ? local*(speed/frame.speed) : front;
    std::array<V,2> goals,normals;
    float pelvis=-.34f*motion.crouch;
    for(unsigned i=0;i<2;++i) {
        const auto& leg=bind_[i];
        const float phase=pose.gait_phase+(i ? pi : 0.f);
        const float swing=std::max(0.f,std::cos(phase));
        const float lift=swing*swing*pose.gait_weight;
        const V step=travel*(stride*.25f*std::sin(phase)*pose.gait_weight);
        const V sole=V(leg.ankle.x,0,leg.ankle.z)+step;
        const float lead=i ? -1.f : 1.f;
        const V freeFoot=sole+up*(leg.ankle.y+.15f*lift+(.18f+.07f*lead)*motion.air+
                                  .2f*motion.climb+(.34f+.075f*std::sin(phase))*motion.swim)
                         +front*(.24f*lead*motion.air-.55f*motion.swim);
        auto& plant=plants_[i];
        const auto& old=plant.contact;
        const bool stance=swing==0 || pose.gait_weight<.05f;
        const bool keep=stance && old.locked && scene_==scene.scene() &&
                        (!old.body || (snap.deck && snap.deck->state().handle==*old.body));
        const D predicted=keep ? anchor(old,snap,alpha) : sample.foot+D(model*sole);
        auto contact=walk ? probe(scene,snap,alpha,predicted,D(sample.up)) : FootContact{};
        const bool valid=contact.status==FootProbe::hit;
        if(valid) {
            // IDs can survive a geometry replacement. Keep the old lock
            // only if the cast still confirms the same support point.
            if(keep && contact.supportId==old.supportId && contact.body==old.body &&
               glm::length(contact.localAnchor-old.localAnchor)<1.e-5)
                contact.localAnchor=old.localAnchor;
            const V normal=local*contact.normal;
            const V target=local*V(anchor(contact,snap,alpha)-sample.foot)+normal*leg.ankle.y;
            // Limit reacquisition after a gap, including a raised/lowered
            // support. Ordinary stance directly tracks the verified anchor.
            const bool acquiring=plant.acquiring || old.status!=FootProbe::hit ||
                                 (keep && old.localAnchor!=contact.localAnchor);
            const float distance=glm::length(target-plant.target);
            const float stepLimit=3.f*float(dt);
            const bool ease=acquiring && old.weight>0 && distance>stepLimit;
            plant.target=ease ? glm::mix(plant.target,target,stepLimit/distance) : target;
            plant.normal=normal;
            plant.acquiring=ease;
            contact.locked=stance;
        }
        const float desired=valid ? 1.f-glm::smoothstep(0.f,.85f,swing*pose.gait_weight) : 0.f;
        const float rate=12.f*float(dt);
        contact.weight=old.weight+std::clamp(desired-old.weight,-rate,rate);
        // Short coverage gaps fade the last solution. Retain its anchor
        // only for a future probe, never as evidence of a current hit.
        if(keep && contact.status==FootProbe::pending && contact.weight>0) {
            plant.contact.status=FootProbe::pending;
            plant.contact.weight=contact.weight;
        } else plant.contact=contact;
        frame.feet[i]=contact;
        goals[i]=glm::mix(freeFoot,plant.target,contact.weight);
        normals[i]=glm::normalize(glm::mix(up,plant.normal,contact.weight));
        // Lower the hips just enough for the more extended leg.
        const V delta=goals[i]-leg.hip;
        const float reach=thigh_[i]+shin_[i];
        const float vertical=std::sqrt(std::max(0.f,reach*reach-delta.x*delta.x-delta.z*delta.z));
        pelvis=std::min(pelvis,delta.y+vertical);
    }
    scene_=scene.scene();
    pelvis=std::max(-.45f,pelvis);
    if(pelvis<motion.pelvis) motion.pelvis=pelvis;
    else blend(motion.pelvis,pelvis);
    for(unsigned i=0;i<2;++i)
        motion.legs[i]=solve(bind_[i],thigh_[i],shin_[i],motion.pelvis,goals[i],normals[i]);
    return frame;
}
} // namespace omg::character

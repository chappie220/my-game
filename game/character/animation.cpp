#include "game/character/animation.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>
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
LegRotations solve(const BindLeg& bind, float a, float b, V toAnkle, V normal) {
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
        {{.106177f,.920691f,-.023521f},{.149304f,.507508f,.010516f},{.186896f,.086953f,-.00461f},{0,.928959f,-.014674f}},
        {{-.106177f,.920691f,-.023521f},{-.149304f,.507508f,.010516f},{-.186896f,.086953f,-.00461f},{0,.928959f,-.014674f}}
    }}) {}

CharacterAnimationDriver::CharacterAnimationDriver(BindLegs bind)
    : CharacterAnimationDriver(bind,defaultMotions()) {}
CharacterAnimationDriver::CharacterAnimationDriver(BindLegs bind, animation::MotionBank bank, animation::GraphConfig config)
    : graph_(std::move(bank),config), bind_(bind) {
    for(unsigned i=0;i<2;++i) {
        const auto& leg=bind[i];
        thigh_[i]=glm::length(leg.knee-leg.hip);
        shin_[i]=glm::length(leg.ankle-leg.knee);
        if(!(std::isfinite(glm::length(leg.pelvis)) && thigh_[i]>1.e-5f && shin_[i]>1.e-5f && std::isfinite(thigh_[i]+shin_[i]) &&
             leg.ankle.y>0))
            throw std::invalid_argument("invalid leg bind geometry");
    }
    output_.pose.motion.emplace();
}

AnimationFrame CharacterAnimationDriver::update(const physics::CharacterSnapshot& snap,
                                                const r::StaticView& scene,double alpha,double dt,
                                                std::optional<float> forwardSpace) {
    if(!(dt>0 && std::isfinite(float(dt))) || (forwardSpace && !(*forwardSpace>0 && std::isfinite(*forwardSpace))))
        throw std::invalid_argument("invalid animation time step or stride clearance");
    const auto sample=snap.sample(alpha);
    const auto& p=snap.current;
    const glm::mat3 model{glm::cross(sample.up,sample.forward),sample.up,sample.forward};
    const auto local=glm::transpose(model);
    const auto state=snap.state;
    const bool walk=snap.support==physics::Support::grounded &&
                    (state==State::Grounded || state==State::Wading);
    auto& frame=output_;
    const float previousSpeed=frame.speed;
    const bool first=!lastTick_;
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
    using Mode=animation::State;
    const auto mode=[&] {
        switch(state) {
        case State::Grounded: case State::Wading:
            return p.stance==physics::Stance::crouching ? Mode::crouch : Mode::ground;
        case State::Sliding: return Mode::slide;
        case State::Airborne: return glm::dot(snap.velocity,p.up)>0 ? Mode::jump : Mode::fall;
        case State::Swimming: return Mode::swim;
        case State::Underwater: return Mode::dive;
        case State::Mantle: return Mode::mantle;
        case State::Vault: return Mode::vault;
        }
        std::unreachable();
    }();
    auto& joints=motion.sampled.emplace(graph_.update(mode,frame.speed,float(dt)));
    pose.gait_phase=graph_.phase()*2*pi;
    auto& root=joints[0];
    std::array<V,2> hips;
    auto chains=bind_;
    float correction=0;
    for(unsigned i=0;i<2;++i) {
        auto& leg=chains[i];
        const auto index=5+i*5;
        auto& thigh=joints[index];
        const auto& shin=joints[index+1];
        const auto& foot=joints[index+2];
        // Forward kinematics first. The probe originates at the animated
        // sole, including heel lift, rather than at a generated stride.
        const V origin=leg.pelvis;
        hips[i]=origin+root.translation+root.rotation*(root.scale*(leg.hip-origin+thigh.translation));
        const float upperScale=root.scale.x*thigh.scale.x;
        const float lowerScale=upperScale*shin.scale.x;
        const V upper=upperScale*(leg.knee-leg.hip+shin.translation);
        const V lower=lowerScale*(leg.ankle-leg.knee+foot.translation);
        const float soleHeight=leg.ankle.y*lowerScale*foot.scale.y;
        leg.knee=leg.hip+upper;
        leg.ankle=leg.knee+lower;
        thigh_[i]=glm::length(upper);
        shin_[i]=glm::length(lower);
        // Finite translation keys can still interpolate through the parent
        // centre. There is no bend axis for a collapsed animated segment.
        if(!(thigh_[i]>1.e-5f && shin_[i]>1.e-5f && std::isfinite(thigh_[i]+shin_[i])))
            throw std::domain_error("collapsed animated leg");
        auto& q=motion.legs[i];
        q={root.rotation*thigh.rotation,shin.rotation,foot.rotation};
        V legVector=q.hip*(upper+q.knee*lower);
        if(walk && frame.speed>.05f) {
            // Steer the clip's actual sagittal stride toward the travel vector.
            // Keep the ankle's model-space orientation and authored knee flex.
            const V direction=local*(speed/frame.speed);
            V aimed=legVector+(direction-front)*legVector.z;
            // Reserve shoe length when approaching or pushing a solid load.
            if(forwardSpace) aimed.z=std::min(aimed.z,*forwardSpace-.23f-hips[i].z);
            if(glm::length(aimed)>1.e-5f && glm::length(legVector)>1.e-5f) {
                const auto footRotation=q.hip*q.knee*q.ankle;
                const auto change=align(legVector,aimed);
                legVector=change*legVector;
                q.hip=change*q.hip;
                q.ankle=glm::conjugate(q.hip*q.knee)*footRotation;
                thigh.rotation=glm::conjugate(root.rotation)*q.hip;
                joints[index+2].rotation=q.ankle;
            }
        }
        const V sole=hips[i]+legVector-(q.hip*q.knee*q.ankle)*up*soleHeight;
        const float phase=std::fmod(graph_.phase()+.5f*i,1.f);
        const bool stance=phase<graph_.stance() || frame.speed<.05f;
        auto& plant=plants_[i];
        const auto& old=plant.contact;
        // Let a trailing foot return under the body when braking to idle.
        const bool settling=frame.speed<.05f && (previousSpeed>=.05f || pose.gait_weight>.05f);
        const bool keep=stance && !settling && old.locked && scene_==scene.scene() &&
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
            const V target=local*V(anchor(contact,snap,alpha)-sample.foot)+normal*soleHeight;
            // Limit reacquisition after a gap, including a raised/lowered
            // support. Ordinary stance directly tracks the verified anchor.
            const bool acquiring=settling || plant.acquiring || old.status!=FootProbe::hit ||
                                 (keep && old.localAnchor!=contact.localAnchor);
            const float distance=glm::length(target-plant.target);
            const float stepLimit=3.f*float(dt);
            const bool ease=acquiring && old.weight>0 && distance>stepLimit;
            plant.target=ease ? glm::mix(plant.target,target,stepLimit/distance) : target;
            plant.normal=normal;
            plant.acquiring=ease;
            contact.locked=stance && !settling;
        }
        // Acquire the next contact just before touchdown. No lateral
        // anchoring in swing. The sampled clip owns the flight trajectory.
        const float release=1.f-glm::smoothstep(graph_.stance(),graph_.stance()+.055f,phase);
        const float desired=valid ? (stance ? 1.f : std::max(release,glm::smoothstep(.93f,1.f,phase))) : 0.f;
        // Toe-off belongs to the authored cycle. A fixed wall-clock fade
        // would drag a sprinting foot on the ground for half its swing.
        const bool following=valid && old.status==FootProbe::hit && !plant.acquiring && !stance;
        const float rate=12.f*float(dt);
        contact.weight=first || following ? desired : old.weight+std::clamp(desired-old.weight,-rate,rate);
        // Short coverage gaps fade the last solution. Retain its anchor
        // only for a future probe, never as evidence of a current hit.
        if(keep && contact.status==FootProbe::pending && contact.weight>0) {
            plant.contact.status=FootProbe::pending;
            plant.contact.weight=contact.weight;
        } else plant.contact=contact;
        frame.feet[i]=contact;
        if(contact.weight>0) {
            // Decouple the stance hip from the torso's yaw on this single-spine rig.
            // Translate in the parent's local frame so the palette and solver use
            // exactly the same pelvis-relative pivot.
            const V locked=leg.hip+root.translation;
            thigh.translation+=glm::conjugate(root.rotation)*(locked-hips[i])*contact.weight/root.scale;
            hips[i]=glm::mix(hips[i],locked,contact.weight);
            const V delta=plant.target-hips[i];
            const float reach=thigh_[i]+shin_[i];
            const float vertical=std::sqrt(std::max(0.f,reach*reach-delta.x*delta.x-delta.z*delta.z));
            correction=std::min(correction,(delta.y+vertical)*contact.weight);
        }
    }
    scene_=scene.scene();
    correction=std::max(-.45f,correction);
    if(correction<offset_) offset_=correction;
    else blend(offset_,correction);
    root.translation.y+=offset_;
    motion.pelvis=root.translation.y;
    for(unsigned i=0;i<2;++i) {
        const float w=frame.feet[i].weight;
        if(w==0 && frame.feet[i].status!=FootProbe::hit) continue;
        const auto& plant=plants_[i];
        auto& q=motion.legs[i];
        const auto& leg=chains[i];
        const V groundTarget=plant.target-hips[i]-offset_*up;
        if(w>0) {
            const auto solved=solve(leg,thigh_[i],shin_[i],groundTarget,plant.normal);
            q.hip=glm::slerp(q.hip,solved.hip,w);
            q.knee=glm::slerp(q.knee,solved.knee,w);
            q.ankle=glm::slerp(q.ankle,solved.ankle,w);
        }
        // Lowering the pelvis for the stance foot can put a swinging heel
        // below its own support. Lift only the penetrating part of the arc.
        if(w<1 && frame.feet[i].status==FootProbe::hit && !plant.acquiring) {
            const V ankle=q.hip*(leg.knee-leg.hip+q.knee*(leg.ankle-leg.knee));
            const auto orientation=q.hip*q.knee*q.ankle;
            const float tilt=glm::dot(orientation*front,plant.normal);
            const float lift=glm::dot(groundTarget-ankle,plant.normal)+std::max(.06f*tilt,-.16f*tilt);
            if(lift>0) {
                q=solve(leg,thigh_[i],shin_[i],ankle+plant.normal*lift,plant.normal);
                q.ankle=glm::conjugate(q.hip*q.knee)*orientation;
            }
        }
        const auto index=5+i*5;
        joints[index].rotation=glm::conjugate(root.rotation)*q.hip;
        joints[index+1].rotation=q.knee;
        joints[index+2].rotation=q.ankle;
    }
    return frame;
}
} // namespace omg::character

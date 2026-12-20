#include "game/character/animation.hpp"

#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <limits>
#include <vector>

namespace {
namespace c = omg::character;
namespace p = omg::physics;
namespace r = p::rigid;
using V = glm::vec3;
using D = glm::dvec3;
const D base(1.e7,-1.e7,1.e7);
constexpr double dt = 1./240;
enum class Course { flat, stairs, ramp, deck };

struct Track {
    r::StaticTable table{r::Grid{base-D(32),64,{1,1,1}},1};
    explicit Track(Course path) {
        std::vector<r::WorldTriangle> triangles;
        auto strip=[&](double x0,double h0,double x1,double h1) {
            const D a=base+D(x0,-12,h0), b=base+D(x1,-12,h1), y(0,24,0);
            triangles.push_back({a,b,b+y,triangles.size()+1});
            triangles.push_back({a,b+y,a+y,triangles.size()+1});
        };
        strip(-12,0,0,0);
        if(path==Course::stairs) {
            for(int n=0;n<20;++n) {
                strip(n*.28,n*.18,n*.28,(n+1)*.18);
                strip(n*.28,(n+1)*.18,(n+1)*.28,(n+1)*.18);
            }
            strip(5.6,3.6,12,3.6);
        } else strip(0,0,12,path==Course::ramp ? 4 : 0);
        r::PagePair pages(1);
        r::Command cmd=r::Mount{{0,1},r::cook({1,1},1,{base},triangles)};
        EXPECT_EQ(r::seal(pages,{1,1,{&cmd,1}}),r::Publish::accepted);
        EXPECT_EQ(r::commit(table,pages,1),r::Commit::applied);
    }
};

// Reconstruct the skinned sole from local joint rotations, independently
// of the driver's anchor or target. Measure in the moving body's space.
D sole(const c::BindLeg& leg,const c::MotionPose& motion,unsigned i,
       const p::CharacterSnapshot& snapshot,double alpha) {
    const auto& q=motion.legs[i];
    const V ankle=q.ankle*V(0,-leg.ankle.y,0);
    const V calf=q.knee*(leg.ankle-leg.knee+ankle);
    const V point=leg.hip+V(0,motion.pelvis,0)+q.hip*(leg.knee-leg.hip+calf);
    const auto pose=snapshot.sample(alpha);
    const D sim=pose.foot+D(glm::cross(pose.up,pose.forward)*point.x+pose.up*point.y+pose.forward*point.z);
    if(!snapshot.deck) return sim;
    const auto deck=snapshot.deck->sample(alpha);
    return glm::inverse(glm::dquat(deck.rotation))*(sim-deck.center);
}

TEST(CharacterPresentation, SolvedSolesLockOnTerrainAndTurningDeck) {
    c::Model model(OMG_TEST_CHARACTER_GLB);
    const auto legs=model.legs({});
    const r::Gravity gravity(V(0,0,-9.81f));
    for(auto path:{Course::flat,Course::stairs,Course::ramp,Course::deck}) {
        SCOPED_TRACE(int(path));
        Track track(path);
        const auto scene=track.table.view();
        c::CharacterAnimationDriver driver(legs);
        const bool riding=path==Course::deck;
        r::World world(1,{32,128,384,8},{base});
        if(riding)
            world.create({1,{{r::Box{{10,10,.2f}}}},{base+D(0,0,1)},{.2f,0,0},{0,0,.4f},r::Motion::kinematic});
        p::CharacterCoupling player(2,{base+D(-.6,0,riding ? 1.201 : .001)});
        std::array<std::optional<D>,2> touchdown;
        std::vector<double> error;
        for(unsigned tick=0;tick<285;++tick) {
            const auto body=world.step(gravity,scene);
            ASSERT_EQ(body.status,r::Status::advanced);
            const auto move=player.step(scene,world,gravity,{}, {player.controller().current().forward,p::Gait::Walk});
            ASSERT_EQ(move.movement.status,p::CharacterStepStatus::advanced);
            ASSERT_EQ(move.support.has_value(),riding);
            const auto snapshot=p::capture(player,move,world,{});
            for(unsigned f=0;f<4;++f) {
                const double alpha=f*.25;
                const auto frame=driver.update(snapshot,scene,alpha,dt);
                const auto palette=model.joints({},frame.pose);
                for(unsigned i=0;i<2;++i) {
                    const auto& foot=frame.feet[i];
                    if(!foot.locked) {
                        touchdown[i].reset();
                        continue;
                    }
                    ASSERT_EQ(foot.body.has_value(),riding);
                    const auto point=sole(legs[i],*frame.pose.motion,i,snapshot,alpha);
                    ASSERT_TRUE(std::isfinite(glm::length(point)));
                    const auto& ankle=legs[i].ankle;
                    const V soleLocal=V(palette[7+5*i]*glm::vec4(-ankle.x,ankle.z,0,1));
                    const auto sample=snapshot.sample(alpha);
                    D rendered=sample.foot+D(glm::cross(sample.forward,sample.up)*soleLocal.x+
                        sample.forward*soleLocal.y+sample.up*soleLocal.z);
                    if(snapshot.deck) {
                        const auto deck=snapshot.deck->sample(alpha);
                        rendered=glm::inverse(glm::dquat(deck.rotation))*(rendered-deck.center);
                    }
                    if(foot.weight==1) EXPECT_LT(glm::length(rendered-point),.0001);
                    if(!touchdown[i]) touchdown[i]=point;
                    else error.push_back(glm::length(point-*touchdown[i]));
                }
            }
            ASSERT_EQ(player.controller().current().foot,snapshot.current.foot);
        }
        if(path==Course::stairs) ASSERT_NEAR(player.controller().current().foot.z-base.z,3.601,.003);
        ASSERT_GT(error.size(),900u);
        std::ranges::sort(error);
        const double p95=error[error.size()*95/100];
        EXPECT_LT(p95,.01);
        RecordProperty("sole_p95_mm_"+std::to_string(int(path)),std::to_string(p95*1000));
    }
}

// Measure the actual palette after sampling and terrain IK. A terminal
// screenshot misses the lowest passing pose and the toe-off transition.
TEST(CharacterAnimationClip, UprightWalkAndAlternatingRunningStride) {
    c::Model model(OMG_TEST_CHARACTER_GLB);
    Track track(Course::flat);
    const auto scene=track.table.view();
    const auto asset=omg::loadGltfCharacter(OMG_TEST_CHARACTER_GLB);
    for(float speed:{1.f,1.35f,3.3f,6.f}) {
        SCOPED_TRACE(speed);
        c::CharacterAnimationDriver driver(model.legs({}),model.motions());
        p::CharacterSnapshot snap;
        snap.state=p::LocomotionState::Grounded;
        snap.support=p::Support::grounded;
        snap.velocity={speed,0,0};
        snap.current.foot=base+D(-4,0,.001);
        float lean=0,headPitch=0,low=2,high=0,heel=0,opposed=0;
        unsigned samples=0;
        for(unsigned k=0;k<480;++k) {
            snap.previous=snap.current;
            snap.current.foot+=D(snap.velocity)*dt;
            snap.tick=k;
            const auto frame=driver.update(snap,scene,1.,dt);
            const auto palette=model.joints({},frame.pose);
            auto point=[&](unsigned i) {
                const V v=asset.jointOrigins[i];
                return V(palette[i]*glm::vec4(-v.x,v.z,v.y,1));
            };
            const V hip=point(0);
            low=std::min(low,hip.z);
            high=std::max(high,hip.z);
            lean=std::max(lean,std::abs((point(1)-hip).y));
            headPitch=std::max(headPitch,std::abs(palette[2][1].z));
            heel=std::max(heel,point(7).z);
            const float feet=point(7).y-point(12).y;
            if(std::abs(feet)>.28f) {
                ++samples;
                if(feet*(point(13).y-point(29).y)<0) ++opposed;
            }
        }
        ASSERT_GT(samples,80u);
        EXPECT_GT(opposed/samples,.80f);
        EXPECT_LT(high-low,.105f);
        if(speed<=1.35f) {
            EXPECT_LT(lean,.025f);
            EXPECT_LT(headPitch,.05f);
            EXPECT_GT(low,.84f);
        } else {
            EXPECT_GT(heel,speed>5.f?.45f:.33f);
        }
        RecordProperty("stride_"+std::to_string(int(speed*100)),
            std::to_string(lean)+","+std::to_string(low)+","+std::to_string(high)+","+std::to_string(heel));
    }
}

TEST(CharacterAnimationClip, FlightKeysStayCompactAndMeetAtApex) {
    namespace a=omg::animation;
    const auto bank=c::Model(OMG_TEST_CHARACTER_GLB).motions();
    const auto bind=omg::loadGltfCharacter(OMG_TEST_CHARACTER_GLB).jointOrigins;
    std::vector<a::Transform> work(bank.workspace());
    const auto jump=bank.pose(a::Action::jump,1.f,work);
    EXPECT_EQ(jump,bank.pose(a::Action::fall,0.f,work));
    for(auto clip:{a::Action::jump,a::Action::fall}) {
        for(int i=0;i<=60;++i) {
            SCOPED_TRACE(i);
            auto pose=bank.pose(clip,i/60.f,work);
            ASSERT_LT(glm::length(pose[0].translation),.0001f);
            // Reconstruct joint centres in the +Y up, +Z forward GLB basis.
            pose[0].translation+=bind[0];
            for(unsigned j=1;j<=29;++j) {
                const auto parent=a::parent(j);
                const auto& world=pose[parent];
                pose[j].translation=world.translation+world.rotation*(bind[j]-bind[parent]+pose[j].translation);
                pose[j].rotation=world.rotation*pose[j].rotation;
            }
            const auto point=[&](unsigned j){return pose[j].translation;};
            EXPECT_LT(std::abs(point(1).z-point(0).z),.09f);
            EXPECT_LT(std::abs(point(6).x-point(11).x),.24f);
            for(unsigned j:{4u,9u}) {
                EXPECT_LT(std::abs(point(j).x),.26f);
                EXPECT_GT(point(j).z-point(0).z,-.1f);
            }
            for(unsigned j:{13u,29u}) {
                EXPECT_LT(std::abs(point(j).x),.24f);
                EXPECT_GT(point(j).y,point(0).y);
                EXPECT_GT(point(j).z,point(0).z);
            }
            if(clip==a::Action::jump && i==36) {
                EXPECT_GT(point(6).y-point(11).y,.08f);
                EXPECT_GT(point(29).z-point(13).z,.15f);
            }
            if(clip==a::Action::fall && i==60) {
                EXPECT_LT(std::abs(point(7).z-point(12).z),.12f);
                EXPECT_LT(std::abs(point(7).y-point(12).y),.02f);
            }
        }
    }
}

TEST(CharacterAnimationClip, WalkStartsFromSupportAndSettlesAfterBraking) {
    Track track(Course::flat);
    const auto scene=track.table.view();
    c::CharacterAnimationDriver driver;
    p::CharacterSnapshot snap;
    snap.state=p::LocomotionState::Grounded;
    snap.support=p::Support::grounded;
    snap.current.foot=base+D(0,0,.001);
    const auto advance=[&](float speed) {
        snap.previous=snap.current;
        snap.velocity={speed,0,0};
        snap.current.foot+=D(snap.velocity)/60.;
        ++snap.tick;
        return driver.update(snap,scene,1.,1./60.);
    };
    // Pressing forward during load can make the first snapshot a partial stride.
    for(unsigned i=1;i<=32;++i) {
        auto f=advance(std::min(.35f*i,1.35f));
        for(const auto& foot:f.feet)
            if(foot.locked) EXPECT_LT(std::abs(foot.localAnchor.x-snap.current.foot.x),.38);
    }
    for(unsigned count:{11u,29u,40u,53u}) {
        for(unsigned n=0;n<count;++n) advance(0);
        const auto start=advance(.3f);
        EXPECT_TRUE(start.feet[0].locked);
        EXPECT_FALSE(start.feet[1].locked);
        for(unsigned n=0;n<count;++n) advance(1.35f);
        for(unsigned n=0;n<30;++n) advance(0);
        const auto stopped=advance(0);
        for(const auto& contact:stopped.feet) {
            EXPECT_TRUE(contact.locked);
            EXPECT_LT(std::abs(contact.localAnchor.x-snap.current.foot.x),.035);
        }
    }
}

TEST(CharacterAnimationClip, AnimatedKneeCannotCollapseIntoItsParent) {
    namespace a=omg::animation;
    const auto directory=std::filesystem::path(OMG_TEST_CHARACTER_GLB).parent_path()/"animations";
    auto library=a::loadLibrary(directory/"locomotion.glb");
    // An otherwise well-formed TRS channel folds the animated knee onto its hip.
    library.clips.front().channels.push_back({6,a::Path::translation,a::Interpolation::linear,
        {0.f,1.f},{glm::vec4(0),glm::vec4(0)}});
    c::Model model(OMG_TEST_CHARACTER_GLB);
    c::CharacterAnimationDriver driver(model.legs({}),a::MotionBank(directory,library));
    Track track(Course::flat);
    p::CharacterSnapshot snap;
    snap.previous.foot=snap.current.foot=base;
    snap.state=p::LocomotionState::Grounded;
    snap.support=p::Support::grounded;
    EXPECT_THROW({auto f=driver.update(snap,track.table.view(),1,dt); EXPECT_FALSE(f.jumped);},std::domain_error);
}

TEST(CharacterAnimationClip, ReverseAndLateralTravelKeepHipsOverSupportingLeg) {
    Track track(Course::flat);
    const auto scene=track.table.view();
    for(const auto v:{V(-1.35f,0,0),V(0,1.35f,0),V(0,-1.35f,0)}) {
        c::CharacterAnimationDriver driver;
        p::CharacterSnapshot snap;
        snap.support=p::Support::grounded;
        snap.state=p::LocomotionState::Grounded;
        snap.velocity=v;
        snap.current.foot=base+D(0,0,.001);
        for(unsigned n=0;n<480;++n) {
            snap.previous=snap.current;
            snap.current.foot+=D(v)*dt;
            snap.tick=n;
            const auto f=driver.update(snap,scene,1,dt);
            ASSERT_GT(f.pose.motion->pelvis,-.24f) << n;
        }
    }
}

TEST(CharacterPresentation, ContactFadesAndEventsFireOncePerTick) {
    Track track(Course::flat);
    r::StaticTable missing(r::Grid{base-D(32),64,{1,1,1}},1);
    const auto loaded=track.table.view();
    const auto pending=missing.view();
    p::CharacterSnapshot snap;
    snap.previous.foot=snap.current.foot=base+D(0,0,.001);
    snap.support=p::Support::grounded;
    snap.state=p::LocomotionState::Grounded;
    c::CharacterAnimationDriver driver;
    for(auto state:{p::LocomotionState::Grounded,p::LocomotionState::Airborne,
                    p::LocomotionState::Swimming,p::LocomotionState::Mantle}) {
        snap.state=p::LocomotionState::Grounded;
        snap.action=p::Action::completed;
        ++snap.tick;
        auto frame=driver.update(snap,loaded,1,dt);
        EXPECT_TRUE(frame.completed);
        for(unsigned f=0;f<32;++f)
            frame=driver.update(snap,loaded,1,dt);
        ASSERT_FALSE(frame.completed);
        ASSERT_EQ(frame.feet[0].weight,1);
        ++snap.tick;
        snap.state=state;
        snap.action=state==p::LocomotionState::Airborne ? p::Action::jumped : p::Action::none;
        const bool unloaded=state==p::LocomotionState::Grounded;
        for(unsigned f=0;f<30;++f) {
            const auto before=frame;
            frame=driver.update(snap,unloaded ? pending : loaded,1,dt);
            EXPECT_EQ(frame.jumped,!f && snap.action==p::Action::jumped);
            for(unsigned i=0;i<2;++i) {
                EXPECT_EQ(frame.feet[i].status,unloaded ? c::FootProbe::pending : c::FootProbe::airborne);
                EXPECT_FALSE(frame.feet[i].locked);
                EXPECT_LE(frame.feet[i].weight,before.feet[i].weight);
                EXPECT_LT(before.feet[i].weight-frame.feet[i].weight,.051f);
                EXPECT_GT(std::abs(glm::dot(before.pose.motion->legs[i].knee,
                                            frame.pose.motion->legs[i].knee)),.97f);
            }
        }
        ASSERT_EQ(frame.feet[0].weight,0);
    }
    ++snap.tick;
    snap.landed=true;
    EXPECT_TRUE(driver.update(snap,loaded,1,dt).landed);
    EXPECT_FALSE(driver.update(snap,loaded,1,dt).landed);
    EXPECT_EQ(snap.current.foot,base+D(0,0,.001));
}

TEST(CharacterPresentation, ReloadedSupportDoesNotReuseStaleHeightOrSnap) {
    Track track(Course::flat);
    c::CharacterAnimationDriver driver;
    p::CharacterSnapshot snap;
    snap.previous.foot=snap.current.foot=base+D(0,0,.001);
    snap.support=p::Support::grounded;
    snap.state=p::LocomotionState::Grounded;
    c::AnimationFrame frame;
    for(unsigned f=0;f<30;++f)
        frame=driver.update(snap,track.table.view(),1,dt);
    const auto foot=frame.feet[0];
    ASSERT_TRUE(foot.locked);
    r::PagePair pages(1);
    r::Command remove=r::Unmount{{0,1},{1,1}};
    ASSERT_EQ(r::seal(pages,{2,2,{&remove,1}}),r::Publish::accepted);
    ASSERT_EQ(r::commit(track.table,pages,2),r::Commit::applied);
    frame=driver.update(snap,track.table.view(),1,dt);
    ASSERT_EQ(frame.feet[0].status,c::FootProbe::pending);
    const D a=base+D(-4,-4,.18),b=base+D(4,-4,.18),y(0,8,0);
    const r::WorldTriangle mesh[]{{a,b,b+y,1},{a,b+y,a+y,2}};
    r::Command add=r::Mount{{0,2},r::cook({1,1},2,{base},mesh)};
    ASSERT_EQ(r::seal(pages,{3,3,{&add,1}}),r::Publish::accepted);
    ASSERT_EQ(r::commit(track.table,pages,3),r::Commit::applied);
    const auto before=frame.pose.motion->legs[0].knee;
    frame=driver.update(snap,track.table.view(),1,dt);
    EXPECT_EQ(frame.feet[0].supportId,foot.supportId);
    EXPECT_NEAR(frame.feet[0].localAnchor.z-base.z,.18,1.e-6);
    EXPECT_GT(std::abs(glm::dot(before,frame.pose.motion->legs[0].knee)),.97f);
    for(unsigned f=0;f<30;++f)
        frame=driver.update(snap,track.table.view(),1,dt);
    EXPECT_TRUE(frame.feet[0].locked);
    EXPECT_LT(glm::length(sole(c::Model{OMG_TEST_CHARACTER_GLB}.legs({})[0],*frame.pose.motion,0,snap,1)-
                          frame.feet[0].localAnchor),.001);
}

TEST(CharacterPresentation, MorphLengthsAndSkinnedAnimationRemainFinite) {
    c::Model model(OMG_TEST_CHARACTER_GLB);
    const auto profile=c::randomize(71);
    auto legs=model.legs(profile);
    auto broken=legs;
    broken[0].knee=broken[0].hip;
    EXPECT_THROW(c::CharacterAnimationDriver{broken},std::invalid_argument);
    auto shortLeg=legs;
    shortLeg[0].knee=shortLeg[0].hip+V(0,-.05f,0);
    shortLeg[0].ankle=shortLeg[0].knee+V(0,-.05f,0);
    c::CharacterAnimationDriver driver(legs);
    Track track(Course::flat);
    const auto scene=track.table.view();
    p::CharacterSnapshot snap;
    snap.previous.foot=base;
    snap.current.foot=base+D(.04,0,.001);
    snap.velocity={2.4f,0,0};
    snap.support=p::Support::grounded;
    snap.state=p::LocomotionState::Grounded;
    snap.current.stance=p::Stance::crouching;
    const auto nan=std::numeric_limits<double>::quiet_NaN();
    EXPECT_THROW({auto f=driver.update(snap,scene,nan,dt); EXPECT_TRUE(f.landed);},std::invalid_argument);
    EXPECT_THROW({auto f=driver.update(snap,scene,.5,nan); EXPECT_TRUE(f.landed);},std::invalid_argument);
    c::CharacterAnimationDriver shortDriver(shortLeg);
    c::AnimationFrame frame;
    for(unsigned i=0;i<48;++i) {
        frame=driver.update(snap,scene,.5,dt);
        const auto shortFrame=shortDriver.update(snap,scene,.5,dt);
        EXPECT_NEAR(glm::length(shortFrame.pose.motion->legs[0].hip),1,1.e-5);
    }
    EXPECT_GT(frame.pose.gait_weight,.9f);
    EXPECT_GT(frame.pose.motion->crouch,.9f);
    EXPECT_EQ((c::Pose{0,0,false}),c::Pose{});
    const auto parts=model.evaluate(profile,frame.pose);
    ASSERT_FALSE(parts.empty());
    for(const auto& part:parts) {
        ASSERT_FALSE(part.mesh.vertices.empty());
        for(const auto& v:part.mesh.vertices) {
            ASSERT_TRUE(std::isfinite(glm::length(v.position)));
            ASSERT_TRUE(std::isfinite(glm::length(v.normal)));
        }
    }
}
} // namespace

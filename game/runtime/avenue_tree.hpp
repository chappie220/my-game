#pragma once
#include "game/runtime/nature_assets.hpp"
#include "game/settlement/walkable_props.hpp"
#include <algorithm>
#include <cmath>

namespace omg::settlement::walkable {
// Use the Phase 1 broadleaf variants. Train their low forks above the
// pedestrian envelope and fit the horizontal reach to the reserved radius.
inline std::shared_ptr<const Mesh> avenueTree(unsigned variant) {
    using V=glm::vec3;
    auto tree=std::make_shared<Mesh>(*env::natureMesh(env::Element::secondary,true,variant));
    float radius=0,root=0;
    for(const auto &v:tree->vertices) {
        const float r=std::hypot(v.position.x,v.position.z);
        radius=std::max(radius,r);
        if(v.position.y<=.46f) root=std::max(root,r);
    }
    // Fit every yaw inside the narrow axis of the grate, including
    // the largest 2.34 m crown. Leave room for the sloping rim.
    const float aperture=.24f*float(pocketHalfWidth/pitHalfWidth);
    const float trunk=std::min(1.f/radius,(aperture-.012f)/(2.34f*root));
    const float top=tree->bounds.maximum.y;
    for(auto &v:tree->vertices) {
        const float z=v.position.y;
        const float h=z<.46f ? .414f/.46f : .586f/(top-.46f);
        const float reach=glm::mix(trunk,1.f/radius,glm::smoothstep(.46f,1.6f,z));
        const V scale{reach,h,reach};
        v.position=v.position*scale+V(0,z<.46f?0:.414f-h*.46f,0);
        v.normal=glm::normalize(v.normal/scale);
        v.tangent={glm::normalize(V(v.tangent)*scale),v.tangent.w};
    }
    tree->finalize();
    return tree;
}
}

// Coverage is a 2-D field on the sphere. Sample its Cartesian embedding
// so neither the polar caps nor cube-face boundaries need special charts.
float coverageAt(vec3 p) {
    vec3 q=normalize(p)*planetRadius();
    float field=.45*airNoise(q*.355)+.34*airNoise(q*.81)+.21*airNoise(q*1.87);
    float cut=.5+(.5-scene.sky.w)*.55;
    return smoothstep(cut-.21,cut+.19,field);
}
float deckCoverage(vec3 p) {
    vec3 q=p*.003;
    q+=2.1*vec3(airNoise(q),airNoise(q+21.),airNoise(q-31.));
    float field=.50*airNoise(q)+.26*airNoise(q*3.2)+.16*airNoise(q*10.)+.08*airNoise(q*28.);
    float edge=.52+(.5-scene.sky.w)*.65;
    return smoothstep(edge-.10,edge+.16,field);
}
float cloudShadowFactor(vec3 worldPos,vec3 sun) {
    if(!planetary() || cloudFree()) return 1.;
    vec3 delta=scene.settings.w>0. ? worldPos : worldPos-scene.eye.xyz;
    vec3 p=eyeRadius()+delta*.001;
    float h=length(p)-planetRadius();
    float level=1.2+.00032*scene.cloudParams.x;
    if(h>=level) return 1.;
    float b=dot(p,sun);
    float d=(level-h)*(2.*planetRadius()+level+h);
    float t=d/(sqrt(b*b+d)+max(b,0.));
    vec3 q=planetAxes()*(p+t*sun-.001*scene.windPlanet.xyz*scene.starBasis.w);
    float blend=smoothstep(10.,52.,eyeHeight());
    float cover=0.;
    if(scene.sky.w>=.03) {
        if(blend<1.) cover=coverageAt(q);
        if(blend>0.) cover=mix(cover,deckCoverage(q),blend);
    }
    return exp(-cover*(2.3+scene.cloudParams.y)-.28*scene.cloudParams.z);
}

#ifdef OMG_SKY_PASS
// Gradient lattice and eroded cellular ridges. Limit the jitter to keep
// the nearest feature within the surrounding eight corners.
float cloudPerlin(vec3 p) {
    vec3 g=floor(p), f=fract(p), u=f*f*f*(f*(f*6.-15.)+10.);
    float value=0.;
    for(int i=0;i<8;++i) {
        vec3 v=vec3(i&1,(i>>1)&1,i>>2);
        float seed=airHash(g+v);
        vec3 grad=fract(seed*vec3(17.,91.,293.))-.5;
        vec3 w=mix(1.-u,u,v);
        value+=dot(grad,f-v)*w.x*w.y*w.z;
    }
    return value;
}
float cloudWorley(vec3 p) {
    vec3 g=floor(p), f=fract(p);
    float nearest=1.;
    for(int i=0;i<8;++i) {
        vec3 v=vec3(i&1,(i>>1)&1,i>>2);
        vec3 shift=fract(airHash(g+v)*vec3(53.,137.,311.))-.5;
        vec3 d=f-v-.56*shift;
        nearest=min(nearest,dot(d,d));
    }
    return sqrt(nearest);
}
float cloudDepth() { return min(scene.cloudParams.x*.001,3.6+2.2*scene.cloudParams.w); }
float cloudDensity(vec3 p,vec3 wind,bool detail) {
    float y=(length(p)-planetRadius()-1.2)/cloudDepth();
    if(y<=0. || y>=1.) return 0.;
    float anvil=scene.cloudParams.w*smoothstep(.63,.88,y);
    vec3 q=p-wind*(1.+.6*y+anvil);
    float cover=coverageAt(q);
    if(cover<.015) return 0.;
    float base=.17*airNoise(q*1.72)+.042*airNoise(q*4.8);
    float dome=smoothstep(base,base+.078,y)*(1.-smoothstep(.30+.33*cover,.98,y));
    float core=cover*dome+.32*anvil*(1.-smoothstep(.89,1.,y));
    float body=.74*airNoise(q*1.16)+.26*airNoise(q*3.5);
    float mass=core+.88*(body-.5)-.32;
    if(detail) {
        vec3 r=q*2.2;
        mass+=.65*cloudPerlin(r)+.24*cloudPerlin(r*2.18);
        mass-=.56*(cloudWorley(r*1.13)-.42)+.19*(cloudWorley(r*3.1)-.42);
    }
    return smoothstep(.0,.77,mass)*smoothstep(base,base+.053,y)*(1.-smoothstep(.91,1.,y));
}

struct CloudLayer { vec3 light; float alpha; float distanceKm; };
CloudLayer cumulus(vec3 origin,vec3 ray,vec3 sun,vec3 wind,vec2 span) {
    CloudLayer cloud=CloudLayer(vec3(0.),0.,0.);
    float mu=clamp(dot(ray,sun),-1.,1.);
    float phase=.73*hg(mu,.76)+.27*hg(mu,-.28);
    float jitter=fract(52.982*fract(dot(gl_FragCoord.xy,vec2(.06711056,.00583715))));
    float flash=scene.fogLightning.z;
    // A grazing ray crosses many cells at the horizon. Attenuate
    // interleaved step jitter as those cells merge into the air column.
    float grazing=smoothstep(.06,.29,abs(dot(normalize(origin),ray)));
    // Resolve broad variation in the optical mass above an opaque cloud
    // base. Rays terminated in the first dense cell miss this variation.
    float overcast=smoothstep(.65,.97,scene.sky.w);
    vec3 deck=origin+span.x*ray-wind;
    float bank=.63*airNoise(deck*1.63)+.25*airNoise(deck*4.3)+.12*airNoise(deck*10.6);
    float underside=mix(1.,mix(.18,1.38,smoothstep(.29,.74,bank)),overcast);
    const int steps=88;
    float ds=min(span.y-span.x,22.)/float(steps);
    float extinction=2.9+2.5*scene.cloudParams.y;
    for(int i=0;i<steps;++i) {
        float d=span.x+ds*(float(i)+.5+.42*grazing*(fract(jitter+float(i)*.618034)-.5));
        vec3 p=origin+d*ray;
        float density=cloudDensity(p,wind,true);
        if(density<.001) continue;
        float optical=0., stepKm=.105, offset=.05;
        for(int j=0;j<5;++j) {
            optical+=stepKm*cloudDensity(p+sun*offset,wind,false);
            offset+=stepKm;
            stepKm*=1.73;
        }
        optical*=extinction;
        float h=length(p)-planetRadius();
        float y=(h-1.2)/cloudDepth();
        float solar=dot(normalize(p),sun);
        vec3 beam=sunPath(h,solar);
        float day=smoothstep(-.16,.28,solar);
        float golden=1.-smoothstep(.025,.21,abs(solar));
        beam*=mix(vec3(1.),vec3(2.1,.91,.53),golden);
        float powder=1.-exp(-density*4.);
        // Three scattering orders broaden the lobe and shorten the
        // effective extinction path as directionality is lost.
        float direct=phase*exp(-optical)+.54*mix(phase,1.,.65)*exp(-.38*optical)
                    +.22*exp(-.12*optical);
        vec3 bounce=mix(vec3(.245,.32,.47),vec3(.67,.79,.95),y)
                   +vec3(.14,.114,.077)*(1.-y);
        float storm=(1.-.86*scene.cloudParams.y*(1.-.64*y))*mix(underside,1.,y);
        float openness=exp(-.42*optical);
        vec3 ambient=bounce*day*(.38+.78*openness+.28*airNoise(p*2.));
        ambient+=golden*day*vec3(.52,.105,.043)*(.65+openness);
        vec3 radiance=storm*(ambient+beam*direct*(.63+.63*powder));
        radiance+=vec3(.014,.019,.035)*(1.-day)+flash*vec3(.61,.84,1.46)*powder*(.17+1.9*pow(bank,3.));
        float weight=(1.-cloud.alpha)*(1.-exp(-ds*density*extinction));
        cloud.light+=weight*radiance;
        cloud.distanceKm+=weight*d;
        cloud.alpha+=weight;
        if(cloud.alpha>.994) break;
    }
    if(cloud.alpha>0.) cloud.distanceKm/=cloud.alpha;
    float resolvedDeck=mix(.045,1.,smoothstep(.018,.17,abs(dot(normalize(origin),ray))));
    cloud.alpha*=resolvedDeck;
    cloud.light*=resolvedDeck;
    return cloud;
}

// Unresolved cloud cells merge into synoptic bands at orbital pixel scales.
CloudLayer cloudDeck(vec3 p,vec3 sun,float d) {
    float alpha=deckCoverage(p);
    float solar=dot(normalize(p),sun);
    vec3 light=(.14+2.2*max(0.,solar))*sunPath(3.,solar)+vec3(.009,.014,.025);
    return CloudLayer(light*alpha,alpha,d);
}
CloudLayer cirrus(vec3 p,vec3 sun,vec3 wind,float d) {
    vec3 flow=wind/max(.001,length(wind));
    vec3 q=p-2.8*wind;
    float shear=airNoise(q*.18);
    q-=.74*flow*dot(flow,q);
    q+=1.45*shear+.43*airNoise(q*.51);
    float veil=.56*airNoise(q*1.8)+.27*airNoise(q*4.3)+.17*airNoise(q*9.2);
    float alpha=.53*smoothstep(.44,.82,veil)*scene.cloudParams.z
               *(1.-smoothstep(12.,125.,eyeHeight()));
    float solar=dot(normalize(p),sun);
    vec3 tint=mix(vec3(3.2,1.12,.77),vec3(1.4),smoothstep(0.,.26,solar));
    return CloudLayer((tint*sunPath(9.5,solar)+.021)*alpha,alpha,d);
}
CloudLayer cloudLayers(vec3 ray,float b,float limit) {
    mat3 axes=planetAxes();
    vec3 origin=axes*eyeRadius(), v=axes*ray, sun=axes*scene.lightDirection.xyz;
    vec3 wind=axes*scene.windPlanet.xyz*.001*scene.starBasis.w;
    CloudLayer low=CloudLayer(vec3(0.),0.,0.);
    vec2 span=shellRange(b,1.2,1.2+cloudDepth(),limit);
    if(scene.sky.w>=.03 && span.y>span.x) {
        float blend=smoothstep(10.,52.,eyeHeight());
        if(blend<1.) low=cumulus(origin,v,sun,wind,span);
        if(blend>0.) {
            float d=.5*(span.x+span.y);
            CloudLayer deck=cloudDeck(origin+d*v-wind,sun,d);
            low.light=mix(low.light,deck.light,blend);
            low.distanceKm=mix(low.distanceKm*low.alpha,d*deck.alpha,blend);
            low.alpha=mix(low.alpha,deck.alpha,blend);
            if(low.alpha>0.) low.distanceKm/=low.alpha;
        }
    }
    vec2 ice=shellRange(b,8.5,10.5,limit);
    if(scene.cloudParams.z<.03 || ice.y<=ice.x) return low;
    float d=.5*(ice.x+ice.y);
    CloudLayer high=cirrus(origin+d*v,sun,wind,d);
    if(d<low.distanceKm) {
        low.light=high.light+low.light*(1.-high.alpha);
        low.alpha=high.alpha+low.alpha*(1.-high.alpha);
    } else {
        low.light+=high.light*(1.-low.alpha);
        low.alpha+=high.alpha*(1.-low.alpha);
        if(low.distanceKm==0.) low.distanceKm=d;
    }
    return low;
}
#endif

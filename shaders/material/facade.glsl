// Metric, world-aligned stone courses. The normal texture supplies the
// small-scale grain. Filter the larger joints independently of the tile.
void cladding(inout vec3 color,inout vec3 normal,vec3 T,vec3 B,
              vec2 wall,float pixel,int finish) {
    bool brick=finish==20, base=finish==18;
    vec2 pitch=brick ? vec2(.285,.092) : base ? vec2(.84,.36) : vec2(1.32,.82);
    vec2 cell=wall/pitch;
    if (brick || base) cell.x+=.5*mod(floor(cell.y),2.);
    vec2 p=fract(cell)-.5;
    vec2 edge=(.5-abs(p))*pitch;
    float width=brick ? .004 : .006;
    float fade=resolved(pixel/pitch.y);
    // Conserve joint area when one pixel covers several millimetres.
    float gap=(1.-smoothstep(width*.45,width+pixel*.6,min(edge.x,edge.y)))
              *min(1.,width*2./max(pixel,.0001));
    float tone=cellHash(floor(cell))-.5;
    float edgeLight=(1.-smoothstep(width,width+.012+pixel*.5,min(edge.x,edge.y)))
                   *resolved(pixel*17.);
    vec3 axis=edge.x<edge.y ? T*sign(p.x) : B*sign(p.y);
    normal=unitVector(normal+.34*axis*edgeLight*fade);
    color*=1.+tone*(brick ? .45 : .19)*fade;
    color=mix(color,brick ? vec3(.235,.213,.19) : .18*color,gap*fade*.83);
    // Rain washing below caps, and splashback at the foot of the wall.
    float streak=field2(wall*vec2(7.2,.45))+.45*field2(wall*vec2(23.,1.4));
    float rain=exp(-fract(-wall.y/pitch.y)*4.)*fade;
    float damp=1.-smoothstep(.08,1.08,wall.y+.25*streak);
    color*=1.-.28*damp-.18*rain*max(.0,.64+streak)+.11*streak;
}

struct Pane {
    vec3 radiance;
    float frame;
};

// A finite display cabinet against the back or return wall. Merchandise
// sits on two recessed shelves. Fade the small packages before the case.
vec3 displayCase(vec3 wall,vec2 point,float pixel,float seed) {
    vec2 q=point-vec2(.18*(seed-.5),.39);
    float cabinet=1.-smoothstep(0.,pixel,max(abs(q.x)-.47,abs(q.y)-.19));
    vec2 slot=(q+vec2(.47,.19))/vec2(.078,.19);
    vec2 item=fract(slot);
    float type=cellHash(floor(slot)+seed);
    float shelf=smoothstep(.0,.13,item.y);
    float upright=smoothstep(.0,.022+pixel,min(abs(q.x),abs(abs(q.x)-.47)));
    vec3 backing=vec3(.014,.009,.006)*(.35+.65*shelf*upright);
    float size=.32+.33*type;
    float edge=max((abs(item.x-.5)-.34)*.078,max(.12-item.y,item.y-size)*.19);
    float product=1.-smoothstep(-pixel*.4,pixel*.4,edge);
    vec3 color=mix(vec3(.018,.037,.033),vec3(.069,.029,.011),type);
    color*=.80+.45*smoothstep(.18,.34,item.y);
    vec3 stock=mix(backing,color,product*upright*resolved(pixel/.078));
    return mix(wall,stock,cabinet*resolved(pixel/.38));
}

// Trace from the aperture into a room in units of the opening height.
// The return walls extend beyond the jambs, so a moving eye can see
// around the reveal. The first intersection limits all interior detail.
vec3 recessedRoom(vec2 p,vec2 slope,float aspect,float aa,float seed,
                  float day,float demand,bool shop,bool office,bool patio,bool lobby) {
    vec2 origin=vec2((p.x-.5)*aspect,p.y);
    float halfRoom=.5*aspect+(shop ? .32 : office ? .20 : .39);
    float floorY=patio || lobby ? -.02 : shop ? -.09 : office ? -.16 : -.55;
    float ceilingY=shop || lobby ? 1.31 : 1.09;
    float depth=lobby ? 2.65 : shop ? 1.85 : office ? 1.42 : 1.72;
    vec2 boundary=mix(vec2(-halfRoom,floorY),vec2(halfRoom,ceilingY),step(vec2(0.),slope));
    vec2 reach=abs(boundary-origin)/max(abs(slope),vec2(.00001));
    float distanceIn=min(depth,min(reach.x,reach.y));
    vec2 hit=origin+distanceIn*slope;
    bool side=reach.x<min(reach.y,depth);
    bool horizontal=reach.y<min(reach.x,depth);
    float wallU=side ? distanceIn : hit.x;
    float height=(hit.y-floorY)/(ceilingY-floorY);
    float corner=min(halfRoom-abs(hit.x),depth-distanceIn);
    float light=.67+.43*seed;
    vec3 room;
    // Inward depth is positive. Evaluate the fixture at the first surface
    // hit, retaining the side/back/floor reflectances and joint occlusion.
    vec3 toLamp=vec3(.23*(seed-.5)-hit.x,ceilingY-.09-hit.y,
                     depth*(.29+.15*seed)-distanceIn);
    float r2=dot(toLamp,toLamp);
    float incidence=horizontal ? -sign(slope.y)*toLamp.y :
                    side ? -sign(slope.x)*toLamp.x : -toLamp.z;
    float diffuse=max(0.,incidence)*inversesqrt(.08+r2);
    float irradiance=1.7+6.8*diffuse/(.48+r2);
    float emitter=0.;
    if (horizontal) {
        float bounce=.46+.54*smoothstep(0.,.25,corner);
        if(slope.y>0.) {
            float radius=length(toLamp.xz*vec2(.68,1.));
            emitter=.87*(1.-smoothstep(.067,.094+aa,radius));
            irradiance=2.6+6.8*exp(-4.6*radius);
        } else {
            float tile=min(abs(fract(hit.x*3.)-.5),abs(fract(distanceIn*3.)-.5));
            bounce*=.73+.27*smoothstep(.0,.036+aa,tile);
        }
        room=(slope.y>0. ? vec3(.025,.027,.029) : vec3(.010,.009,.008))*bounce;
    } else {
        float joint=side ? depth-distanceIn : halfRoom-abs(hit.x);
        float ambient=(.51+.49*smoothstep(0.,.18,joint))
                     *(.40+.60*smoothstep(.0,.24,min(height,1.-height)));
        room=(side ? vec3(.026,.024,.021) : vec3(.015,.016,.017))*ambient;
        if (shop) {
            room+=vec3(.030,.016,.006)*ambient;
            float u=side ? wallU-.52*depth : wallU;
            room=displayCase(room,vec2(u,height),aa,seed);
        } else if(lobby) {
            // Return-wall doors and recessed timber jambs in the hall.
            float u=side ? distanceIn-.77 : hit.x;
            float edge=max(abs(u)-.29,height-.74);
            float jamb=1.-smoothstep(.012,.024+aa,abs(edge));
            float leaf=1.-smoothstep(-aa,aa,edge);
            room=mix(room,vec3(.009,.006,.004)*ambient,leaf);
            room*=1.-.78*jamb;
            room+=vec3(.045,.032,.018)*(1.-smoothstep(.009,.019+aa,abs(height-.35)))
                 *(1.-smoothstep(.04,.06+aa,abs(u-.19)));
            room*=.44+.56*smoothstep(.06,.075+aa,height);
            float dado=1.-smoothstep(.004,.011+aa,abs(height-.32));
            room*=1.-.49*dado;
            float sconce=length(vec2(abs(u)-.39,height-.61));
            room+=vec3(.047,.039,.025)*exp(-sconce*10.);
            room+=vec3(.13,.11,.078)*(1.-smoothstep(.016,.024+aa,sconce));
        } else if(!office) {
            // Sideboard silhouette with a projecting shelf under the lamp.
            float u=side ? distanceIn-.8 : hit.x;
            float shelf=max(abs(u+.10)-.39,height-.38);
            room*=.24+.76*smoothstep(-aa,aa,shelf);
            room+=vec3(.016,.012,.009)*(1.-smoothstep(.002,.014+aa,abs(shelf)));
        }
    }

    if (shop) {
        // An inset counter with a separate top, in front of the back wall.
        float z=.47+.15*seed;
        vec2 q=origin+z*slope;
        float end=1.-smoothstep(.32,.35+aa,abs(q.x-.16*(seed-.5)));
        float front=1.-smoothstep(.30-aa,.30+aa,q.y);
        float top=1.-smoothstep(.012,.026+aa,abs(q.y-.29));
        float visible=end*smoothstep(z,z+.04+aa,distanceIn);
        room=mix(room,vec3(.019,.012,.008),visible*front);
        room+=vec3(.069,.044,.021)*top*visible;
    } else if (office) {
        // Slab edge and a recessed structural pier, behind the glazing.
        float z=.22+.10*seed;
        vec2 q=origin+z*slope;
        float x=q.x-.39*aspect;
        float pier=1.-smoothstep(.047,.054+aa,abs(x));
        float slab=smoothstep(.93-aa,.96+aa,q.y);
        float concrete=max(pier,slab)*smoothstep(z,z+.03+aa,distanceIn);
        float bevel=smoothstep(-.025-aa,-.014+aa,x);
        vec3 structure=mix(vec3(.011,.014,.016),vec3(.060,.066,.071),bevel);
        structure=mix(structure,vec3(.022,.026,.030),slab);
        float shade=.53+.47*smoothstep(.0,.28,distanceIn);
        room=mix(room*vec3(.65,.74,.85)*shade,structure,concrete);
    }
    float occupied=(shop || lobby ? 1. : smoothstep(.59,.66,seed))*demand;
    // Linear RGB interpolation between 2700 K and 3800 K lamps.
    vec3 lamp=mix(vec3(1.,.415,.115),vec3(1.,.625,.342),fract(seed*13.71));
    vec3 artificial=lamp*(room*irradiance+emitter);
    return room*light*mix(.085,1.,day)+occupied*artificial;
}

Pane glazingResponse(vec2 coords,vec2 footprint,float aspect,vec3 N,vec3 V,vec3 L,
                     vec3 up,vec3 sky,int flags,float seed,float shadow,bool patio,bool proxy) {
    bool shop=(flags & 32)!=0;
    bool office=(flags & 4)!=0;
    bool framed=!proxy && (flags & 16)!=0;
    vec2 p=fract(coords);
    vec2 e=min(p,1.-p);
    float aa=clamp(max(footprint.x,footprint.y),.002,.35);
    float detail=resolved(aa*3.);
    float day=smoothstep(-.17,.36,dot(up,L));
    float nv=clamp(dot(N,V),.02,1.);
    vec2 slope=-vec2(dot(V,unitVector(cross(up,N))),dot(V,up))/nv;
    bool lobby=!proxy && (flags & 64)!=0;
    float demand=planetary() ? scene.weatherMotion.w : 1.-day;
    vec3 room=recessedRoom(p,slope,aspect,aa,seed,day,demand,shop,office,patio,lobby);
    float inset=min(e.x*aspect,e.y);
    float reveal=smoothstep(.0,.085,inset)*(.60+.40*smoothstep(.02,.25,1.-p.y));
    room*=mix(.74,.33+.67*reveal,detail);

    // Continuous reflected hemisphere in the local sky frame. A clear
    // horizon separates skylight from the much dimmer street below it.
    vec3 R=reflect(-V,N);
    // The paired office lights share a room but have separate coatings.
    float lite=office ? step(.5,p.x) : 0.;
    float variation=(fract(17.3*seed+.43*lite)-.5)*detail;
    float altitude=dot(R,up)+.008*variation;
    float horizon=exp(-4.6*max(0.,altitude));
    vec3 skyLight=sky*mix(vec3(.19,.36,.67),vec3(1.21,1.23,1.25),horizon);
    if(planetary()) skyLight=sampleSkyReflection(R,up,L,.12);
    vec3 street=mix(vec3(.046,.051,.052),vec3(.135,.127,.103),
                    smoothstep(-.55,.0,altitude));
    if(planetary()) street*=mix(.13,1.,day);
    vec3 reflected=mix(street,skyLight,smoothstep(-.015,.036,altitude));
    reflected+=scene.sunColor.rgb*shadow*pow(max(0.,dot(R,L)),320.)*2.4;
    float coating=1.+.30*variation;
    vec3 f0=(office ? vec3(.066,.084,.096) : shop ? vec3(.039,.044,.046)
                                                  : vec3(.045,.053,.058))*coating;
    vec3 F=f0+(1.-f0)*pow(1.-nv,5.);
    if(planetary()) F+=.075*(1.-day)*(1.-F);
    vec3 transmission=office ? vec3(.49,.69,.78) : vec3(.94,.96,.95);
    if(!planetary()) reflected*=day;
    vec3 glass=mix(room*transmission,reflected,F)+windowTint(flags)*(.009+.010*day);
    if(planetary()) {
        float frost=unpackUnorm4x8(uint(scene.weatherSurface.y)).x;
        float crystal=cellHash(floor(p*159.));
        float width=.027+.018*field2(p*21.)+.018*crystal;
        float rime=frost*(1.-smoothstep(.0,width+aa,inset))*detail;
        glass=mix(glass,sky*(.57+.5*crystal),.83*rime);
    }
    glass*=mix(1.,.68+.32*smoothstep(0.,.036,inset),detail);

    // Physical walkable frames already have mullions and transoms. Only
    // synthesize the missing members for reduced ribbons and proxy walls.
    float seam=inset;
    if (!framed) {
        seam=min(seam,abs(p.x-.5)*aspect);
        if (!patio) seam=min(seam,abs(p.y-.79)*1.36);
    }
    float width=framed ? .006 : .014;
    float frame=(1.-smoothstep(width,width+.006+aa*.45,seam))*detail;
    float arris=(1.-smoothstep(.001,.004+aa*.23,abs(seam-width)))*resolved(aa*16.);
    vec3 metal=vec3(.005,.008,.011)+vec3(.052,.061,.065)*arris*day;
    return Pane(mix(glass,metal,frame),frame);
}

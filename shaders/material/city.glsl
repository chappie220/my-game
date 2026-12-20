// Four columns of three rows in the shared city atlas. Tile lengths in metres.
// Slots 0..2 are asphalt, paving and curb. Slots 3..11 are architectural.
const float cityMetres[12] = float[12](3.,1.80,1.23,2.50,1.81,2.10,1.80,2.,1.,2.,2.25,4.);

struct CitySample {
    vec3 color;
    vec3 relief;
    vec3 orm;
};

CitySample cityScan(int slot, vec2 uv, float footprint) {
    // Differentiate unwrapped metric coordinates. Keep both trilinear
    // footprints in their chart, including at grazing incidence.
    float margin=clamp(footprint,.5/1024.,.49);
    vec2 origin=vec2(slot%4,slot/4);
    vec2 st=(origin+clamp(fract(uv),vec2(margin),vec2(1.-margin)))/vec2(4.,3.);
    float lod=log2(margin*1024.);
    return CitySample(textureLod(albedoMap,st,lod).rgb,
                      2.*textureLod(normalMap,st,lod).xyz-1.,
                      textureLod(ormMap,st,lod).rgb);
}

CitySample citySurface(int slot,vec2 metres,float height,float pixel) {
    float width=cityMetres[slot];
    vec2 q=metres/width;
    float size=pixel/width;
    float district=octave(metres,.084,pixel);
    float stain=octave(metres,.37,pixel)+.48*octave(metres,1.57,pixel);
    CitySample a=cityScan(slot,q,size);
    if(slot==0 || slot==5 || slot==10) {
        const mat2 turn=mat2(.8,.6,-.6,.8);
        CitySample b=cityScan(slot,turn*q*1.37+.47,size*1.37);
        b.relief.xy=transpose(turn)*b.relief.xy;
        float w=smoothstep(-.42,.42,stain+.35*district);
        a.color=mix(a.color,b.color,w);
        a.relief=mix(a.relief,b.relief,w);
        a.orm=mix(a.orm,b.orm,w);
    }
    if(slot>=3) {
        // Moisture gathers at the foot of a wall. Fine vertical runoff
        // breaks up repeated courses without distorting joints or masonry.
        float foot=1.-smoothstep(.02,.78,height+stain*.26);
        float runoff=octave(metres*vec2(3.,.2),1.,pixel*3.);
        a.color*=1.-foot*(.26+.17*runoff)+.085*runoff;
        a.orm.g=mix(a.orm.g,.71,.33*foot);
    }
    a.color*=1.+.23*district+.14*stain;
    a.orm.g=clamp(a.orm.g+.055*stain,.23,.99);
    return a;
}

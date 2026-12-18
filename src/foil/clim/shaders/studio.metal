#include <metal_stdlib>
using namespace metal;
struct Studio {
    float4 viewport; // physical width/height, seconds, tab
    float4 camera;   // horizontal/vertical orbit, distance, shape
    float4 material; // roughness, metallic, coat, preset
    float4 light;    // horizontal/vertical position, exposure, animation
    float4 explode;  // separation, selected layer, isolate, layer count
    float4 pointer;
    const device uint* layers[6];
    float4 rectangles[6]; // workbench logical bounds, 960 x 560
};
struct StudioVertex { float4 position [[position]]; };
vertex StudioVertex studio_vertex(uint vid [[vertex_id]]) {
    float2 p = float2((vid << 1) & 2, vid & 2);
    return {float4(p * 2.0 - 1.0, 0, 1)};
}
float3 environment(float3 d, float roughness) {
    float3 c = mix(float3(0.025,0.035,0.055),float3(0.24,0.30,0.38),smoothstep(-.3,.8,d.y));
    float blur = .045 + roughness * .32;
    c += float3(3.3,2.6,1.8) * exp(-pow((d.x+.45)/(.15+blur),2.0)-pow((d.y-.45)/(.5+blur),2.0));
    c += float3(.5,1.3,2.3) * exp(-pow((d.x-.75)/(.08+blur),2.0)-pow((d.y-.2)/(.65+blur),2.0));
    return c;
}
float3 studio_lighting(float3 p, float3 n, float3 v, float3 base,
                       float roughness, float metallic, float3 light) {
    float3 l = normalize(light-p), h = normalize(l+v);
    float nl = max(dot(n,l),0.0), nv = max(dot(n,v),.001), nh = max(dot(n,h),0.0);
    float a = max(.045,roughness*roughness), a2=a*a;
    float den=nh*nh*(a2-1.0)+1.0;
    float D=a2/(M_PI_F*den*den);
    float k=(roughness+1.0)*(roughness+1.0)/8.0;
    float G=(nl/(nl*(1-k)+k))*(nv/(nv*(1-k)+k));
    float3 f0=mix(float3(.04),base,metallic);
    float3 F=f0+(1-f0)*pow(1-max(dot(v,h),0.0),5.0);
    float3 diffuse=(1-metallic)*base/M_PI_F;
    float3 spec=D*G*F/max(4*nl*nv,.001);
    float3 reflected=environment(reflect(-v,n),roughness);
    float3 fresnel=f0+(1-f0)*pow(1-nv,5.0);
    return (diffuse+spec)*nl*float3(3.6,3.1,2.6)
         + reflected*fresnel*(1-.35*roughness)
         + base*(1-metallic)*(.09+.15*max(n.y,0.0));
}
// __NOTEBOOK__
float scene_distance(float3 p, int shape, float t) {
    float c=cos(t),s=sin(t); p.xz=float2(c*p.x-s*p.z,s*p.x+c*p.z);
    if(shape==0) return length(p)-.95;
    if(shape==1) {
        float tilt=.35*sin(t*.7), ct=cos(tilt), st=sin(tilt);
        p.xy=float2(ct*p.x-st*p.y,st*p.x+ct*p.y);
        return length(float2(length(p.xz)-.72,p.y))-.28;
    }
    float3 q=abs(p)-float3(.63,.72,.63);
    float box=length(max(q,0.0))+min(max(q.x,max(q.y,q.z)),0.0)-.17;
    return box + .035*sin(p.x*12+t)*sin(p.y*10)*sin(p.z*12);
}
float3 scene_normal(float3 p, int shape, float t) {
    const float e=.001;
    return normalize(float3(scene_distance(p+float3(e,0,0),shape,t)-scene_distance(p-float3(e,0,0),shape,t),
                            scene_distance(p+float3(0,e,0),shape,t)-scene_distance(p-float3(0,e,0),shape,t),
                            scene_distance(p+float3(0,0,e),shape,t)-scene_distance(p-float3(0,0,e),shape,t)));
}
float3 ray_direction(float2 uv, float3 ro) {
    float3 forward=normalize(-ro), right=normalize(cross(forward,float3(0,1,0)));
    float3 up=cross(right,forward);
    return normalize(forward*2.35+right*uv.x+up*uv.y);
}
float3 material_scene(float2 uv, constant Studio& u) {
    float time=u.viewport.z;
    float3 ro=normalize(float3(u.camera.x,u.camera.y,u.camera.z))*u.camera.z;
    float3 rd=ray_direction(uv,ro);
    float3 background=float3(.035,.045,.062)+.035*max(rd.y+.2,0.0);
    float floorT=(-1.12-ro.y)/rd.y;
    if(floorT>0 && rd.y<0) {
        float3 floorP=ro+rd*floorT;
        float grid=pow(max(abs(sin(floorP.x*3.0)),abs(sin(floorP.z*3.0))),40.0);
        float shadow=1.0-.65*exp(-dot(floorP.xz,floorP.xz)*.9);
        background=(float3(.075,.085,.10)+grid*.012)*shadow;
        background=mix(background,float3(.035,.045,.062),1-exp(-floorT*.035));
    }
    float b=dot(ro,rd), disc=b*b-dot(ro,ro)+2.25;
    if(disc<0) return background;
    float t=max(0.0,-b-sqrt(disc)), end=-b+sqrt(disc);
    int shape=int(u.camera.w);
    bool hit=false;
    for(int i=0;i<96 && t<end;i++) {
        float d=scene_distance(ro+rd*t,shape,time*.2);
        if(d<.0008) {hit=true;break;}
        t+=d*.85;
    }
    if(!hit) return background;
    float3 p=ro+rd*t, n=scene_normal(p,shape,time*.2), v=-rd;
    float a=time*.18;
    float3 light=float3(u.light.x*cos(a)+3.5*sin(a),u.light.y,3.5*cos(a)-u.light.x*sin(a));
    float rough=clamp(u.material.x,.035,1.0),metal=u.material.y;
    float3 color;
    if(int(u.viewport.w)==1) color=notebook_material(p,n,v,rough,metal,time,light);
    else {
        int preset=int(u.material.w);
        float3 base=preset==0 ? float3(.72,.77,.85) : preset==1 ? float3(.025,.28,.32)
                   : preset==2 ? float3(.72,.29,.095) : float3(.45,.25,.65);
        if(preset==3) base=.4+.32*cos(float3(0,2,4)+dot(n,v)*7+p.y*2);
        color=studio_lighting(p,n,v,base,rough,metal,light);
    }
    float coat=pow(max(dot(reflect(-normalize(light-p),n),v),0.0),120.0)*u.material.z;
    return color+coat*1.5;
}
float3 pane_scene(float2 uv, constant Studio& u) {
    float3 ro=float3(u.camera.x*.9,u.camera.y*.6,max(3.5,u.camera.z+1.2));
    float3 rd=ray_direction(uv,ro);
    float nearest=1e6; int selected=-1; float2 selectedUv=0;
    for(int i=0;i<int(u.explode.w);i++) {
        if(u.explode.z>.5 && i!=int(u.explode.y)) continue;
        float z=(float(i)-2.0)*u.explode.x*.30;
        float t=(z-ro.z)/rd.z;
        float3 p=ro+rd*t;
        float2 coord=float2(p.x/3.2+.5,.5-p.y/1.8666667)*float2(960,560);
        float4 r=u.rectangles[i];
        if(t>0 && t<nearest && all(coord>=r.xy) && all(coord<=r.zw)) {
            nearest=t; selected=i; selectedUv=coord;
        }
    }
    float3 bg=float3(.035,.045,.062)+.025*max(uv.y,0.0);
    if(selected<0) return bg;
    float4 r=u.rectangles[selected];
    float edge=min(min(selectedUv.x-r.x,r.z-selectedUv.x),min(selectedUv.y-r.y,r.w-selectedUv.y));
    float3 tint=int(u.explode.y)==selected ? float3(.95,.58,.22) : float3(.16,.29,.40);
    if(edge<1.4) return tint;
    uint2 texel=uint2(clamp(selectedUv*2,float2(0),float2(1919,1119)));
    uint rgba=u.layers[selected][texel.y*1920+texel.x];
    float4 tex=float4(rgba&255,(rgba>>8)&255,(rgba>>16)&255,rgba>>24)/255.;
    float3 pane=mix(float3(.055,.07,.095),tint,.055);
    float3 c=tex.rgb+pane*(1-tex.a);
    return c*(selected==int(u.explode.y)?1.15:.85);
}
// Full-window live-workbench transition. viewport.z is absolute time;
// pointer.xyz is [toggle time, starting amount, target amount]. No CPU camera
// animation or accumulated delta is involved. Reversals start at the current
// eased amount, preserving position when F3 is pressed during a transition.
float3 workbench_scene(float2 pixel, constant Studio& u) {
    float t=clamp((u.viewport.z-u.pointer.x)/.75,0.0,1.0);
    float amount=mix(u.pointer.y,u.pointer.z,t*t*(3.0-2.0*t));
    float2 screen=pixel/u.viewport.xy*2.0-1.0;
    screen.y=-screen.y;
    float height=3.2*u.camera.y/u.camera.x;
    float3 camera=float3(3.1,2.1,5.8);
    float2 perspective=screen*float2(u.viewport.x/u.viewport.y,1.0);
    float3 ro=mix(float3(screen.x*1.6,screen.y*height*.5,5.0),camera,amount);
    float3 rd=normalize(mix(float3(0,0,-1),ray_direction(perspective,camera),amount));
    float nearest=1e6; int selected=-1; float2 coord=0;
    for(int i=0;i<int(u.explode.w);i++) {
        float z=(float(i)-2.5)*.48*amount;
        float distance=(z-ro.z)/rd.z;
        float3 p=ro+rd*distance;
        float2 q=float2(p.x/3.2+.5,.5-p.y/height)*u.camera.xy;
        float4 bounds=u.rectangles[i];
        if(distance>0 && distance<nearest && all(q>=bounds.xy) && all(q<bounds.zw)) {
            nearest=distance; selected=i; coord=q;
        }
    }
    float3 background=float3(.018,.026,.042)*amount;
    if(selected<0) return background;
    uint2 size=uint2(u.camera.zw);
    uint2 texel=uint2(clamp(coord*float2(size)/u.camera.xy,float2(0),float2(size-1)));
    uint rgba=u.layers[selected][texel.y*size.x+texel.x];
    float4 tex=float4(rgba&255,(rgba>>8)&255,(rgba>>16)&255,rgba>>24)/255.0;
    float3 tint=selected==2 ? float3(.95,.53,.18) : float3(.2,.39,.58);
    float4 b=u.rectangles[selected];
    float edge=min(min(coord.x-b.x,b.z-coord.x),min(coord.y-b.y,b.w-coord.y));
    float3 backing=mix(float3(.035,.05,.075),tint,.09)*amount;
    float3 color=tex.rgb+backing*(1-tex.a);
    return mix(color,tint,amount*(1-smoothstep(.6,1.4,edge)));
}
// Historical pages are retained GPU buffers. Only absolute time and the
// timeline target change during travel; perspective is evaluated in Metal.
float4 history_texel(const device uint* data, uint2 p) {
    uint rgba=data[p.y*1560+p.x];
    return float4(rgba&255,(rgba>>8)&255,(rgba>>16)&255,rgba>>24)/255.0;
}
float4 history_sample(const device uint* data, float2 uv) {
    float2 q=clamp(uv*float2(1560,800)-.5,float2(0),float2(1559,799));
    uint2 p=uint2(q), next=min(p+1,uint2(1559,799));
    float2 f=fract(q);
    return mix(mix(history_texel(data,p),history_texel(data,uint2(next.x,p.y)),f.x),
               mix(history_texel(data,uint2(p.x,next.y)),history_texel(data,next),f.x),f.y);
}
float3 history_scene(float2 pixel, constant Studio& u) {
    float2 p=pixel/u.viewport.xy*float2(1200,760);
    float glow=exp(-dot((p-float2(470,280))/float2(500,350),(p-float2(470,280))/float2(500,350)));
    float3 bg=float3(.008,.015,.027)+glow*float3(.006,.025,.036);
    if(p.x<24 || p.x>876 || p.y<108 || p.y>648) return bg;
    float t=clamp((u.viewport.z-u.pointer.x)/.75,0.0,1.0);
    float position=mix(u.pointer.y,u.pointer.z,t*t*(3-2*t));
    float3 color=bg;
    for(int i=0;i<int(u.explode.w);i++) {
        float depth=position-float(i);
        if(depth<=-1.0) continue;
        float z=max(0.0,depth);
        float scale=1.0/(1.0+.14*z);
        float2 size=float2(780,400)*scale;
        float2 center=float2(438+18*z,418-38*z+max(0.0,-depth)*520);
        float2 uv=(p-center)/size+.5;
        if(any(uv<0) || any(uv>=1)) continue;
        float4 tex=history_sample(u.layers[i],uv);
        float dim=1.0/(1.0+.18*z);
        float3 pane=tex.rgb*dim;
        float edge=min(min(uv.x,1-uv.x)*size.x,min(uv.y,1-uv.y)*size.y);
        pane=mix(float3(.18,.43,.51)*dim,pane,smoothstep(.4,1.2,edge));
        color=mix(color,pane,clamp(1.0+depth,0.0,1.0));
    }
    return color;
}
fragment float4 studio_fragment(StudioVertex in [[stage_in]], constant Studio& u [[buffer(0)]]) {
    if(int(u.viewport.w)==4) return float4(history_scene(in.position.xy,u),1);
    if(int(u.viewport.w)==3) return float4(workbench_scene(in.position.xy,u),1);
    float2 p=in.position.xy/u.viewport.xy*float2(1200,760);
    float4 rect=int(u.viewport.w)==1 ? float4(24,104,540,532) : float4(24,104,816,532);
    float3 color=float3(.018,.024,.034);
    if(all(p>=rect.xy) && all(p<rect.xy+rect.zw)) {
        float2 uv=(p-rect.xy)/rect.zw*2-1;
        uv.x*=rect.z/rect.w; uv.y=-uv.y;
        color=int(u.viewport.w)==2 ? pane_scene(uv,u) : material_scene(uv,u);
        color=1-exp(-max(color,0.0)*u.light.z);
        float vignette=1.0-.12*dot((p-rect.xy)/rect.zw-.5,(p-rect.xy)/rect.zw-.5);
        color*=vignette;
    }
    return float4(color,1);
}

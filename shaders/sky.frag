#version 330 core
in vec2 vClip;
out vec4 frag;
uniform mat4 uInvVP;
uniform vec3 uCamera,uSkyTop,uSkyHorizon,uSunDir,uSunColor;
uniform sampler2D uCloud;
uniform float uNight,uTime;
float hash(vec2 x){return fract(sin(dot(x,vec2(127.1,311.7)))*43758.5453);}
void main(){
    vec4 farPoint=uInvVP*vec4(vClip,1,1);
    vec3 d=normalize(farPoint.xyz/farPoint.w-uCamera);
    float height=max(d.y,0.0);
    vec3 sky=mix(uSkyHorizon,uSkyTop,pow(height,0.52));
    float s=max(dot(d,uSunDir),0.0);
    float glow=pow(s,20.0);
    sky+=uSunColor*glow*(0.28+0.12*(1-uNight));
    sky+=mix(vec3(1.0,.90,.63),vec3(.70,.83,1.0),uNight)*smoothstep(.9995,.99984,s)*1.2;
    vec2 cloudUV=d.xz/(height+.40)*.21+vec2(uTime*.001,.05);
    float clouds=texture(uCloud,cloudUV).r;
    float mask=smoothstep(.53,.78,clouds)*smoothstep(.015,.18,height);
    sky=mix(sky,mix(uSkyHorizon*.75+vec3(.13),vec3(.09,.13,.21),uNight),mask*.71);
    vec2 stars=vec2(atan(d.z,d.x)*150.0,asin(clamp(d.y,-1,1))*150.0);
    vec2 cell=floor(stars),local=fract(stars)-.5;
    float star=step(.986,hash(cell))*(1-smoothstep(.02,.12,length(local)));
    sky+=star*uNight*vec3(.72,.82,1.0)*smoothstep(.06,.46,height)*(1-mask);
    frag=vec4(sky,1);
}

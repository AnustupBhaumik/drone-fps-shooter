#version 330 core
in vec3 vWorld,vNormal;
in vec2 vUV;
out vec4 frag;
uniform sampler2D uDiffuse,uNormalMap;
uniform vec3 uCamera,uSunDir,uSunColor,uAmbient,uFog,uTint,uViewDir;
uniform float uFogDensity,uShininess,uAlpha,uEmissive,uNight,uSpecular;
uniform int uGround,uTextured,uUnlit;
uniform vec3 uBlastPos;
uniform float uBlastStrength;
float fogFactor(float distanceToCamera,float altitude){
    // Distance haze with additional low-lying mist, starting outside the
    // immediate play area to keep nearby targets and the viewmodel clear.
    float heightDensity=.48+.52*exp(-max(altitude,0.0)*.12);
    return 1.0-exp(-pow(max(distanceToCamera-6.0,0.0)*uFogDensity*heightDensity,1.35));
}
void main(){
    vec4 tex=uTextured==1?texture(uDiffuse,vUV):vec4(1);
    if(tex.a<0.43) discard;
    vec3 base=tex.rgb*uTint;
    if(uGround==1){
        // Break up repeating ground tiles using a much larger colour variation.
        float macro=.93+.11*sin(vWorld.x*.12+sin(vWorld.z*.09))+.06*cos(vWorld.z*.19+vWorld.x*.11);
        base*=macro;
    }
    vec3 fromCamera=vWorld-uCamera;
    float dist=length(fromCamera);
    float fog=clamp(fogFactor(dist,vWorld.y),0.0,.96);
    // Shadow/marker geometry is a translucent overlay on the already fogged ground.
    if(uUnlit==1){frag=vec4(base,uAlpha*tex.a*(1.0-fog));return;}
    vec3 N=normalize(vNormal);
    if(uGround==1){
        vec3 tangentNormal=texture(uNormalMap,vUV).xyz*2.0-1.0;
        N=normalize(vec3(tangentNormal.x,tangentNormal.z,tangentNormal.y));
    }
    vec3 V=normalize(uCamera-vWorld);
    float diff=max(dot(N,uSunDir),0);
    vec3 H=normalize(uSunDir+V);
    float spec=pow(max(dot(N,H),0),uShininess)*diff*uSpecular;
    vec3 lit=base*(uAmbient+uSunColor*diff)+uSunColor*spec;
    // A broad, cheap player light at night.
    float spot=smoothstep(0.73,0.94,dot(normalize(fromCamera),uViewDir));
    lit+=uNight*base*vec3(1.0,0.91,0.74)*spot*max(dot(N,V),0)*1.7/(1+dist*dist*.012);
    vec3 fromBlast=uBlastPos-vWorld;
    float blastDist=dot(fromBlast,fromBlast);
    vec3 blastDir=fromBlast*inversesqrt(max(.001,blastDist));
    lit+=base*vec3(1.0,.47,.13)*max(.12,dot(N,blastDir))*uBlastStrength*3.8/(1.+.095*blastDist);
    lit+=base*uEmissive;
    frag=vec4(mix(lit,uFog,fog),uAlpha*tex.a);
}

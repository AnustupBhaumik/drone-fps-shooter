#version 330 core
in vec2 vUV;
in vec4 vColor;
in vec3 vWorld;
out vec4 frag;
uniform sampler2D uTexture;
uniform vec3 uCamera;
uniform float uFogDensity,uEmission;
void main(){
    frag=texture(uTexture,vUV)*vColor;
    // Fade effects through the same atmospheric haze as geometry. Screen-space
    // HUD and close viewmodel flash set uFogDensity=0 explicitly.
    float heightDensity=.48+.52*exp(-max(vWorld.y,0.0)*.12);
    float opticalDepth=max(length(vWorld-uCamera)-6.0,0.0)*uFogDensity*heightDensity;
    frag.a*=exp(-pow(opticalDepth,1.35));
    frag.rgb*=uEmission;
    if(frag.a<.008)discard;
}

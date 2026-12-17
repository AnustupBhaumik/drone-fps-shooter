#version 330 core
in vec2 vClip;
out vec4 frag;
uniform sampler2D uScene,uBloom;
uniform float uStrength;

void main(){
    vec2 uv=vClip*.5+.5;
    vec3 c=texture(uScene,uv).rgb+texture(uBloom,uv).rgb*uStrength;
    // Preserve the original display-space palette; compress only overbright
    // highlights with a soft shoulder rather than darkening the whole scene.
    const float shoulder=.85;
    c=max(c,vec3(0.0));
    vec3 high=shoulder+(1.0-shoulder)*(1.0-exp(-max(c-shoulder,0.0)/(1.0-shoulder)));
    frag=vec4(mix(c,high,step(vec3(shoulder),c)),1.0);
}

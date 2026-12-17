#version 330 core
in vec2 vClip;
out vec4 frag;
uniform sampler2D uScene;

vec3 extract(vec3 c){
    // Soft-knee extraction retains bright colored lights as well as white.
    float brightness=max(max(c.r,c.g),c.b);
    float soft=clamp(brightness-1.0+.25,0.0,.5);
    soft=soft*soft; // 4 * knee = 1; continuous at the threshold
    float contribution=max(brightness-1.0,soft)/max(brightness,.0001);
    return c*contribution;
}
void main(){
    vec2 uv=vClip*.5+.5;
    // Extract BEFORE averaging so small sparks and narrow tracers survive.
    vec2 d=.5/vec2(textureSize(uScene,0));
    vec3 c=extract(texture(uScene,uv+vec2(-d.x,-d.y)).rgb);
    c+=extract(texture(uScene,uv+vec2( d.x,-d.y)).rgb);
    c+=extract(texture(uScene,uv+vec2(-d.x, d.y)).rgb);
    c+=extract(texture(uScene,uv+vec2( d.x, d.y)).rgb);
    frag=vec4(c*.25,1.0);
}

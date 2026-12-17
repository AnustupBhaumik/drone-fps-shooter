#version 330 core
in vec2 vClip;
out vec4 frag;
uniform sampler2D uImage;
uniform int uHorizontal;

void main(){
    vec2 uv=vClip*.5+.5;
    vec2 pixel=1.0/vec2(textureSize(uImage,0));
    vec2 axis=uHorizontal==1?vec2(pixel.x,0):vec2(0,pixel.y);
    // Nine-tap Gaussian approximated with five bilinear-filtered fetches.
    vec3 c=texture(uImage,uv).rgb*.227027;
    c+=(texture(uImage,uv+axis*1.384615).rgb+texture(uImage,uv-axis*1.384615).rgb)*.316216;
    c+=(texture(uImage,uv+axis*3.230769).rgb+texture(uImage,uv-axis*3.230769).rgb)*.070270;
    frag=vec4(c,1.0);
}

#version 330 core
layout(location=0) in vec3 aPosition;
layout(location=1) in vec2 aUV;
layout(location=2) in vec4 aColor;
uniform mat4 uVP;
out vec2 vUV;
out vec4 vColor;
out vec3 vWorld;
void main(){vUV=aUV;vColor=aColor;vWorld=aPosition;gl_Position=uVP*vec4(aPosition,1);}

#version 450
layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNrm;
layout(location = 2) in vec3 inCol;
layout(push_constant) uniform PC { mat4 vp; vec4 tr; vec4 tint; } pc;   // tr = x, y, z and a turn about the vertical axis
layout(location = 0) out vec3 vNrm;
layout(location = 1) out vec3 vCol;
void main() {
    float c = cos(pc.tr.w), s = sin(pc.tr.w);
    mat3 R = mat3(c, 0.0, -s, 0.0, 1.0, 0.0, s, 0.0, c);
    vec3 w = R * inPos + pc.tr.xyz;
    gl_Position = pc.vp * vec4(w, 1.0);
    vNrm = R * inNrm;
    vCol = inCol * pc.tint.rgb;
}

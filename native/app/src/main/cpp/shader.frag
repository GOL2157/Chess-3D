#version 450
layout(location = 0) in vec3 vNrm;
layout(location = 1) in vec3 vCol;
layout(push_constant) uniform PC { mat4 vp; vec4 tr; vec4 tint; } pc;   // tint.a > 0.5 means flat colour, no lighting
layout(location = 0) out vec4 outColor;
void main() {
    vec3 n = normalize(vNrm);
    vec3 col;
    if (pc.tint.a > 0.5) {
        col = vCol;
    } else {
        vec3 L = normalize(vec3(-0.45, 1.0, 0.55));
        float d = max(dot(n, L), 0.0);
        float h = 0.5 + 0.5 * n.y;
        vec3 amb = mix(vec3(0.16, 0.14, 0.13), vec3(0.34, 0.37, 0.44), h);
        col = vCol * (amb + vec3(1.0, 0.95, 0.85) * d * 0.9);
    }
    outColor = vec4(pow(col, vec3(1.0 / 2.2)), 1.0);
}

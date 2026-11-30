#version 450
#extension GL_EXT_nonuniform_qualifier : require
layout(set = 0, binding = 0) uniform texture2D textures[];
layout(set = 0, binding = 2) uniform sampler samplers[];
layout(push_constant) uniform P { uint source; uint smp; float time; } p;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;
void main() {
    vec4 base = texture(sampler2D(textures[nonuniformEXT(p.source)], samplers[p.smp]), uv);
    float wave = 0.5 + 0.5 * sin(uv.x * 12.0 + p.time * 2.0);
    color = vec4(base.rgb * mix(0.6, 1.0, wave), 1.0);
}

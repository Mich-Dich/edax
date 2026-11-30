#version 450
#extension GL_EXT_nonuniform_qualifier : require
layout(set = 0, binding = 0) uniform texture2D textures[];
layout(set = 0, binding = 2) uniform sampler samplers[];
layout(push_constant) uniform P { uint source; uint smp; vec4 tint; } p;
layout(location = 0) out vec4 color;
void main() {
    if (p.source == 0xffffffffu) { color = p.tint; return; }
    color = texture(sampler2D(textures[nonuniformEXT(p.source)], samplers[p.smp]), vec2(0.5)) * p.tint;
}

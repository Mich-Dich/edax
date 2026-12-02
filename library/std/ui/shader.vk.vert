#version 450
// std::ui::vulkan's vertex shader: shader.vert for Vulkan (push constants, y down in clip space).
// The SPIR-V next to it is what std embeds; after a change:
//     glslangValidator -V --target-env vulkan1.3 shader.vk.vert -o shader.vk.vert.spv
layout(location = 0) in vec2 position;
layout(location = 1) in vec2 uv;
layout(location = 2) in vec4 color;
layout(location = 3) in vec4 local_half;
layout(location = 4) in vec4 shape;
layout(push_constant) uniform constants {
    vec2 screen;
} pc;
layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec4 v_color;
layout(location = 2) out vec4 v_local_half;
layout(location = 3) out vec4 v_shape;
void main() {
    v_uv = uv;
    v_color = color;
    v_local_half = local_half;
    v_shape = shape;
    gl_Position = vec4(position.x / pc.screen.x * 2.0 - 1.0, position.y / pc.screen.y * 2.0 - 1.0, 0.0, 1.0);
}

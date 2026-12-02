#version 450
// A point list from two vertex streams (std_vulkan_streams.ed, shaders_project): per vertex a position and a packed
// colour, per instance an offset and a 2x2 transform (two locations, one per column; written as two
// vec2s, because the validation layers report a mat2 input's second location as unused).
layout(location = 0) in vec2 position;
layout(location = 1) in vec4 color;
layout(location = 2) in vec2 offset;
layout(location = 3) in vec2 column0;
layout(location = 4) in vec2 column1;
layout(location = 0) out vec4 v_color;

void main() {
    gl_Position = vec4(mat2(column0, column1) * position + offset, 0.0, 1.0);
    gl_PointSize = 1.0;
    v_color = color;
}

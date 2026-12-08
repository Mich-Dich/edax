#version 460
#extension GL_EXT_ray_tracing : require

// The hit's barycentrics as red and green, and its instance's custom index as blue.
layout(location = 0) rayPayloadInEXT vec3 colour;
hitAttributeEXT vec2 bary;

void main() {
    colour = vec3(bary.x, bary.y, float(gl_InstanceCustomIndexEXT) / 255.0);
}

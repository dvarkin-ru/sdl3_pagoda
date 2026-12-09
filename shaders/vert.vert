#version 450 core

layout(location = 0) in vec3 in_pos;
layout(location = 1) in vec4 in_color;

layout(set = 0, binding = 0) readonly buffer Uniforms {
    mat4 projection;
} uniforms;

layout(location = 0) out vec4 out_color;

void main()
{
    gl_Position = uniforms.projection * vec4(in_pos, 1.0);
    out_color = in_color;
}

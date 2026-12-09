#version 450 core

layout(location = 0) in vec3 in_pos;
layout(location = 1) in vec4 in_color;   /* rgb albedo, a = emissive strength */
layout(location = 2) in float in_nidx;  /* face normal index (0..5) */

#define NUM_LIGHTS 16

layout(set = 0, binding = 0) readonly buffer Uniforms {
    mat4 projection;
    vec4 ambient;           /* rgb color, a intensity */
    vec4 dir_dir;           /* xyz direction toward the light, w unused */
    vec4 dir_color;         /* rgb color, a intensity */
    vec4 lights[NUM_LIGHTS];       /* xyz position, w intensity */
    vec4 light_colors[NUM_LIGHTS]; /* rgb color, a range */
} uniforms;

layout(location = 0) out vec4 out_color;

const vec3 NORMALS[6] = vec3[6](
    vec3(0.0, 1.0, 0.0),  vec3(0.0, -1.0, 0.0),
    vec3(1.0, 0.0, 0.0),  vec3(-1.0, 0.0, 0.0),
    vec3(0.0, 0.0, 1.0),  vec3(0.0, 0.0, -1.0)
);

void main()
{
    vec3 n = NORMALS[int(in_nidx + 0.5)];

    /* Cool ambient + moonlight directional term (Lambert). */
    vec3 lit = uniforms.ambient.rgb * uniforms.ambient.a;
    lit += uniforms.dir_color.rgb * uniforms.dir_color.a *
           max(dot(n, normalize(uniforms.dir_dir.xyz)), 0.0);

    /* Warm lantern point lights with smooth squared falloff. */
    for (int i = 0; i < NUM_LIGHTS; i++) {
        vec3 d = uniforms.lights[i].xyz - in_pos;
        float dist = length(d);
        float att = clamp(1.0 - dist / uniforms.light_colors[i].a, 0.0, 1.0);
        lit += uniforms.light_colors[i].rgb * (att * att * uniforms.lights[i].w);
    }

    vec3 alb = in_color.rgb;
    out_color = vec4(alb * lit + alb * in_color.a * 1.2, 1.0);
    gl_Position = uniforms.projection * vec4(in_pos, 1.0);
}
layout(std140) uniform data {
    mat4 clip;
    mat4 model;
    vec4 base_color;
    vec4 material; // unlit, alpha mode, alpha cutoff, double sided
    vec4 sampling; // address mode s/t, mirrored transform
};
#ifdef ICE_VERTEX_STAGE
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 uv;
layout(location = 3) in vec4 color;
out vec2 surface_uv;
out vec4 surface_color;
out vec3 surface_normal;
void vertex_main() {
    surface_uv = uv;
    surface_color = color;
    mat3 linear = mat3(model);
    // The cofactor matrix keeps normals upright under nonuniform scale, even when it is singular.
    surface_normal = mat3(cross(linear[1], linear[2]), cross(linear[2], linear[0]),
                          cross(linear[0], linear[1])) * normal;
    gl_Position = clip * vec4(position, 1);
    gl_Position.z = 2.0 * gl_Position.z - gl_Position.w;
}
#else
in vec2 surface_uv;
in vec4 surface_color;
in vec3 surface_normal;
uniform sampler2D ice_texture0;
out vec4 fragment_color;
vec3 to_linear(vec3 c) {
    return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(0.04045, c));
}
vec3 to_srgb(vec3 c) {
    c = clamp(c, 0.0, 1.0);
    return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c));
}
int address(int at, int size, float mode) {
    if (mode > 0.5 && mode < 1.5)
        return clamp(at, 0, size - 1);
    int period = mode > 1.5 ? 2 * size : size;
    at = ((at % period) + period) % period;
    return at < size ? at : period - 1 - at;
}
vec4 texel(ivec2 at, ivec2 size) {
    vec4 value = texelFetch(ice_texture0, ivec2(address(at.x, size.x, sampling.x),
                                                address(at.y, size.y, sampling.y)), 0);
    return vec4(to_linear(value.rgb), value.a);
}
// The engine samples stored bytes clamped. Filter here to blend in linear light and to repeat.
vec4 base_texture() {
    ivec2 size = textureSize(ice_texture0, 0);
    vec2 at = surface_uv * vec2(size) - 0.5;
    ivec2 corner = ivec2(floor(at));
    vec2 part = fract(at);
    return mix(mix(texel(corner, size), texel(corner + ivec2(1, 0), size), part.x),
               mix(texel(corner + ivec2(0, 1), size), texel(corner + ivec2(1, 1), size), part.x),
               part.y);
}
void fragment_main() {
    // A mirrored transform reverses the winding of an authored front face.
    bool front = gl_FrontFacing != (sampling.z > 0.5);
    if (!front && material.w < 0.5)
        discard;
    vec4 color = base_color * surface_color * base_texture();
    if (material.y > 0.5 && material.y < 1.5 && color.a < material.z)
        discard;
    if (material.y < 1.5)
        color.a = 1.0;
    if (material.x < 0.5) {
        // One fixed sun and an even fill, chosen by eye; lit materials carry no light of their own.
        vec3 normal = normalize(surface_normal) * (sampling.z > 0.5 ? -1.0 : 1.0);
        float sun = max(dot(front ? normal : -normal, normalize(vec3(0.4, 1.0, 0.3))), 0.0);
        color.rgb *= 0.35 + 0.65 * sun;
    }
    color.a = clamp(color.a, 0.0, 1.0);
    fragment_color = vec4(to_srgb(color.rgb) * color.a, color.a);
}
#endif

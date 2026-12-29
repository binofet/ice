layout(std140) uniform data { vec4 values[1024]; };
#ifdef ICE_VERTEX_STAGE
layout(location = 0) in vec3 position;
layout(location = 3) in vec4 tint;
out vec4 vertex_tint;
void     vertex_main() {
    vertex_tint   = tint;
    gl_Position   = vec4(position + values[0].xyz, 1);
    gl_Position.z = 2.0 * gl_Position.z - gl_Position.w;
}
#else
in vec4  vertex_tint;
out vec4 color;
void     fragment_main() { color = vertex_tint + values[1023]; }
#endif

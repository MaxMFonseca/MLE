#version 460

layout(location = 0) in vec4 color;
layout(location = 0) out vec4 out_color;
layout(location = 1) out vec4 out_others[2];

void main() {
    out_color = color;
    out_others[0] = 1 - color;
    out_others[1] = color * 4;
}

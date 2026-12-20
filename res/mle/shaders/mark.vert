#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/gbuffer.glsl"
#include "mle/shaders/marks.h"

MLE_PUSH(MarksPC, pc)

// A square on the ground around each GroundMark. The images of a view have a guard band, and a warning is drawn into a picture without it.

layout(constant_id = 0) const bool IS_WARNING = false;
layout(location = 0) out vec2 flat_place;  // As if the ground were flat. This one changes evenly, so it knows how large a pixel is.
layout(location = 1) flat out uint number;

void main() {
    number = gl_InstanceIndex;
    const MarkData m = pc.marks.data[number];
    const bool is_box = m.shape == MARK_BOX || m.shape == MARK_PICTURE;
    // A bit more, for ground that is not quite flat
    const vec2 half_size = (is_box ? m.size * 0.5 : m.size.xx) + 0.25;
    const uint corner = uint[](0, 1, 2, 2, 1, 3)[gl_VertexIndex];
    flat_place = half_size * vec2((corner & 1) != 0 ? 1 : -1, (corner & 2) != 0 ? 1 : -1);
    const vec2 pos = m.pos + vec2(m.front.y, -m.front.x) * flat_place.x + m.front * flat_place.y;
    gl_Position = view.view_proj * vec4(pos, m.z, 1);
    if (IS_WARNING) {
        gl_Position.xy *= view.size / view.visible;
    }
}

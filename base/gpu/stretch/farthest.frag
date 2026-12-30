#version 460

layout(std140, binding = 5) uniform Sizes {
    vec2 texel;
    vec2 cells;
};

layout(binding = 0) uniform sampler2D depth;

layout(location = 0) in vec2 place;
layout(location = 0) out float farthest;

const float CELL = 8.0;

void main()
{
    vec2 corner = floor(place * cells) * CELL;
    farthest = 0.0;
    for (float y = 1.0; y < CELL; y += 2.0)
        for (float x = 1.0; x < CELL; x += 2.0) {
            vec4 four = textureGather(depth, (corner + vec2(x, y)) * texel);
            farthest = max(farthest, max(max(four.x, four.y), max(four.z, four.w)));
        }
}

#version 460

layout(std140, binding = 5) uniform Sizes {
    vec2 texel;
    vec2 ratio;
    float strength;
    float flatness;
};

layout(binding = 0) uniform sampler2D picture;

layout(location = 0) in vec2 place;
layout(location = 0) out vec4 color;

void main()
{
    vec4 drawn = texture(picture, place * ratio);
    color = vec4(pow(drawn.rgb, vec3(strength)), drawn.a);
}

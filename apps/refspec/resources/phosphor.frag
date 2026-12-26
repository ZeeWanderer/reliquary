#version 450
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform Params {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec4 tint;
} u;
layout(binding = 1) uniform sampler2D source;

void main()
{
    // One half-resolution mask per instrument. Bilinear samples gather
    // adjacent strokes without filtering the full-resolution foreground.
    vec2 p = qt_TexCoord0;
    vec2 d = 1.0 / vec2(textureSize(source, 0));
    float nearLight = texture(source, p).a;
    vec2 a = d * vec2(1.12, 0.72);
    vec2 b = vec2(a.x, -a.y);
    float spill = texture(source,p+a).a + texture(source,p-a).a
                + texture(source,p+b).a + texture(source,p-b).a;
    vec2 edge = min(p, 1.0-p) / d;
    float mask = smoothstep(0.9, 2.0, min(edge.x, edge.y));
    float strength = (0.21*nearLight + 0.093*spill)*mask;
    fragColor = vec4(u.tint.rgb, 1.0) * (strength*u.qt_Opacity);
}

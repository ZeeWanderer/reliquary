#version 450
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform Params {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec4 tint;
    vec4 footprint;
} u;
layout(binding = 1) uniform sampler2D source;

void main()
{
    // One half-resolution mask per instrument. Bilinear samples gather
    // adjacent strokes without filtering the full-resolution foreground.
    vec2 p = qt_TexCoord0;
    float nearLight = texture(source, p).a;
    vec2 a = u.footprint.xy;
    vec2 b = vec2(a.x, -a.y);
    float spill = texture(source,p+a).a + texture(source,p-a).a
                 + texture(source,p+b).a + texture(source,p-b).a;
    vec2 edge = min(p, 1.0-p) * u.footprint.zw;
    float mask = smoothstep(0.9, 2.0, min(edge.x, edge.y));
    fragColor = u.tint * ((0.21*nearLight + 0.093*spill)*(mask*u.qt_Opacity));
}

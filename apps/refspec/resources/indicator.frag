#version 450
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform Params {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 extent;
    vec4 tint;
    float power;
    bool strip;
} u;

const vec3 seam = vec3(.059, .071, .078);
const vec3 white = vec3(1., 1., .976);

float bell(float x, float sigma)
{
    float d = x / sigma;
    return exp(-.5 * d * d);
}

float inside(float d)
{
    float w = max(.001, fwidth(d));
    return clamp(.5 - d / w, 0., 1.);
}

// Accumulate premultiplied coverage. Bloom reaches across the bevel,
// but the bright glass itself ends at the machined edge.
vec4 halo(float strength)
{
    return vec4(u.tint.rgb, 1.) * (strength * u.power);
}

vec4 corner(vec2 p)
{
    // Distances from the right and top edges of the key face, in logical
    // pixels. The outer 10 pixels of the quad leave room for the halo.
    vec2 q = vec2(u.extent.x - p.x, p.y) - 10.;
    float edge = length(max(3. - q, 0.)) - 3.;
    float joint = (q.x + q.y - 12.) * .707107;
    float d = max(max(edge + 1., joint), 0.);
    if (abs(q.x - q.y) > 10. && max(q.x,q.y) > 11.)
        d = length(vec2(min(q.x,q.y) - 1., max(q.x,q.y) - 11.));

    vec4 spill = halo(.31 * bell(d, 1.24) + .16 * bell(d, 3.45));
    vec3 wall = mix(seam, u.tint.rgb, .54 * spill.a);
    vec3 jointInk = mix(seam, u.tint.rgb, spill.a + .07 * u.power);
    float core = bell(length(q - 4.2), 2.1);
    vec3 smoke = mix(vec3(.145, .176, .196), white, .10 * core + .085 * bell(q.x - 1.7 * q.y, .9));
    vec3 glass = mix(smoke, mix(u.tint.rgb, white, .93 * core), u.power);
    glass = mix(glass, white, .30 * bell(q.y - 1.45, .32) + .12 * bell(edge + .6, .4));
    vec3 face = mix(wall, mix(jointInk, glass, inside(joint + .89)), inside(edge + 1.));
    return mix(spill, vec4(face, 1.), inside(max(edge, joint)));
}

vec4 pilot(vec2 p)
{
    vec2 q = p - .5 * u.extent;
    vec2 halfSize = vec2(.5 * u.extent.x - 6., 1.);
    float d = length(max(abs(q) - halfSize + .4, 0.)) - .4;
    float core = bell(q.x, halfSize.x * 1.05) * bell(q.y, .62);
    vec3 glass = mix(u.tint.rgb, mix(u.tint.rgb, white, .69), .19 + .76 * core);
    glass = mix(glass, u.tint.rgb * .8, .54 * min(1., q.y * q.y));
    glass = mix(glass, white, .31 * bell(q.y + .6, .25));
    vec4 spill = halo(.39 * bell(max(d,0.), 1.15) + .13 * bell(max(d,0.), 2.55));
    vec3 wall = mix(seam, u.tint.rgb, spill.a + .11 * bell(d, .33));
    vec3 rim = mix(q.y > 0. ? white : seam, u.tint.rgb, spill.a);
    vec4 bevel = mix(spill, vec4(rim, 1.) * .39, inside(d - 1.6));
    return mix(bevel, vec4(mix(wall, glass, inside(d)), 1.), inside(d - 1.));
}

void main()
{
    vec2 p = qt_TexCoord0 * u.extent;
    fragColor = u.qt_Opacity * (u.strip ? pilot(p) : corner(p));
}

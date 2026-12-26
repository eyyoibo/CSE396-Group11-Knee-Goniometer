/**
 * @file scene_shaders.hpp
 * @brief The GLSL programs of the 3D figure (OpenGL 3.3 core and OpenGL ES 3.0).
 *
 * All light is calculated in linear colours and written as sRGB by the shader.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#pragma once

namespace kg_view3d {

/** Moves a vertex with its joints; the same maths as kg_rig_vertex(). */
inline constexpr char kSkinning[] = R"(
layout(location = 0) in vec3 a_position;
layout(location = 1) in vec3 a_normal;
layout(location = 2) in uvec4 a_joint;
layout(location = 3) in vec4 a_weight;
layout(location = 4) in uvec4 a_surface; // material, occlusion, muscle, swell

uniform vec4 u_skin[JOINTS];     // see kg_rig_skin()
uniform float u_tension[TENSIONS]; // of each muscle, left and right
uniform mat4 u_view;

/** The movement of this vertex: cos, sin, y, z. */
vec4 joint_mix()
{
    vec4 q = a_weight.x * u_skin[a_joint.x] + a_weight.y * u_skin[a_joint.y]
           + a_weight.z * u_skin[a_joint.z] + a_weight.w * u_skin[a_joint.w];
    return vec4(q.x * q.x - q.y * q.y, 2.0 * q.x * q.y, q.x * q.z - q.y * q.w,
                q.y * q.z + q.x * q.w) / dot(q.xy, q.xy);
}

/** The place in the bind pose: outwards if its muscle is tense, inwards on a raised arm. */
vec3 shaped()
{
    int side = a_position.x > 0.0 ? 0 : 1;
    float arm = dot(a_weight, vec4(greaterThanEqual(a_joint, uvec4(FIRST_ARM))));
    float inwards = GIRDLE_IN + CAP_IN * smoothstep(CAP_LOW, CAP_HIGH, a_position.y);
    vec3 p = a_position + float(a_surface.w) / 255.0 * SWELL
                              * u_tension[2 * int(a_surface.z) + side] * a_normal;

    p.x -= (side == 0 ? arm : -arm) * u_tension[2 * GIRDLE_SHAPE + side] * inwards;
    return p;
}

vec3 moved(vec4 m, vec3 p)
{
    return vec3(p.x, m.x * p.y - m.y * p.z + m.z, m.y * p.y + m.x * p.z + m.w);
}
)";

inline constexpr char kShadowVertex[] = R"(
void main()
{
    gl_Position = u_view * vec4(moved(joint_mix(), shaped()), 1.0);
}
)";

inline constexpr char kShadowFragment[] = R"(
void main()
{
}
)";

inline constexpr char kBodyVertex[] = R"(
uniform float u_joint_value[JOINTS]; // brightness, or what belongs to the camera's leg
uniform vec4 u_material[MATERIALS];  // linear colour, roughness

out vec3 v_position;
out vec3 v_normal;
out vec4 v_material;
out vec2 v_surface; // occlusion, joint value

void main()
{
    vec4 m = joint_mix();
    int material = int(a_surface.x);
    float value = a_weight.x * u_joint_value[a_joint.x] + a_weight.y * u_joint_value[a_joint.y]
                + a_weight.z * u_joint_value[a_joint.z] + a_weight.w * u_joint_value[a_joint.w];

    v_position = moved(m, shaped());
    v_normal = vec3(a_normal.x, m.x * a_normal.y - m.y * a_normal.z,
                    m.y * a_normal.y + m.x * a_normal.z);
    v_material = u_material[material];
    v_surface = vec2(float(a_surface.y) / 255.0, value);
    gl_Position = u_view * vec4(v_position, 1.0);
}
)";

/** Colours of the empty studio, noise and the shadow of the key light. */
inline constexpr char kStudio[] = R"(
uniform vec2 u_size;       // of the picture, pixels
uniform vec4 u_glow;       // middle and radius of the light patch on the wall, pixels
uniform vec3 u_background; // sRGB, the colour around the figure

out vec4 out_color;

float noise(vec2 p)
{
    return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}

/** Half a step of an 8 bit colour: hides the bands of a slow gradient. */
vec3 dithered(vec3 srgb)
{
    return srgb + (noise(gl_FragCoord.xy) - 0.5) / 255.0;
}

vec3 to_srgb(vec3 c)
{
    c = clamp(c, 0.0, 1.0);
    return mix(12.92 * c, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c));
}

vec3 to_linear(vec3 c)
{
    return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(0.04045, c));
}

/** 0 at the edge of the picture: there everything has the colour of the window. */
float inside()
{
    vec2 to_edge = min(gl_FragCoord.xy, u_size - gl_FragCoord.xy) / (0.20 * u_size);
    vec2 s = smoothstep(0.0, 1.0, to_edge);
    return s.x * s.y;
}

/** The wall: the background colour with a soft patch of light behind the figure. */
vec3 wall()
{
    float d = length((gl_FragCoord.xy - u_glow.xy) / u_glow.zw);
    float lit = (1.0 - smoothstep(0.0, 1.0, d)) * inside();
    return u_background + lit * vec3(0.062, 0.072, 0.082);
}
)";

inline constexpr char kShadowLookup[] = R"(
uniform highp sampler2DShadow u_shadow_map;
uniform mat4 u_shadow_view;
uniform vec3 u_key_direction;

/** 1 = lit by the key light, 0 = in shadow. @p blur is in parts of the map. */
float key_shadow(vec3 position, vec3 normal, float blur)
{
    /* The light that only grazes the skin needs a larger step away from it: the blur is
     * 27 mm wide, and on a slope its edge would lie inside the body and draw stripes. */
    float grazing = 1.0 - clamp(dot(normal, u_key_direction), 0.0, 1.0);
    vec4 p = u_shadow_view * vec4(position + normal * (0.006 + 0.020 * grazing), 1.0);
    vec3 at = p.xyz * 0.5 + 0.5;
    float lit = 0.0;

    if (any(lessThan(at, vec3(0.0))) || any(greaterThan(at, vec3(1.0)))) {
        return 1.0;
    }
    at.z -= 0.0012;
    for (int i = 0; i < 28; i++) {
        float r = sqrt((float(i) + 0.5) / 28.0) * blur;
        float a = float(i) * 2.3999632;
        lit += texture(u_shadow_map, vec3(at.xy + r * vec2(cos(a), sin(a)), at.z));
    }
    return lit / 28.0;
}
)";

inline constexpr char kBodyFragment[] = R"(
in vec3 v_position;
in vec3 v_normal;
in vec4 v_material;
in vec2 v_surface;

uniform vec3 u_eye;
uniform vec3 u_fill_direction;
uniform vec3 u_rim_direction;
uniform float u_alpha;

const vec3 KEY = vec3(1.52, 1.49, 1.45);
const vec3 FILL = vec3(0.150, 0.165, 0.190);
const vec3 RIM = vec3(1.10, 1.22, 1.36);
const vec3 SKY = vec3(0.150, 0.162, 0.180);
const vec3 GROUND = vec3(0.060, 0.058, 0.056);

float highlight(vec3 n, vec3 v, vec3 l, float roughness, float f0)
{
    vec3 h = normalize(v + l);
    float a = roughness * roughness;
    float nl = max(dot(n, l), 0.0);
    float nv = max(dot(n, v), 0.05);
    float nh = max(dot(n, h), 0.0);
    float d = nh * nh * (a * a - 1.0) + 1.0;
    float k = 0.5 * a;
    float shape = a * a / (3.1415927 * d * d);
    float visible = 0.25 / ((nl * (1.0 - k) + k) * (nv * (1.0 - k) + k));
    float fresnel = f0 + (1.0 - f0) * pow(1.0 - max(dot(v, h), 0.0), 5.0);
    return min(shape * visible * fresnel, 8.0) * nl;
}

/** Light that reaches a matte surface; it goes a little round the edge. */
float wrapped(float n_dot_l, float wrap)
{
    return clamp((n_dot_l + wrap) / ((1.0 + wrap) * (1.0 + wrap)), 0.0, 1.0);
}

void main()
{
    vec3 n = normalize(gl_FrontFacing ? v_normal : -v_normal);
    vec3 v = normalize(u_eye - v_position);
    vec3 albedo = v_material.rgb;
    float roughness = clamp(v_material.a, 0.08, 1.0);
    float open = v_surface.x * mix(v_surface.x, 1.0, 0.4); // the hollows a little deeper
    float shadow = key_shadow(v_position, n, 0.0085);
    float facing = max(dot(n, v), 0.0);

    vec3 light = KEY * shadow * wrapped(dot(n, u_key_direction), 0.10) * mix(1.0, open, 0.6);
    light += FILL * wrapped(dot(n, u_fill_direction), 0.35) * open;
    light += mix(GROUND, SKY, 0.5 + 0.5 * n.y) * open;
    vec3 color = albedo * light;
    color += KEY * highlight(n, v, u_key_direction, roughness, 0.035) * shadow * open;
    color += FILL * highlight(n, v, u_fill_direction, roughness, 0.035) * open;

    /* The light from behind draws the outline against the dark wall. */
    float edge = pow(1.0 - facing, 3.0);
    float behind = max(dot(n, u_rim_direction), 0.0);
    color += RIM * open * (albedo * behind * 0.40 + edge * smoothstep(0.0, 0.7, behind) * 0.08);

    color *= v_surface.y;
    /* Bright places run softly into white. */
    color = mix(color, 1.0 - 0.3 * exp(-(color - 0.7) / 0.3), step(0.7, color));
    out_color = vec4(dithered(to_srgb(color)), u_alpha);
}
)";

/** The camera's leg: like glass, with a clear outline. */
inline constexpr char kGhostFragment[] = R"(
in vec3 v_position;
in vec3 v_normal;
in vec4 v_material;
in vec2 v_surface;

uniform vec3 u_eye;
uniform vec3 u_color; // sRGB

out vec4 out_color;

void main()
{
    float belongs = smoothstep(0.35, 0.95, v_surface.y);
    float facing = abs(dot(normalize(v_normal), normalize(u_eye - v_position)));
    float outline = 1.0 - smoothstep(0.18, 0.72, facing);

    if (belongs < 0.01) {
        discard;
    }
    out_color = vec4(mix(u_color, vec3(1.0), 0.12 * outline),
                     belongs * mix(0.38, 0.95, outline));
}
)";

inline constexpr char kWallVertex[] = R"(
void main()
{
    vec2 p = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1)) * 4.0 - 1.0;
    gl_Position = vec4(p, 0.0, 1.0);
}
)";

inline constexpr char kWallFragment[] = R"(
void main()
{
    out_color = vec4(dithered(wall()), 1.0);
}
)";

inline constexpr char kFloorVertex[] = R"(
uniform mat4 u_view;
uniform float u_middle; // z of the middle of the lit part

out vec3 v_position;

void main()
{
    vec2 p = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1)) * 2.0 - 1.0;
    v_position = vec3(p.x * 2.6, 0.0, u_middle + p.y * 2.6);
    gl_Position = u_view * vec4(v_position, 1.0);
}
)";

inline constexpr char kFloorFragment[] = R"(
in vec3 v_position;

uniform float u_middle;
uniform vec2 u_reach; // half of what is lit, along x and z
uniform vec4 u_from[CAPSULES]; // the body as a few capsules: end point, radius
uniform vec3 u_to[CAPSULES];
uniform float u_strength[CAPSULES];

/** Light from above that a capsule leaves over for a point of the floor. */
float left_open(vec3 p, vec3 a, vec3 b, float radius)
{
    vec3 along = b - a;
    vec3 from = p - a;
    float h = clamp(dot(from, along) / max(dot(along, along), 1e-6), 0.0, 1.0);
    vec3 d = h * along - from;
    float l = max(length(d), radius);
    float covered = clamp(max(0.0, d.y) * radius * radius / (l * l * l), 0.0, 1.0);
    float open = 1.0 - covered;
    return sqrt(open * open * open);
}

void main()
{
    vec2 from_middle = vec2(v_position.x, v_position.z - u_middle) / u_reach;
    float fade = (1.0 - smoothstep(0.15, 1.0, length(from_middle))) * inside();
    float open = 1.0;
    float shadow = key_shadow(v_position, vec3(0.0, 1.0, 0.0), 0.016);

    for (int i = 0; i < CAPSULES; i++) {
        open *= mix(1.0, left_open(v_position, u_from[i].xyz, u_to[i], u_from[i].w),
                    u_strength[i]);
    }
    vec3 lit = to_linear(vec3(0.262, 0.300, 0.338)) * open * mix(0.42, 1.0, shadow);
    out_color = vec4(dithered(mix(wall(), to_srgb(lit), fade)), 1.0);
}
)";

/** Lays a picture over the current one: a rendered one or a QImage. */
inline constexpr char kPictureFragment[] = R"(
uniform sampler2D u_picture;
uniform vec2 u_size;
uniform float u_alpha;
uniform bool u_image; // a QImage: starts at the top, blue comes first

out vec4 out_color; // premultiplied

void main()
{
    vec2 at = gl_FragCoord.xy / u_size;
    vec4 color = texture(u_picture, u_image ? vec2(at.x, 1.0 - at.y) : at);
    out_color = (u_image ? color.bgra : color) * u_alpha;
}
)";

} // namespace kg_view3d

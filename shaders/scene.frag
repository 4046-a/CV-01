#version 330 core
// scene.frag - faded Backrooms palette, procedural textures, grid AO,
// flashlight spot, heavy fog hiding every corner, film grain + vignette.
// All surface detail is algorithmic (hash/value noise, stripes, grids);
// no image, model or audio files are ever loaded.
in vec3 vWorldPos;
in vec3 vNormal;
in float vMat;

out vec4 FragColor;

uniform vec3  uViewPos;
uniform int   uNumLights;
uniform vec3  uLightPos[8];
uniform vec3  uLightCol[8];   // rgb * intensity
uniform vec3  uAmbient;
uniform vec3  uFogColor;
uniform float uFogDensity;
uniform float uTime;
uniform vec2  uResolution;
uniform float uFlashOn;
uniform vec3  uFlashDir;

const float CS = 4.0;    // cell size, must match Level.h

float hash21(vec2 p)
{
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}
float vnoise(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}
float fbm(vec2 p)
{
    float v = 0.0, a = 0.5;
    for (int i = 0; i < 4; ++i) { v += a * vnoise(p); p = p * 2.03 + 11.7; a *= 0.5; }
    return v;
}
float lines(vec2 uv, vec2 w)
{
    vec2 f = abs(fract(uv - 0.5) - 0.5) / fwidth(uv);
    float d = min(f.x / w.x, f.y / w.y);
    return clamp(1.0 - d, 0.0, 1.0);
}
// distance (0..0.5) to the nearest cell gridline in x/z
float cellEdgeDist(vec2 xz)
{
    vec2 f = abs(fract(xz / CS) - 0.5);
    return min(f.x, f.y);
}

void main()
{
    vec3 N = normalize(vNormal);
    int m = int(vMat + 0.5);
    vec3 albedo;

    if (m == 0)
    {
        // floor: olive-yellow #907d3f with faint grain, pale stains and seams;
        // light grid AO where the floor meets the walls
        float grain = (fbm(vWorldPos.xz * 4.1) - 0.5) * 0.03;
        float stain = smoothstep(0.60, 0.86, fbm(vWorldPos.xz * 0.5 + 7.3)) * 0.03;
        float seam  = lines(vWorldPos.xz / 2.0, vec2(1.1, 1.1)) * 0.10;
        float ao    = 0.55 + 0.45 * smoothstep(0.03, 0.16, cellEdgeDist(vWorldPos.xz));
        albedo = (vec3(0.565, 0.490, 0.247) + grain - stain) * (1.0 - seam) * ao;
    }
    else if (m == 2)
    {
        // wallpaper: faded dark yellow above a white lower band (30%)
        vec2 uv = abs(N.x) > 0.5 ? vec2(vWorldPos.z, vWorldPos.y)
                                 : vec2(vWorldPos.x, vWorldPos.y);
        // band boundary follows the cell floor height modulo LH=2.3
        float ratio = fract(vWorldPos.y / 2.3 + 0.05);
        float t = smoothstep(0.285, 0.315, ratio);   // <0.30 white wainscot
        vec3 wain = vec3(0.660, 0.655, 0.610);
        vec3 yel  = vec3(0.535, 0.465, 0.240);      // faded dark yellow
        vec3 wcol = mix(wain, yel, t);
        // faint stripe on the yellow part only
        wcol += (0.018 * sin(uv.x * 6.0) + 0.008 * sin(uv.x * 19.0 + uv.y * 0.8)) * t;
        // mottling + occasional faded smudged "old marks" (pure noise blobs)
        float blotch = (fbm(uv * 0.8) - 0.5) * 0.10;
        float mk = smoothstep(0.62, 0.80, vnoise(uv * 1.05)) *
                   smoothstep(0.40, 0.62, vnoise(uv * 0.27 + 7.7));
        wcol *= 1.0 - 0.20 * mk;
        wcol += blotch;
        // corners between adjacent wall cells pressed dark
        float along = abs(N.x) > 0.5 ? vWorldPos.x : vWorldPos.z;
        float e = abs(fract(along / CS) - 0.5);
        wcol *= 0.45 + 0.55 * smoothstep(0.0, 0.14, e);
        albedo = wcol;
    }
    else if (m == 1)
    {
        // ceiling tiles: near-#907d3f olive yellow, softened near every wall
        float seam   = lines(vWorldPos.xz, vec2(1.0, 1.0)) * 0.18;
        float blotch = (fbm(vWorldPos.xz * 0.6 + 3.1) - 0.5) * 0.05;
        float ao     = 0.60 + 0.40 * smoothstep(0.03, 0.15, cellEdgeDist(vWorldPos.xz));
        albedo = (vec3(0.602, 0.524, 0.275) + blotch) * (1.0 - seam) * ao;
    }
    else if (m == 3)
    {
        albedo = vec3(1.0, 0.98, 0.86) * (0.96 + 0.04 * sin(uTime * 31.0 + vWorldPos.x));
    }
    else if (m == 5)
    {
        albedo = vec3(0.55, 0.50, 0.38);
    }
    else
    {
        albedo = vec3(0.016, 0.015, 0.013);   // unused dark fallback
    }

    bool emissive = (m == 3 || m == 4);
    vec3 col = emissive ? albedo : albedo * uAmbient;

    if (!emissive)
    {
        // fluorescent point lights, inverse-distance falloff
        for (int i = 0; i < 8; ++i)
        {
            if (i >= uNumLights) break;
            vec3 Lv = uLightPos[i] - vWorldPos;
            float d = length(Lv);
            float att = 1.0 / (1.0 + 0.35 * d + 0.10 * d * d);
            float diff = max(dot(N, Lv / max(d, 0.001)), 0.0);
            col += albedo * diff * uLightCol[i] * att;
        }
        // flashlight: warm cone cast FROM the camera into the scene
        if (uFlashOn > 0.5)
        {
            vec3 toFrag = vWorldPos - uViewPos;
            float d = length(toFrag);
            vec3 dir = toFrag / max(d, 0.001);
            float cone = smoothstep(0.945, 0.994, dot(dir, normalize(uFlashDir)));
            float spill = smoothstep(0.80, 0.95, dot(dir, normalize(uFlashDir))) * 0.12;
            float fall = 1.0 / (1.0 + 0.010 * d * d);
            col += albedo * max(dot(N, -dir), 0.0) * (cone + spill) * fall * 3.1;
        }
    }

    // exponential-squared fog: distant corridors vanish completely
    float dist = length(uViewPos - vWorldPos);
    float fog = 1.0 - exp(-uFogDensity * uFogDensity * dist * dist);
    col = mix(col, uFogColor, clamp(fog, 0.0, 1.0));

    // desaturate everything slightly
    float lum = dot(col, vec3(0.299, 0.587, 0.114));
    col = mix(col, vec3(lum), 0.20);

    // animated film grain
    float g = hash21(gl_FragCoord.xy + vec2(uTime * 13.0, uTime * 7.0)) - 0.5;
    col += g * 0.035;

    // vignette: subtle corner darkening
    vec2 q = gl_FragCoord.xy / max(uResolution, vec2(1.0));
    float vig = smoothstep(0.9, 0.3, distance(q, vec2(0.5)));
    col *= 0.80 + 0.20 * vig;

    FragColor = vec4(col, 1.0);
}

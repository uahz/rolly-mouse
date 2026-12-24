#pragma once

// GLSL 3.3 shaders (OpenGL 3.3 core on Windows & Linux desktop, works with Mesa llvmpipe too)

static const char* MAIN_VS_SRC = R"GLSL(
#version 330
in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec3 vertexNormal;
in vec4 vertexColor;

uniform mat4 mvp;
uniform mat4 matModel;
uniform mat4 matNormal;
uniform mat4 matView;
uniform mat4 matProjection;

out vec3 fragPosition;
out vec2 fragTexCoord;
out vec3 fragNormal;
out vec4 fragColor;

void main() {
    vec4 wp = matModel * vec4(vertexPosition, 1.0);
    fragPosition = wp.xyz;
    fragTexCoord = vertexTexCoord;
    fragNormal = normalize(vec3(matNormal * vec4(vertexNormal, 1.0)));
    fragColor = vertexColor;
    gl_Position = mvp * vec4(vertexPosition, 1.0);
}
)GLSL";

static const char* MAIN_FS_SRC = R"GLSL(
#version 330
in vec3 fragPosition;
in vec2 fragTexCoord;
in vec3 fragNormal;
in vec4 fragColor;

uniform sampler2D texture0;
uniform vec4 colDiffuse;
uniform vec3 viewPos;
uniform vec3 lightDir;         // direction TO sun
uniform mat4 lightVP;
uniform sampler2D shadowMap;
uniform sampler2D uNormalMap;
uniform float uBumpStrength;

uniform vec4 uColor;
uniform float uSpec;
uniform float uShininess;
uniform float uWrap;
uniform float uMetal;
uniform float uFur;
uniform float uCloud;
uniform float uEmissive;
uniform float uSkyMode;
uniform float uSunset;
uniform float uAlpha;
uniform float uTime;
uniform float uShadowTexel;
uniform float uShadowStrength;
uniform vec2 uRes;

out vec4 finalColor;

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float vnoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

float cirrusFbm(vec2 p) {
    float v = 0.0, a = 0.5;
    for (int i = 0; i < 4; ++i) {
        v += a * vnoise(p);
        p = p * 2.13 + vec2(17.3, 9.1);
        a *= 0.5;
    }
    return v;
}

float ShadowFactor(vec3 normal, vec3 l) {
    if (uShadowStrength < 0.01) return 1.0;
    vec4 ls = lightVP * vec4(fragPosition, 1.0);
    vec3 sc = (ls.xyz / ls.w) * 0.5 + 0.5;
    if (sc.x <= 0.002 || sc.x >= 0.998 || sc.y <= 0.002 || sc.y >= 0.998 || sc.z >= 0.999 || sc.z <= 0.0) return 1.0;
    float ndotl = max(dot(normal, l), 0.0);
    float bias = 0.000018 + 0.000045 * (1.0 - ndotl);
    vec2 texel = vec2(uShadowTexel);
    // Fixed Vogel spiral 12-tap PCF: silky penumbra, zero per-pixel grain noise, 25% cheaper
    float sum = 0.0;
    const float goldenAngle = 2.39996323;
    for (int i = 0; i < 12; ++i) {
        float fi = float(i);
        float r = sqrt((fi + 0.5) / 12.0) * 2.85;
        float th = fi * goldenAngle;
        vec2 off = vec2(cos(th), sin(th)) * r * texel;
        float d = texture(shadowMap, sc.xy + off).r;
        sum += (sc.z - bias <= d) ? 1.0 : 0.0;
    }
    float s = sum / 12.0;
    vec2 edge = min(sc.xy, 1.0 - sc.xy);
    float border = smoothstep(0.0, 0.05, min(edge.x, edge.y));
    return mix(1.0, s, border * uShadowStrength);
}

vec3 SkyColor(vec3 dir, vec3 l) {
    float h = dir.y;
    vec3 cTop = mix(vec3(0.13, 0.38, 0.82), vec3(0.24, 0.18, 0.50), uSunset);
    vec3 cMid = mix(vec3(0.28, 0.59, 0.94), vec3(0.92, 0.43, 0.45), uSunset);
    vec3 cHor = mix(vec3(0.62, 0.79, 0.97), vec3(1.0, 0.74, 0.44), uSunset);
    vec3 col;
    if (h >= 0.0) {
        float t1 = smoothstep(0.0, 0.26, h);
        float t2 = smoothstep(0.20, 0.80, h);
        col = mix(cHor, cMid, t1);
        col = mix(col, cTop, t2);
    } else {
        col = mix(cHor, mix(vec3(0.62, 0.75, 0.92), vec3(0.65, 0.38, 0.48), uSunset), clamp(-h * 3.5, 0.0, 1.0));
    }
    // Soft drifting high-altitude cirrus clouds on the dome
    if (h > 0.02) {
        vec2 cp = dir.xz / (h + 0.14) * 1.6 + vec2(uTime * 0.008, uTime * 0.003);
        float n = cirrusFbm(cp);
        float wisp = smoothstep(0.52, 0.80, n) * smoothstep(0.02, 0.18, h) * (1.0 - smoothstep(0.55, 0.95, h));
        vec3 cloudCol = mix(vec3(1.0, 0.99, 0.97), vec3(1.0, 0.78, 0.72), uSunset);
        col = mix(col, cloudCol, wisp * 0.55);
    }
    float sunAmt = max(dot(dir, l), 0.0);
    col += mix(vec3(1.0, 0.86, 0.62), vec3(1.0, 0.62, 0.36), uSunset) * (pow(sunAmt, 20.0) * 0.20 + pow(sunAmt, 280.0) * 0.85);
    return col;
}

void main() {
    vec3 l = normalize(lightDir);
    if (uSkyMode > 0.5) {
        vec3 dir = normalize(fragPosition - viewPos);
        finalColor = vec4(SkyColor(dir, l), 1.0);
        return;
    }

    vec4 texel = texture(texture0, fragTexCoord);
    vec3 albedo = texel.rgb * colDiffuse.rgb * fragColor.rgb * uColor.rgb;
    float alpha = uAlpha * texel.a * colDiffuse.a * uColor.a;

    vec3 n = normalize(fragNormal);
    vec3 v = normalize(viewPos - fragPosition);
    if (!gl_FrontFacing && uCloud < 0.5) n = -n;

    // Tangent-space normal mapping via cotangent frame (no tangent buffer needed)
    if (uBumpStrength > 0.001 && uCloud < 0.5 && length(fragPosition - viewPos) < 45.0) {
        vec3 mapN = texture(uNormalMap, fragTexCoord).xyz * 2.0 - 1.0;
        mapN.xy *= uBumpStrength;
        vec3 dp1 = dFdx(fragPosition), dp2 = dFdy(fragPosition);
        vec2 duv1 = dFdx(fragTexCoord), duv2 = dFdy(fragTexCoord);
        vec3 dp2perp = cross(dp2, n);
        vec3 dp1perp = cross(n, dp1);
        vec3 T = dp2perp * duv1.x + dp1perp * duv2.x;
        vec3 B = dp2perp * duv1.y + dp1perp * duv2.y;
        float lenSq = max(max(dot(T, T), dot(B, B)), 1e-12);
        if (lenSq > 1e-9) {
            float invmax = inversesqrt(lenSq);
            vec3 Nn = n;
            n = normalize(mat3(T * invmax, B * invmax, Nn) * normalize(mapN));
        }
    }

    float dist = length(fragPosition - viewPos);
    vec3 fogDir = normalize(fragPosition - viewPos);
    vec3 hazeCol = SkyColor(normalize(vec3(fogDir.x, max(0.0, fogDir.y) * 0.3 + 0.02, fogDir.z)), l);

    if (uCloud > 0.5) {
        float ndl = dot(n, l);
        float wrapL = clamp((ndl + 0.62) / 1.62, 0.0, 1.0);
        vec3 sunCol = mix(vec3(1.06, 1.02, 0.96), vec3(1.18, 0.78, 0.62), uSunset);
        vec3 shadeTop = mix(vec3(0.76, 0.84, 0.96), vec3(0.62, 0.46, 0.68), uSunset);
        vec3 shadeBot = mix(vec3(0.54, 0.68, 0.90), vec3(0.72, 0.54, 0.68), uSunset);
        vec3 amb = mix(shadeBot, shadeTop, n.y * 0.5 + 0.5);
        vec3 col = albedo * (amb * 0.74 + sunCol * wrapL * 0.34);
        float rim = pow(1.0 - max(dot(n, v), 0.0), 3.0) * 0.08;
        col += rim * vec3(0.96, 0.94, 0.90);
        float haze = smoothstep(45.0, 240.0, dist);
        col = mix(col, hazeCol * 0.96, haze * 0.88);
        finalColor = vec4(clamp(col, 0.0, 1.0), alpha);
        return;
    }

    float shadow = ShadowFactor(n, l);
    float ndl = dot(n, l);
    float diff = clamp((ndl + uWrap) / (1.0 + uWrap), 0.0, 1.0);
    // Warm key light vs cool sky-blue fill light for cinematic separation
    vec3 sunTint = mix(vec3(1.08, 0.99, 0.86), vec3(1.32, 0.82, 0.50), uSunset);
    vec3 sunLight = sunTint * diff * shadow;
    vec3 skyAmb = mix(mix(vec3(0.38, 0.31, 0.25), vec3(0.46, 0.54, 0.67), n.y * 0.5 + 0.5),
                      mix(vec3(0.36, 0.24, 0.30), vec3(0.60, 0.38, 0.46), n.y * 0.5 + 0.5), uSunset);
    skyAmb *= mix(1.0, 0.78, uMetal);

    vec3 hVec = normalize(l + v);
    float specPow = pow(max(dot(n, hVec), 0.0), max(4.0, uShininess));
    vec3 specTint = mix(vec3(1.0), albedo * 1.4, uMetal);
    vec3 spec = specTint * specPow * uSpec * (0.18 + 0.82 * shadow);

    float fres = pow(1.0 - max(dot(n, v), 0.0), 4.0);
    vec3 envSpec = SkyColor(reflect(-v, n), l) * fres * uSpec * 0.30 * mix(vec3(1.0), albedo, uMetal);

    // Warm bounce fill from wooden decks below / opposite side (3-point lighting: key + fill + sky rim)
    vec3 fillDir = normalize(vec3(-l.x, 0.42, -l.z));
    float fillD = max(dot(n, fillDir), 0.0);
    vec3 bounce = mix(vec3(0.30, 0.24, 0.17), vec3(0.24, 0.15, 0.16), uSunset) * (0.40 + 0.60 * fillD);
    vec3 col = albedo * (sunLight + skyAmb + bounce) + spec + envSpec;

    // Silhouette rim separation light
    float rimBase = pow(1.0 - max(dot(n, v), 0.0), 3.5);
    col += vec3(0.95, 0.86, 0.72) * rimBase * clamp(ndl * 0.6 + 0.4, 0.0, 1.0) * (0.08 + 0.12 * uFur);

    if (uFur > 0.5) {
        float fRim = pow(1.0 - max(dot(n, v), 0.0), 2.6);
        float backLit = clamp(dot(-v, l) * 0.5 + 0.5, 0.0, 1.0);
        col += vec3(0.13, 0.11, 0.10) * fRim * (0.45 + 0.55 * backLit) * uFur;
    }

    col += albedo * uEmissive;
    col = mix(col, hazeCol, smoothstep(85.0, 390.0, dist) * 0.82);

    // Soft-knee highlight compression prevents yellows from clipping into flat neon lemon
    vec3 over = max(col - vec3(0.74), vec3(0.0));
    col = min(col, vec3(0.74)) + over / (1.0 + over * 2.2);
    col = max(col, vec3(0.0));
    vec3 mapped = col * col * (3.0 - 2.0 * clamp(col, 0.0, 1.0));
    col = mix(col, mapped, 0.16);
    float luma = dot(col, vec3(0.299, 0.587, 0.114));
    col = mix(vec3(luma), col, 1.07);
    col = clamp(col, 0.0, 1.0);
    finalColor = vec4(col, alpha);
}
)GLSL";

static const char* DEPTH_VS_SRC = R"GLSL(
#version 330
in vec3 vertexPosition;
uniform mat4 mvp;
void main() {
    gl_Position = mvp * vec4(vertexPosition, 1.0);
}
)GLSL";

static const char* DEPTH_FS_SRC = R"GLSL(
#version 330
out vec4 finalColor;
void main() {
    finalColor = vec4(1.0);
}
)GLSL";

#version 460
#extension GL_EXT_nonuniform_qualifier : enable

const float PI = 3.14159265359;

float DistributionGGX(vec3 N, vec3 H, float roughness);
float GeometrySchlickGGX(float NdotV, float roughness);
float GeometrySmith(vec3 N, vec3 V, vec3 L, float roughness);
vec3 fresnelSchlick(float cosTheta, vec3 F0);
vec3 fresnelSchlickRoughness(float cosTheta, vec3 F0, float roughness);

vec2 envBRDFApprox(float NdotV, float roughness);
vec3 multiBounceAO(float ao, vec3 albedo);
float specularOcclusion(float NdotV, float ao, float roughness);

layout (location = 0) in vec3 fragPos;
layout (location = 1) in vec3 fragNormal;
layout (location = 2) in vec3 viewPos;
layout (location = 3) in flat float fragExposure;
layout (location = 4) in flat vec3 fragAlbedo;
layout (location = 5) in flat float fragRoughness;
layout (location = 6) in flat float fragMetallic;
layout (location = 7) in flat float fragAO;
layout (location = 8) in flat vec4 fragEmissive;
layout (location = 9) in flat uint fragMaterialIdx;
layout (location = 10) in flat uint fragIdx;
layout (location = 11) in vec2 fragTexCoord;
layout (location = 12) in vec4 fragTangent;
layout (location = 13) in float fragViewDepth;
layout (location = 14) in flat uint fragCameraIdx;
layout (location = 15) in flat float fragGridCellSize;

layout (location = 0) out vec4 outColor;
#ifdef WRITE_IDS
layout (location = 1) out uint outEntityId;
#endif

vec3 toneMapACES(vec3 color);

vec3 applyGrid(vec3 albedo, vec2 coord, vec2 deriv);
float gridLine(vec2 coord, vec2 deriv, float widthPx);

uint selectCascade(float viewDepth);
float sampleDirectionalShadow(uint cascade, vec3 worldPos, vec3 N, vec3 L);

struct Material
{
    uint albedoIdx;
    uint normalIdx;
    uint roughnessIdx;
    uint metallicIdx;
    uint aoIdx;
    uint emissiveIdx;
    uint _padding[2];
};

layout (std430, set = 0, binding = 2) readonly buffer MaterialsBuffer {
    Material materials[];
} materialData;

struct DirectionalLight
{
    vec4 directionAndIntensity;
    vec4 colorAndEnabled;
};

#define kShadowCascadeCount 4
struct DirectionalShadow
{
    mat4 cascadeViewProjection[kShadowCascadeCount];
    vec4 splitDepths;
    // x = enabled, y = depth bias, z = normal offset, w = pcf radius
    vec4 params;
};

struct PointLight
{
    vec4 positionAndIntensity;
    vec4 colorAndEnabled;
    vec4 range;
};
vec3 calcPointLight(PointLight light, vec3 N, vec3 V, vec3 fragPos, vec3 albedo, float roughness, float metallic, vec3 F0);

#define kMaxPointShadows 4

struct PointShadow
{
    vec4  positionAndFar;
    // x = enabled, y = depth bias, z = normal offset, w = pcf radius
    vec4  params;
    uvec4 lightIndex;
};
struct PointShadowView
{
    PointShadow slots[kMaxPointShadows];
    uint count;
    float maxDistance;
    vec2 padding;
};
uint findPointShadowSlot(uint lightIndex);
float samplePointShadow(uint slot, vec3 worldPos, vec3 N);

#define kMaxCameraViews 2
#define kMaxPointLights 16
#define kPointShadowNear 0.05

layout (std430, set = 0, binding = 3) readonly buffer SceneBuffer {
    DirectionalLight sun;

    PointLight pointLights[kMaxPointLights];
    uint       pointLightCount;
    uint       _padding[3];

    DirectionalShadow directionalShadows[kMaxCameraViews];

    PointShadowView pointShadows[kMaxCameraViews];

    vec4 fogColorAndStrength;
    vec4 fogDistances;
} sceneData;

layout (set = 0, binding = 4) uniform samplerCube skyboxSampler;
layout (set = 0, binding = 5) uniform samplerCube irradianceSampler;
layout (set = 0, binding = 6) uniform samplerCube prefilteredEnvSampler;
layout (set = 0, binding = 7) uniform sampler2D brdfLutSampler;
layout (set = 0, binding = 8) uniform sampler2DArrayShadow shadowMapSampler;
layout (set = 0, binding = 9) uniform samplerCubeShadow pointShadowSamplers[kMaxPointShadows * kMaxCameraViews];
layout (set = 0, binding = 10) uniform sampler2D textures[];


void main()
{
    vec2 gridCoord = fragPos.xz / max(fragGridCellSize, 1e-4);
    vec2 gridDeriv = fwidth(gridCoord);

    Material material = materialData.materials[fragMaterialIdx];
    vec3  texAlbedo    = texture(textures[nonuniformEXT(material.albedoIdx)],    fragTexCoord).rgb;
    vec3  texNormal    = texture(textures[nonuniformEXT(material.normalIdx)],    fragTexCoord).rgb;
    float texRoughness = texture(textures[nonuniformEXT(material.roughnessIdx)], fragTexCoord).r;
    float texMetallic  = texture(textures[nonuniformEXT(material.metallicIdx)],  fragTexCoord).r;
    float texAO        = texture(textures[nonuniformEXT(material.aoIdx)],        fragTexCoord).r;
    vec3  texEmissive  = texture(textures[nonuniformEXT(material.emissiveIdx)],  fragTexCoord).rgb;

    vec3  albedo    = texAlbedo * fragAlbedo;
    float roughness = max(texRoughness * fragRoughness, 0.05);
    float metallic  = texMetallic * fragMetallic;
    float ao        = texAO * fragAO;
    vec3  emissive  = texEmissive * fragEmissive.rgb * fragEmissive.a;

    if (fragGridCellSize > 0.0)
        albedo = applyGrid(albedo, gridCoord, gridDeriv);

    vec3 Ng = normalize(fragNormal);
    vec3 N = Ng;
    vec3 T = fragTangent.xyz - dot(fragTangent.xyz, Ng) * Ng;
    float tLength = length(T);
    if (tLength > 1e-5)
    {
        T /= tLength;
        vec3 B = cross(Ng, T) * fragTangent.w;
        N = normalize(mat3(T, B, Ng) * (texNormal * 2.0 - 1.0));
    }
    
    vec3 V = normalize(viewPos - fragPos);
    vec3 R = reflect(-V, N);

    vec3 F0 = mix(vec3(0.04), albedo, metallic);

    float NdotV = max(dot(N, V), 1e-4);

    vec3 F_env = fresnelSchlickRoughness(NdotV, F0, roughness);
    vec3 kS_env = F_env;
    vec3 kD_env = (1.0 - kS_env) * (1.0 - metallic);

    const float ENV_SCALE_FACTOR = 10000.0;
    vec3 irradiance = texture(irradianceSampler, N).rgb * ENV_SCALE_FACTOR;
    vec3 diffuseIBL = irradiance * albedo;

    const float MAX_REFLECTION_LOD = 4.0;
    vec3 prefilteredColor = textureLod(prefilteredEnvSampler, R, roughness * MAX_REFLECTION_LOD).rgb * ENV_SCALE_FACTOR;
    vec2 brdf = envBRDFApprox(NdotV, roughness);
    vec3 specularIBL = prefilteredColor * (F0 * brdf.x + brdf.y);

    float horizon = clamp(1.0 + dot(R, Ng), 0.0, 1.0);
    specularIBL *= horizon * horizon;

    vec3 ambient = kD_env
    * diffuseIBL
    * multiBounceAO(ao, albedo)
    + specularIBL
    * specularOcclusion(NdotV, ao, roughness);

    vec3 L = normalize(-sceneData.sun.directionAndIntensity.xyz);
    float intensity = sceneData.sun.directionAndIntensity.w;
    vec3 lightColor = sceneData.sun.colorAndEnabled.rgb;
    bool enabled = sceneData.sun.colorAndEnabled.w > 0.5;

    vec3 Lo = vec3(0.0);
    if (enabled)
    {
        vec3 H = normalize(V + L);
        vec3 radiance = lightColor * intensity;

        vec3 F = fresnelSchlick(max(dot(H, V), 0.0), F0);
        float D = DistributionGGX(N, H, roughness);
        float G = GeometrySmith(N, V, L, roughness);

        vec3 numerator = D * G * F;
        float denominator = 4.0 * max(dot(N, V), 0.0) * max(dot(N, L), 0.0) + 0.0001;
        vec3 specular = numerator / denominator;

        vec3 kS = F;
        vec3 kD = (vec3(1.0) - kS) * (1.0 - metallic);

        float NdotL = max(dot(N, L), 0.0);
        float shadow = 1.0;
        float shadowFar = sceneData.directionalShadows[fragCameraIdx].splitDepths[kShadowCascadeCount - 1u];
        if (sceneData.directionalShadows[fragCameraIdx].params.x > 0.5 && fragViewDepth < shadowFar)
        {
            shadow = sampleDirectionalShadow(selectCascade(fragViewDepth), fragPos, N, L);
            shadow = mix(shadow, 1.0, smoothstep(shadowFar * 0.9, shadowFar, fragViewDepth));
        }

        Lo = (kD * albedo / PI + specular) * radiance * NdotL * shadow;
    }

    float pointShadowFar = sceneData.pointShadows[fragCameraIdx].maxDistance;
    bool usePointShadows = sceneData.pointShadows[fragCameraIdx].count > 0u && fragViewDepth < pointShadowFar;
    float pointShadowFade = usePointShadows ? smoothstep(pointShadowFar * 0.9, pointShadowFar, fragViewDepth) : 1.0;
    for (uint i = 0u; i < sceneData.pointLightCount; ++i)
    {
        vec3 contribution = calcPointLight(
            sceneData.pointLights[i],
            N,
            V,
            fragPos,
            albedo,
            roughness,
            metallic,
            F0
        );

        if (usePointShadows)
        {
            uint slot = findPointShadowSlot(i);
            if (slot != ~0u)
                contribution *= mix(samplePointShadow(slot, fragPos, N), 1.0, pointShadowFade);
        }

        Lo += contribution;
    }

    vec3 color = (Lo + ambient) * fragExposure + emissive;

    if (sceneData.fogColorAndStrength.w > 0.0)
    {
        float fog = smoothstep(sceneData.fogDistances.x, sceneData.fogDistances.y, fragViewDepth);
        color = mix(color, sceneData.fogColorAndStrength.rgb, fog * sceneData.fogColorAndStrength.w);
    }

    color = toneMapACES(color);
    color = pow(color, vec3(1.0 / 2.2));

    outColor = vec4(color, 1.0);

    #ifdef WRITE_IDS
    outEntityId = fragIdx;
    #endif
}



float DistributionGGX(vec3 N, vec3 H, float roughness)
{
    float a = roughness * roughness;
    float a2 = a * a;
    float NdotH = max(dot(N, H), 0.0);
    float NdotH2 = NdotH * NdotH;

    float nom = a2;
    float denom = (NdotH2 * (a2 - 1.0) + 1.0);
    denom = PI * denom * denom;

    return nom / denom;
}

float GeometrySchlickGGX(float NdotV, float roughness)
{
    float r = (roughness + 1.0);
    float k = (r * r) / 8.0;

    float nom = NdotV;
    float denom = NdotV * (1.0 - k) + k;

    return nom / denom;
}

float GeometrySmith(vec3 N, vec3 V, vec3 L, float roughness)
{
    float NdotV = max(dot(N, V), 0.0);
    float NdotL = max(dot(N, L), 0.0);
    float ggx2 = GeometrySchlickGGX(NdotV, roughness);
    float ggx1 = GeometrySchlickGGX(NdotL, roughness);

    return ggx1 * ggx2;
}

vec3 fresnelSchlick(float cosTheta, vec3 F0)
{
    return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

vec3 fresnelSchlickRoughness(float cosTheta, vec3 F0, float roughness)
{
    return F0 + (max(vec3(1.0 - roughness), F0) - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

vec2 envBRDFApprox(float NdotV, float roughness)
{
    const vec4 c0 = vec4(-1.0, -0.0275, -0.572, 0.022);
    const vec4 c1 = vec4( 1.0,  0.0425,  1.04, -0.04);
    vec4 r = roughness * c0 + c1;
    float a004 = min(r.x * r.x, exp2(-9.28 * NdotV)) * r.x + r.y;
    return vec2(-1.04, 1.04) * a004 + r.zw;
}

vec3 multiBounceAO(float ao, vec3 albedo)
{
    vec3 a = 2.0404 * albedo - 0.3324;
    vec3 b = -4.7951 * albedo + 0.6417;
    vec3 c = 2.7552 * albedo + 0.6903;
    return max(vec3(ao), ((ao * a + b) * ao + c) * ao);
}

float specularOcclusion(float NdotV, float ao, float roughness)
{
    return clamp(pow(NdotV + ao, exp2(-16.0 * roughness - 1.0)) - 1.0 + ao, 0.0, 1.0);
}

vec3 toneMapACES(vec3 color)
{
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return clamp((color * (a * color + b)) / (color * (c * color + d) + e), 0.0, 1.0);
}

vec3 applyGrid(vec3 albedo, vec2 coord, vec2 deriv)
{
    const float kMajorEvery = 10.0;
    const vec3  kAxisXColor = vec3(0.80, 0.15, 0.15);
    const vec3  kAxisZColor = vec3(0.15, 0.30, 0.85);

    float minor = gridLine(coord, deriv, 1.0);
    float major = gridLine(coord / kMajorEvery, deriv / kMajorEvery, 1.5);

    vec3 color = mix(albedo, albedo * 0.45, minor);
    color = mix(color, albedo * 0.15, major);

    vec2 safeDeriv = max(deriv, vec2(1e-6));
    float axisX = 1.0 - clamp(abs(coord.y) / safeDeriv.y / 2.0, 0.0, 1.0); // the X axis is the line z = 0
    float axisZ = 1.0 - clamp(abs(coord.x) / safeDeriv.x / 2.0, 0.0, 1.0); // the Z axis is the line x = 0
    color = mix(color, kAxisXColor, axisX);
    color = mix(color, kAxisZColor, axisZ);
    return color;
}

float gridLine(vec2 coord, vec2 deriv, float widthPx)
{
    vec2 safeDeriv = max(deriv, vec2(1e-6));
    vec2 dist = abs(fract(coord - 0.5) - 0.5) / safeDeriv;
    float line = 1.0 - clamp(min(dist.x, dist.y) / widthPx, 0.0, 1.0);

    float fade = 1.0 - smoothstep(0.15, 0.5, max(safeDeriv.x, safeDeriv.y));
    return line * fade;
}

vec3 calcPointLight(PointLight light, vec3 N, vec3 V, vec3 fragPos, vec3 albedo, float roughness, float metallic, vec3 F0)
{
    if (light.colorAndEnabled.w < 0.5)
    return vec3(0.0);

    vec3  lightPos  = light.positionAndIntensity.xyz;
    float intensity = light.positionAndIntensity.w;
    vec3  lightColor = light.colorAndEnabled.rgb;
    float range     = light.range.x;

    vec3  toLight  = lightPos - fragPos;
    float distance = length(toLight);

    if (distance > range)
        return vec3(0.0);

    vec3 L = toLight / max(distance, 0.0001);
    vec3 H = normalize(V + L);

    float attenuation = 1.0 / max(distance * distance, 0.0001);
    float rangeFade   = clamp(1.0 - pow(distance / range, 4.0), 0.0, 1.0);
    rangeFade *= rangeFade;
    vec3  radiance    = lightColor * intensity * attenuation * rangeFade;

    vec3  F = fresnelSchlick(max(dot(H, V), 0.0), F0);
    float D = DistributionGGX(N, H, roughness);
    float G = GeometrySmith(N, V, L, roughness);

    vec3  numerator   = D * G * F;
    float denominator = 4.0 * max(dot(N, V), 0.0) * max(dot(N, L), 0.0) + 0.0001;
    vec3  specular    = numerator / denominator;

    vec3 kS = F;
    vec3 kD = (vec3(1.0) - kS) * (1.0 - metallic);

    float NdotL = max(dot(N, L), 0.0);
    return (kD * albedo / PI + specular) * radiance * NdotL;
}

uint selectCascade(float viewDepth)
{
    for (uint i = 0u; i < kShadowCascadeCount - 1u; ++i)
        if (viewDepth < sceneData.directionalShadows[fragCameraIdx].splitDepths[i])
            return i;

    return kShadowCascadeCount - 1u;
}

float sampleDirectionalShadow(uint cascade, vec3 worldPos, vec3 N, vec3 L)
{
    DirectionalShadow shadowView = sceneData.directionalShadows[fragCameraIdx];
    float normalOffset = shadowView.params.z;
    vec4 lightClip = shadowView.cascadeViewProjection[cascade] * vec4(worldPos + N * normalOffset, 1.0);
    vec3 ndc = lightClip.xyz / lightClip.w;

    if (ndc.z > 1.0 || ndc.z < 0.0)
    return 1.0;

    vec2 uv = vec2(0.5 + 0.5 * ndc.x, 0.5 - 0.5 * ndc.y);
    if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0))))
    return 1.0;

    float NdotL = max(dot(N, L), 0.0);
    float bias = shadowView.params.y * (1.0 + (1.0 - NdotL) * 2.0) * float(cascade + 1u);
    float reference = ndc.z - bias;

    vec2 texel = 1.0 / vec2(textureSize(shadowMapSampler, 0).xy);
    int radius = int(shadowView.params.w);

    float sum = 0.0;
    for (int y = -radius; y <= radius; ++y)
        for (int x = -radius; x <= radius; ++x)
            sum += texture(
                shadowMapSampler,
                vec4(uv + vec2(x, y) * texel,
                float(fragCameraIdx * kShadowCascadeCount + cascade),
                reference));

    int width = 2 * radius + 1;
    return sum / float(width * width);
}

uint findPointShadowSlot(uint lightIndex)
{
    for (uint slot = 0; slot < sceneData.pointShadows[fragCameraIdx].count; ++slot)
        if (sceneData.pointShadows[fragCameraIdx].slots[slot].lightIndex.x == lightIndex)
            return slot;

    return ~0u;
}

float samplePointShadow(uint slot, vec3 worldPos, vec3 N)
{
    PointShadow shadowSlot = sceneData.pointShadows[fragCameraIdx].slots[slot];

    uint cube = fragCameraIdx * kMaxPointShadows + slot;
    if (shadowSlot.params.x < 0.5)
        return 1.0;

    vec3  lightPos     = shadowSlot.positionAndFar.xyz;
    float farPlane     = shadowSlot.positionAndFar.w;
    float normalOffset = shadowSlot.params.z;
    vec3  v = (worldPos + N * normalOffset) - lightPos;

    float d = max(abs(v.x), max(abs(v.y), abs(v.z)));
    if (d > farPlane || d < kPointShadowNear)
        return 1.0;

    float biased = max(d - shadowSlot.params.y, kPointShadowNear);
    float reference = farPlane * (biased - kPointShadowNear) / ((farPlane - kPointShadowNear) * biased);

    float sum = texture(pointShadowSamplers[cube], vec4(v, reference));
    if (shadowSlot.params.w < 0.5)
        return sum;

    vec3 dir = normalize(v);
    vec3 helper = abs(dir.y) > 0.99 ? vec3(0.0, 0.0, 1.0) : vec3(0.0, 1.0, 0.0);
    vec3 t = normalize(cross(helper, dir));
    vec3 b = cross(dir, t);

    float spread = shadowSlot.params.w * d * 2.0
    / float(textureSize(pointShadowSamplers[cube], 0).x);

    sum += texture(pointShadowSamplers[cube], vec4(v + t * spread, reference));
    sum += texture(pointShadowSamplers[cube], vec4(v - t * spread, reference));
    sum += texture(pointShadowSamplers[cube], vec4(v + b * spread, reference));
    sum += texture(pointShadowSamplers[cube], vec4(v - b * spread, reference));

    if (shadowSlot.params.w < 1.5)
        return sum / 5.0;

    sum += texture(pointShadowSamplers[cube], vec4(v + (t + b) * spread, reference));
    sum += texture(pointShadowSamplers[cube], vec4(v - (t + b) * spread, reference));
    sum += texture(pointShadowSamplers[cube], vec4(v + (t - b) * spread, reference));
    sum += texture(pointShadowSamplers[cube], vec4(v - (t - b) * spread, reference));
    return sum / 9.0;
}

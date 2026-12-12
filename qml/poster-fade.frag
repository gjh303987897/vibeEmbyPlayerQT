#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float textFadeStart;
    vec4 leftTint;
    vec4 centerTint;
    vec4 rightTint;
    vec4 edgeOverlay;
};

void main()
{
    float x = qt_TexCoord0.x;
    // Match the horizontal gradient and premultiplied overlay below the artwork.
    vec4 tint = mix(leftTint, centerTint, min(2.0 * x, 1.0));
    tint = mix(tint, rightTint, max(2.0 * x - 1.0, 0.0));
    vec4 edge = edgeOverlay + tint * (1.0 - edgeOverlay.a);

    // Keep the synopsis dark while fading the unobstructed artwork earlier.
    float start = textFadeStart * (1.0 - smoothstep(0.42, 0.85, x));
    float coverage = smoothstep(start, 1.0, qt_TexCoord0.y);
    fragColor = edge * (coverage * qt_Opacity);
}

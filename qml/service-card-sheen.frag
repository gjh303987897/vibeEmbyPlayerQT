#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 cardSize;
    float cornerRadius;
    float peakOpacity;
    float slant;
    float halfBandWidth;
    float bandCenter;
};

float coverage(float insideDistance)
{
    return clamp(0.5 + insideDistance / max(fwidth(insideDistance), 0.0001), 0.0, 1.0);
}

void main()
{
    vec2 pixel = qt_TexCoord0 * cardSize;
    vec2 inset = min(pixel, cardSize - pixel) - vec2(1.0);
    float radius = max(0.001, min(cornerRadius, min(cardSize.x, cardSize.y) * 0.5 - 1.0));
    vec2 corner = min(inset / radius, vec2(1.0));
    float difference = corner.x - corner.y;
    float roundedEdge = 2.0 * (corner.x + corner.y) - 1.0 - difference * difference;
    float tileCoverage = coverage(min(roundedEdge * radius, min(inset.x, inset.y)));

    float horizontal = pixel.x - bandCenter;
    float bandEdge = halfBandWidth - horizontal + (0.5 - qt_TexCoord0.y) * slant;
    float gradient = max(0.0, 1.0 - abs(horizontal) / halfBandWidth);
    float alpha = gradient * coverage(bandEdge) * tileCoverage * peakOpacity * qt_Opacity;
    fragColor = vec4(alpha);
}

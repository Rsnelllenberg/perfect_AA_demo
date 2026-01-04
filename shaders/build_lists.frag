#version 450

in flat int vTriIndex;
layout(location = 0) out vec4 outDummy;

// Define Node type outside the buffer block (required by many drivers)
struct Node {
    int triIndex;
    int next;
};

layout(std430, binding = 1) buffer PixelHeads { int head[]; };
layout(std430, binding = 2) buffer NodePool { Node nodes[]; };

layout(binding = 3, offset = 0) uniform atomic_uint nodeCounter;

uniform ivec2 uResolution;

void main() {
    ivec2 pix = ivec2(gl_FragCoord.xy);
    int idx = pix.y * uResolution.x + pix.x;

    uint node = atomicCounterIncrement(nodeCounter);
    nodes[node].triIndex = vTriIndex;

    int old = atomicExchange(head[idx], int(node));
    nodes[node].next = old;

    outDummy = vec4(0.4f, 0.3f, 0.4f, 1.0f);
}
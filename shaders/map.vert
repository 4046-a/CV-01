#version 330 core
// map.vert - top-down floor plan for the corner minimap.
// aPos.xy is world XZ; aCol carries a region id packed as a float.
layout (location = 0) in vec2 aPos;      // world x,z
layout (location = 1) in float aKind;    // 0 open floor, 1 wall footprint, 2 player marker

uniform mat4 uMapProj;                   // orthographic top-down, centred on player
out float vKind;

void main()
{
    vKind = aKind;
    gl_Position = uMapProj * vec4(aPos.x, aPos.y, 0.0, 1.0);
}

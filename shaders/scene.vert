#version 330 core
// scene.vert - world-space pass-through for the Backrooms scene
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;
layout (location = 2) in float aMat;   // 0 carpet, 1 ceiling, 2 wall, 3 lamp, 5 item

uniform mat4 uProjView;
uniform mat4 uModel;

out vec3 vWorldPos;
out vec3 vNormal;
out float vMat;

void main()
{
    vec4 wp = uModel * vec4(aPos, 1.0);
    vWorldPos = wp.xyz;
    vNormal   = mat3(uModel) * aNormal;
    vMat      = aMat;
    gl_Position = uProjView * wp;
}

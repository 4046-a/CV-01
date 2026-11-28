#version 330 core
// map.frag - flat colours for the corner minimap (no lighting, no fog)
in float vKind;
out vec4 FragColor;

void main()
{
    int k = int(vKind + 0.5);
    vec3 c;
    if (k == 0)      c = vec3(0.800, 0.800, 0.785);   // walkable floor (white)
    else if (k == 1) c = vec3(0.160, 0.160, 0.175);   // wall / solid (visible grey, not pure black)
    else if (k == 2) c = vec3(1.000, 0.320, 0.220);   // player marker
    else if (k == 3) c = vec3(0.850, 0.620, 0.200);   // legacy marker
    else if (k == 4) c = vec3(0.250, 0.950, 0.350);   // flashlight ON
    else if (k == 5) c = vec3(0.070, 0.070, 0.075);   // HUD frame
    else             c = vec3(0.500, 0.100, 0.100);   // flashlight OFF
    FragColor = vec4(c, 1.0);
}

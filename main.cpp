// =====================================================================
//  main.cpp - "The Backrooms" first-person low-horror scene (v4)
//  C++ / OpenGL 3.3 core / GLAD / GLFW / GLM  (VS2022, x64)
//
//  Single maze map, deliberately eerie:
//   - endless repeated corridors/corners, narrow pinch passages,
//     slight floor misalignments and sagging ceilings (static, empty)
//   - elevation pockets (ramps) evenly scattered across the map
//   - sparse fluorescent lamps (~16 m apart) as distance-attenuated point
//     lights: every lamp flickers once per 3 s at a random moment per cycle
//   - heavy exponential fog: nothing beyond a corner is ever visible
//   - faded dark-yellow walls over white wainscot, olive #907d3f floor and
//     ceiling, global film grain + vignette, low saturation
//   - ambient floor raised so the border walls are never fully black
//   - flashlight on key J (HUD indicator top-left), fullscreen on O
//   - FPS + camera XYZ in the title bar, corner minimap
//  No dynamic objects: nothing moves except light, grain and the player.
// =====================================================================
#include <windows.h>   // must precede glad (APIENTRY)

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include "include/Shader.h"
#include "include/Camera.h"
#include "include/Level.h"

#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <random>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static const float EYE_H   = 1.65f;
static const float PRADIUS = 0.45f;
static const int   MAXL    = 8;

static const glm::vec3 FOG_COLOR(0.115f, 0.114f, 0.108f);
static const float     FOG_DENSITY = 0.070f;    // swallows every distant corridor

static Camera g_camera;
static bool   g_firstMouse = true;
static double g_lastX = 0.0, g_lastY = 0.0;

static void mouse_callback(GLFWwindow*, double xpos, double ypos)
{
    if (g_firstMouse) { g_lastX = xpos; g_lastY = ypos; g_firstMouse = false; return; }
    float xo = (float)(xpos - g_lastX), yo = (float)(g_lastY - ypos);
    g_lastX = xpos; g_lastY = ypos;
    g_camera.ProcessMouseMovement(xo, yo);
}
static void scroll_callback(GLFWwindow*, double, double yoff)
{
    g_camera.ProcessMouseScroll((float)yoff);
}
static void framebuffer_size_callback(GLFWwindow*, int w, int h)
{
    glViewport(0, 0, w, h);
}

static std::string exeDirectory()
{
    char buf[MAX_PATH];
    DWORD n = GetModuleFileNameA(NULL, buf, MAX_PATH);
    std::string p(buf, n);
    size_t s = p.find_last_of("\\/");
    return (s == std::string::npos) ? std::string(".") : p.substr(0, s);
}
static bool fileExists(const std::string& p)
{
    std::ifstream f(p.c_str());
    return f.good();
}
static std::string findShader(const std::string& file)
{
    std::vector<std::string> bases;
    bases.push_back("shaders");
    bases.push_back("../shaders");
    std::string dir = exeDirectory();
    for (int up = 0; up < 8; ++up)
    {
        bases.push_back(dir + "\\shaders");
        dir = dir + "\\..";
    }
    for (size_t i = 0; i < bases.size(); ++i)
    {
        std::string p = bases[i] + "\\" + file;
        if (fileExists(p)) return p;
    }
    return "shaders\\" + file;
}

struct GPUMesh { GLuint vao = 0, vbo = 0; GLsizei count = 0; };
static GPUMesh uploadMesh(const std::vector<float>& data, int strideFloats)
{
    GPUMesh m;
    if (data.empty()) return m;
    glGenVertexArrays(1, &m.vao);
    glGenBuffers(1, &m.vbo);
    glBindVertexArray(m.vao);
    glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(data.size() * sizeof(float)),
                 data.data(), GL_STATIC_DRAW);
    if (strideFloats == 7)
    {
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 7 * sizeof(float), (void*)0);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 7 * sizeof(float), (void*)(3 * sizeof(float)));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, 7 * sizeof(float), (void*)(6 * sizeof(float)));
        glEnableVertexAttribArray(2);
    }
    else
    {
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)(2 * sizeof(float)));
        glEnableVertexAttribArray(1);
    }
    m.count = (GLsizei)(data.size() / strideFloats);
    glBindVertexArray(0);
    return m;
}
static void freeMesh(GPUMesh& m)
{
    if (m.vao) glDeleteVertexArrays(1, &m.vao);
    if (m.vbo) glDeleteBuffers(1, &m.vbo);
    m.vao = m.vbo = 0; m.count = 0;
}

static float fracf(float x) { return x - std::floor(x); }

// lamp behaviour: steady hum + a soft slow breathing on pulse lamps, plus
// ONE quick random flicker (dip -> surge -> back) per 3-second cycle.
// The flash lands at a random moment inside the cycle, unique per lamp.
static float lightOn(const bkr::Light& L, double t)
{
    double cyc = t * (1.0 / 3.0) + (double)L.phase;   // 3 s per cycle
    double slot = std::floor(cyc);
    float tp = (float)(cyc - slot);                   // 0..1 within cycle
    float h = fracf(std::sin((float)(slot * 12.9898 + L.phase * 78.233)) * 43758.5453f);
    float dipAt = 0.05f + 0.80f * h;                  // flash start moment
    float f = 1.0f;
    if (tp > dipAt && tp < dipAt + 0.05f)        f = 0.12f;   // momentary blackout
    else if (tp >= dipAt + 0.05f && tp < dipAt + 0.08f) f = 1.30f; // surge as it returns
    float hum = L.base * (0.96f + 0.03f * std::sin((float)t * 2.3f + L.phase));
    if (L.pulse > 0.5f)
        hum *= 0.75f + 0.25f * (0.5f + 0.5f * std::sin((float)t * 0.45f + L.phase));
    if (L.broken > 0.5f) hum *= 0.8f;
    return hum * f;
}

// grab back buffer (works in windowed and fullscreen alike)
static void dumpFramebuffer(int w, int h, const char* path)
{
    std::vector<unsigned char> img((size_t)w * h * 3);
    glFinish();
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, img.data());
    FILE* f = NULL;
    if (fopen_s(&f, path, "wb") != 0 || !f) { std::printf("dump failed: %s\n", path); return; }
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int y = h - 1; y >= 0; --y)
        fwrite(&img[(size_t)y * w * 3], 1, (size_t)w * 3, f);
    fclose(f);
    std::printf("dumped %dx%d -> %s\n", w, h, path);
}

// =====================================================================
int main(int argc, char** argv)
{
    unsigned seed = (unsigned)std::chrono::steady_clock::now().time_since_epoch().count();
    bool selfTest = false;
    double dumpAt = -1.0;
    std::string dumpName = "dump.ppm";
    bool dumped = false;
    float startAtX = 1e9f, startAtZ = 1e9f, startYaw = 90.0f;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--test") == 0) selfTest = true;
        else if (std::strcmp(argv[i], "--seed") == 0 && i + 1 < argc) seed = (unsigned)std::atoi(argv[++i]);
        else if (std::strcmp(argv[i], "--at") == 0 && i + 2 < argc)
        {
            startAtX = (float)std::atof(argv[++i]);
            startAtZ = (float)std::atof(argv[++i]);
            if (i + 1 < argc)
            {
                char* endp = NULL;
                double yv = std::strtod(argv[i + 1], &endp);
                if (endp && *endp == 0) { startYaw = (float)yv; ++i; }
            }
        }
        else if (std::strcmp(argv[i], "--dump") == 0 && i + 2 < argc)
        { dumpAt = std::atof(argv[++i]); dumpName = argv[++i]; }
    }

    if (!glfwInit()) { std::fprintf(stderr, "glfwInit failed\n"); return 1; }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_SAMPLES, 4);
    GLFWwindow* window = glfwCreateWindow(1440, 860, "The Backrooms - loading...", NULL, NULL);
    if (!window) { std::fprintf(stderr, "window creation failed\n"); glfwTerminate(); return 1; }
    glfwMakeContextCurrent(window);
    if (gladLoadGLLoader((GLADloadproc)glfwGetProcAddress) == 0)
        std::fprintf(stderr, "GLAD load problem\n");
    glfwSwapInterval(1);
    glfwSetCursorPosCallback(window, mouse_callback);
    glfwSetScrollCallback(window, scroll_callback);
    glfwSetFramebufferSizeCallback(window, framebuffer_size_callback);
    glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
    std::printf("GL: %s\n", (const char*)glGetString(GL_VERSION));

    bkr::Level level;
    level.build(seed);
    std::printf("maze: rooms=%d corridors=%d ramps=%d(scattered) narrow=%d lamps=%d(1 random flash per 3s)\n",
                (int)level.roomIds.size(), level.corridorCells, level.rampCount,
                level.narrowCount, (int)level.lights.size());
    // sample coordinates for QA screenshots
    {
        float rx = -1, rz = -1, nx = -1, nz = -1, dx = -1, dz = -1;
        for (size_t k = 0; k < level.openIds.size(); ++k)
        {
            int id = level.openIds[k];
            if (rx < 0 && level.ramp[id] != 0) { level.centerOf(id, rx, rz); }
            if (nx < 0 && level.narrow[id]) { level.centerOf(id, nx, nz); }
        }
        for (size_t k = 0; k < level.roomIds.size(); ++k)
        {
            int id = level.roomIds[k];
            if (level.fixture[id]) continue;
            float x, z; level.centerOf(id, x, z);
            bool nearLamp = false;
            for (size_t j = 0; j < level.lights.size(); ++j)
            {
                float ddx = level.lights[j].x - x, ddz = level.lights[j].z - z;
                if (ddx * ddx + ddz * ddz < 9.0f * 9.0f) { nearLamp = true; break; }
            }
            if (!nearLamp) { dx = x; dz = z; break; }
        }
        std::printf("samples: ramp@%.0f,%.0f narrow@%.0f,%.0f dark@%.0f,%.0f\n",
                    rx, rz, nx, nz, dx, dz);
    }

    Shader sceneSh(findShader("scene.vert"), findShader("scene.frag"));
    Shader mapSh(findShader("map.vert"), findShader("map.frag"));

    GPUMesh sceneMesh = uploadMesh(level.sceneVerts, 7);
    GPUMesh mapMesh   = uploadMesh(level.mapVerts, 3);
    std::printf("meshes: scene=%d map=%d\n", sceneMesh.count, mapMesh.count);

    // minimap player marker
    GLuint markVao, markVbo;
    glGenVertexArrays(1, &markVao);
    glGenBuffers(1, &markVbo);
    glBindVertexArray(markVao);
    glBindBuffer(GL_ARRAY_BUFFER, markVbo);
    glBufferData(GL_ARRAY_BUFFER, 3 * 3 * sizeof(float), NULL, GL_STREAM_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)(2 * sizeof(float)));
    glEnableVertexAttribArray(1);

    // flashlight HUD (top-left): outer frame + inner state square, in NDC
    GLuint hudVao, hudVbo;
    glGenVertexArrays(1, &hudVao);
    glGenBuffers(1, &hudVbo);
    glBindVertexArray(hudVao);
    glBindBuffer(GL_ARRAY_BUFFER, hudVbo);
    glBufferData(GL_ARRAY_BUFFER, 12 * 3 * sizeof(float), NULL, GL_STREAM_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)(2 * sizeof(float)));
    glEnableVertexAttribArray(1);
    glBindVertexArray(0);

    float px = level.spawnX, pz = level.spawnZ;
    float yaw = level.spawnYaw;
    if (startAtX < 1e8f) { px = startAtX; pz = startAtZ; yaw = startYaw; }
    g_camera = Camera(glm::vec3(px, level.floorAt(px, pz) + EYE_H, pz),
                      glm::vec3(0, 1, 0), yaw, 0.0f);
    g_firstMouse = true;

    bool flashOn = false, isFull = false;
    int wx = 100, wy = 100, ww = 1440, wh = 860;
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--flash") == 0) flashOn = true;

    double lastFrame = glfwGetTime();
    double t0 = lastFrame;
    int frames = 0, fps = 0;
    double fpsTimer = lastFrame, lastTitle = 0.0;
    bool showMap = true, hHeld = false, rHeld = false, jHeld = false, oHeld = false;

    while (!glfwWindowShouldClose(window))
    {
        double now = glfwGetTime();
        float dt = (float)(now - lastFrame); lastFrame = now;
        if (dt > 0.1f) dt = 0.1f;
        double elapsed = now - t0;

        if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS)
            glfwSetWindowShouldClose(window, GLFW_TRUE);

        bool hDown = glfwGetKey(window, GLFW_KEY_H) == GLFW_PRESS;
        if (hDown && !hHeld) showMap = !showMap;
        hHeld = hDown;

        // J: flashlight
        bool jDown = glfwGetKey(window, GLFW_KEY_J) == GLFW_PRESS;
        if (jDown && !jHeld) flashOn = !flashOn;
        jHeld = jDown;

        // O: fullscreen toggle
        bool oDown = glfwGetKey(window, GLFW_KEY_O) == GLFW_PRESS;
        if (oDown && !oHeld)
        {
            if (!isFull)
            {
                glfwGetWindowPos(window, &wx, &wy);
                glfwGetWindowSize(window, &ww, &wh);
                GLFWmonitor* mon = glfwGetPrimaryMonitor();
                const GLFWvidmode* vm = glfwGetVideoMode(mon);
                glfwSetWindowMonitor(window, mon, 0, 0, vm->width, vm->height, vm->refreshRate);
                isFull = true;
            }
            else
            {
                glfwSetWindowMonitor(window, NULL, wx, wy, ww, wh, 0);
                isFull = false;
            }
        }
        oHeld = oDown;

        // R: new random maze
        bool rDown = glfwGetKey(window, GLFW_KEY_R) == GLFW_PRESS;
        if (rDown && !rHeld)
        {
            freeMesh(sceneMesh); freeMesh(mapMesh);
            level.build(seed + (unsigned)(now * 1000.0) + 7u);
            sceneMesh = uploadMesh(level.sceneVerts, 7);
            mapMesh   = uploadMesh(level.mapVerts, 3);
            px = level.spawnX; pz = level.spawnZ;
            g_camera = Camera(glm::vec3(px, level.floorAt(px, pz) + EYE_H, pz),
                              glm::vec3(0, 1, 0), level.spawnYaw, 0.0f);
            std::printf("new maze: rooms=%d narrow=%d ramps=%d\n",
                        (int)level.roomIds.size(), level.narrowCount, level.rampCount);
        }
        rHeld = rDown;

        // -------- WASD + sliding collision (cells + pinch stubs) --------
        float speed = ((glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS) ? 5.0f : 2.8f) * dt;
        glm::vec3 f = g_camera.Front, rgt = g_camera.Right;
        float fx = f.x, fz = f.z;
        float flen = std::sqrt(fx * fx + fz * fz);
        if (flen > 1e-5f) { fx /= flen; fz /= flen; }
        float rx = rgt.x, rz = rgt.z;
        float rlen = std::sqrt(rx * rx + rz * rz);
        if (rlen > 1e-5f) { rx /= rlen; rz /= rlen; }
        float mx = 0, mz = 0;
        if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS) { mx += fx; mz += fz; }
        if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS) { mx -= fx; mz -= fz; }
        if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS) { mx += rx; mz += rz; }
        if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS) { mx -= rx; mz -= rz; }
        float mlen = std::sqrt(mx * mx + mz * mz);
        if (mlen > 1e-5f)
        {
            mx = mx / mlen * speed; mz = mz / mlen * speed;
            if (level.canStand(px + mx, pz, PRADIUS)) px += mx;
            if (level.canStand(px, pz + mz, PRADIUS)) pz += mz;
        }
        float eyeY = level.floorAt(px, pz) + EYE_H;
        g_camera.Position = glm::vec3(px, eyeY, pz);

        // -------- 8 nearest lamps --------
        struct Cand { float d2; glm::vec3 pos; glm::vec3 col; };
        Cand best[MAXL]; int nb = 0;
        for (size_t i = 0; i < level.lights.size(); ++i)
        {
            const bkr::Light& L = level.lights[i];
            float ddx = L.x - px, ddy = L.y - eyeY, ddz = L.z - pz;
            float d2 = ddx * ddx + ddy * ddy + ddz * ddz;
            if (d2 > 50.0f * 50.0f) continue;
            float on = lightOn(L, elapsed);
            if (on < 0.02f) continue;
            if (nb < MAXL)
            {
                best[nb].d2 = d2;
                best[nb].pos = glm::vec3(L.x, L.y, L.z);
                best[nb].col = glm::vec3(1.0f, 0.94f, 0.74f) * (on * 3.8f);
                ++nb;
            }
            else
            {
                int worst = 0;
                for (int k = 1; k < MAXL; ++k) if (best[k].d2 > best[worst].d2) worst = k;
                if (d2 < best[worst].d2)
                {
                    best[worst].d2 = d2;
                    best[worst].pos = glm::vec3(L.x, L.y, L.z);
                    best[worst].col = glm::vec3(1.0f, 0.94f, 0.74f) * (on * 3.8f);
                }
            }
        }

        // -------- render main --------
        int fbw, fbh; glfwGetFramebufferSize(window, &fbw, &fbh);
        glViewport(0, 0, fbw, fbh);
        glClearColor(FOG_COLOR.r, FOG_COLOR.g, FOG_COLOR.b, 1.0f);
        glEnable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        sceneSh.use();
        glm::mat4 proj = glm::perspective(glm::radians(g_camera.Zoom),
                                          (float)fbw / (float)(fbh > 0 ? fbh : 1), 0.08f, 45.0f);
        sceneSh.setMat4("uProjView", proj * g_camera.GetViewMatrix());
        sceneSh.setMat4("uModel", glm::mat4(1.0f));
        sceneSh.setVec3("uViewPos", g_camera.Position);
        sceneSh.setInt("uNumLights", nb);
        glm::vec3 lp[MAXL], lc[MAXL];
        for (int k = 0; k < nb; ++k) { lp[k] = best[k].pos; lc[k] = best[k].col; }
        sceneSh.setVec3Array("uLightPos", nb > 0 ? nb : 1, lp);
        sceneSh.setVec3Array("uLightCol", nb > 0 ? nb : 1, lc);
        // raised ambient so unlit walls (esp. the map-border walls) read as
        // solid surfaces instead of pitch black void
        sceneSh.setVec3("uAmbient", glm::vec3(0.360f, 0.352f, 0.320f));
        sceneSh.setVec3("uFogColor", FOG_COLOR);
        sceneSh.setFloat("uFogDensity", FOG_DENSITY);
        sceneSh.setFloat("uTime", (float)elapsed);
        sceneSh.setVec2("uResolution", glm::vec2((float)fbw, (float)fbh));
        sceneSh.setFloat("uFlashOn", flashOn ? 1.0f : 0.0f);
        sceneSh.setVec3("uFlashDir", g_camera.Front);
        glBindVertexArray(sceneMesh.vao);
        glDrawArrays(GL_TRIANGLES, 0, sceneMesh.count);

        // -------- minimap --------
        if (showMap && mapMesh.count > 0)
        {
            int ms = (int)(fbh * 0.15f); if (ms < 96) ms = 96;
            int mg = 14; int mx = fbw - ms - mg, my = fbh - ms - mg;
            glEnable(GL_SCISSOR_TEST);
            glScissor(mx, my, ms, ms);
            glViewport(mx, my, ms, ms);
            glClear(GL_DEPTH_BUFFER_BIT);
            glDisable(GL_DEPTH_TEST);
            mapSh.use();
            float R = 17.0f;
            mapSh.setMat4("uMapProj", glm::ortho(px - R, px + R, pz + R, pz - R, -1.0f, 1.0f));
            glBindVertexArray(mapMesh.vao);
            glDrawArrays(GL_TRIANGLES, 0, mapMesh.count);
            float md[9];
            float prx = -fz, prz = fx;
            md[0] = px + fx * 1.30f; md[1] = pz + fz * 1.30f; md[2] = 2.0f;
            md[3] = px - fx * 0.55f + prx * 0.80f; md[4] = pz - fz * 0.55f + prz * 0.80f; md[5] = 2.0f;
            md[6] = px - fx * 0.55f - prx * 0.80f; md[7] = pz - fz * 0.55f - prz * 0.80f; md[8] = 2.0f;
            glBindVertexArray(markVao);
            glBindBuffer(GL_ARRAY_BUFFER, markVbo);
            glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(md), md);
            glDrawArrays(GL_TRIANGLES, 0, 3);
            glDisable(GL_SCISSOR_TEST);
        }

        // -------- flashlight HUD, top-left --------
        {
            glViewport(0, 0, fbw, fbh);
            float hud[36];
            // frame (kind 5)
            float fx0 = -0.965f, fx1 = -0.845f, fy0 = 0.845f, fy1 = 0.965f;
            float f = 5.0f;
            hud[0] = fx0; hud[1] = fy0; hud[2] = f;
            hud[3] = fx1; hud[4] = fy0; hud[5] = f;
            hud[6] = fx1; hud[7] = fy1; hud[8] = f;
            hud[9] = fx0; hud[10] = fy0; hud[11] = f;
            hud[12] = fx1; hud[13] = fy1; hud[14] = f;
            hud[15] = fx0; hud[16] = fy1; hud[17] = f;
            // inner state square (kind 4 on / 6 off)
            float k = flashOn ? 4.0f : 6.0f;
            float ix0 = -0.945f, ix1 = -0.865f, iy0 = 0.865f, iy1 = 0.945f;
            hud[18] = ix0; hud[19] = iy0; hud[20] = k;
            hud[21] = ix1; hud[22] = iy0; hud[23] = k;
            hud[24] = ix1; hud[25] = iy1; hud[26] = k;
            hud[27] = ix0; hud[28] = iy0; hud[29] = k;
            hud[30] = ix1; hud[31] = iy1; hud[32] = k;
            hud[33] = ix0; hud[34] = iy1; hud[35] = k;
            mapSh.use();
            mapSh.setMat4("uMapProj", glm::mat4(1.0f));
            glBindVertexArray(hudVao);
            glBindBuffer(GL_ARRAY_BUFFER, hudVbo);
            glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(hud), hud);
            glDrawArrays(GL_TRIANGLES, 0, 12);
        }

        // -------- title bar --------
        ++frames;
        if (now - fpsTimer >= 0.25)
        {
            fps = (int)(frames / (now - fpsTimer));
            frames = 0; fpsTimer = now;
        }
        if (now - lastTitle >= 0.25)
        {
            lastTitle = now;
            char title[256];
            std::snprintf(title, sizeof(title),
                "The Backrooms | FPS %d | XYZ (%.1f, %.1f, %.1f) | flash %s | WASD, Shift, J torch, O fullscreen, R new, H map, Esc quit",
                fps, px, eyeY, pz, flashOn ? "ON" : "OFF");
            glfwSetWindowTitle(window, title);
        }

        if (dumpAt > 0.0 && !dumped && elapsed >= dumpAt)
        {
            dumped = true;
            int dw, dh; glfwGetFramebufferSize(window, &dw, &dh);
            dumpFramebuffer(dw, dh, dumpName.c_str());
            glfwSwapBuffers(window);
            glfwPollEvents();
            break;
        }
        glfwSwapBuffers(window);
        glfwPollEvents();
        if (selfTest && elapsed > 5.0) break;
    }

    freeMesh(sceneMesh); freeMesh(mapMesh);
    glDeleteVertexArrays(1, &markVao); glDeleteBuffers(1, &markVbo);
    glDeleteVertexArrays(1, &hudVao);  glDeleteBuffers(1, &hudVbo);
    glfwTerminate();
    return 0;
}

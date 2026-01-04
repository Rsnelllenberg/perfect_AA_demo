#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <iostream>
#include <vector>
#include <array>
#include "shader_utils.hpp"

// ---------------------------
// Create triangle data (logical / virtual coordinates)
// ---------------------------
// Coordinates are expressed in a stable "virtual" pixel space so lowering
// the render resolution does not change the visible area.
struct Tri {
    float v0[4], v1[4], v2[4];
    float color[4];
};

// These are in virtual pixels (virtual resolution = 800x600)
// Three triangles:
// - Red:    top corners (0, VIRTUAL_H) & (VIRTUAL_W, VIRTUAL_H) + center
// - Green:  left corners (0, 0) & (0, VIRTUAL_H) + center
// - Blue:   bottom corners (0,0) & (VIRTUAL_W,0) + center
// Depths chosen so they are at different distances (smaller = closer in resolve.comp)
Tri tris[3] = {
    // Red (top corners + center) - closest
    {
        {400.0f, 300.0f, 0.2f, 1.0f}, {0.0f, 600.0f, 0.2f, 1.0f}, {800.0f, 600.0f, 0.2f, 1.0f},
        {1.0f, 0.0f, 0.0f, 1.0f}
    },
    // Green (left corners + center) - middle depth
    {
        {400.0f, 300.0f, 0.5f, 1.0f}, {0.0f, 0.0f, 0.5f, 1.0f}, {0.0f, 600.0f, 0.5f, 1.0f},
        {0.0f, 1.0f, 0.0f, 1.0f}
    },
    // Blue (bottom corners + center) - farthest
    {
        {400.0f, 300.0f, 0.8f, 1.0f}, {0.0f, 0.0f, 0.8f, 1.0f}, {800.0f, 0.0f, 0.8f, 1.0f},
        {0.0f, 0.0f, 1.0f, 1.0f}
    }
};

struct TriVertex { float x, y, z; int triIndex; };

// Utility to create MVP (column-major) mapping [0, virtualW] -> [-1,1], [0, virtualH] -> [-1,1]
static std::array<float, 16> makeMVP(int virtualW, int virtualH) {
    std::array<float, 16> m;
    m = {
        2.0f / (float)virtualW, 0.0f,                    0.0f, 0.0f,
        0.0f,                   2.0f / (float)virtualH,  0.0f, 0.0f,
        0.0f,                   0.0f,                    1.0f, 0.0f,
       -1.0f,                  -1.0f,                    0.0f, 1.0f
    };
    return m;
}

int main() {
    // Virtual coordinate space (defines visible area - remain constant)
    const int VIRTUAL_W = 800;
    const int VIRTUAL_H = 600;

    // Window (display) size stays constant
    const int WIN_W = 800;
    const int WIN_H = 600;

    // Supported resolution scale factors (virtual / scale -> render resolution)
    const std::array<int, 10> scales = { 1, 2, 4, 8, 16, 32, 64, 128, 256, 512 }; // 1 == native; larger -> lower-res
    int scaleIndex = 2; // start at scales[2] = 4 (example coarse resolution)
    auto calcRes = [&](int si) {
        int rw = std::max(1, VIRTUAL_W / scales[si]);
        int rh = std::max(1, VIRTUAL_H / scales[si]);
        return std::pair<int, int>(rw, rh);
        };
    int resW = calcRes(scaleIndex).first;
    int resH = calcRes(scaleIndex).second;

    // GLFW / GL init
    if (!glfwInit()) {
        std::cerr << "glfwInit failed\n";
        return -1;
    }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 5);
    GLFWwindow* win = glfwCreateWindow(WIN_W, WIN_H, "Perfect AA Demo", nullptr, nullptr);
    if (!win) {
        std::cerr << "glfwCreateWindow failed\n";
        glfwTerminate();
        return -1;
    }
    glfwMakeContextCurrent(win);

    if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress)) {
        std::cerr << "Failed to initialize GLAD\n";
        return -1;
    }

    // Attempt to enable conservative rasterization if the driver supports it.
    // We query the extension list at runtime and enable the NV conservative raster mode.
    {
        bool hasNV = false;
        bool hasARB = false;
        GLint numExt = 0;
        glGetIntegerv(GL_NUM_EXTENSIONS, &numExt);
        for (GLint i = 0; i < numExt; ++i) {
            const char* ext = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, (GLuint)i));
            if (!ext) continue;
            if (std::strcmp(ext, "GL_NV_conservative_raster") == 0 ||
                std::strcmp(ext, "GL_NV_conservative_rasterization") == 0) {
                hasNV = true;
                break;
            }
            if (std::strcmp(ext, "GL_ARB_conservative_rasterization") == 0) {
                hasARB = true;
                // keep searching in case NV is present too
            }
        }

        if (hasNV) {
            // Use the NV enum if available; otherwise fall back to the known numeric token.
            GLenum consEnum = 0x9346; // GL_CONSERVATIVE_RASTERIZATION_NV token
#ifdef GL_CONSERVATIVE_RASTERIZATION_NV
            consEnum = GL_CONSERVATIVE_RASTERIZATION_NV;
#endif
            glEnable(consEnum);
            std::cout << "Enabled conservative rasterization (NV).\n";
        }
        else if (hasARB) {
            // ARB token name may differ by loader; attempt common token if present.
#ifdef GL_CONSERVATIVE_RASTERIZATION_ARB
            glEnable(GL_CONSERVATIVE_RASTERIZATION_ARB);
            std::cout << "Enabled conservative rasterization (ARB).\n";
#else
            std::cout << "GL_ARB_conservative_rasterization present but token unavailable in headers.\n";
#endif
        }
        else {
            std::cout << "Conservative rasterization not available on this driver.\n";
        }
    }

    // Full window viewport for final blit
    glViewport(0, 0, WIN_W, WIN_H);

    // Precreate objects that we will update/resize
    GLuint triSSBO = 0, headSSBO = 0, nodeSSBO = 0, counterBuf = 0;
    GLuint outTex = 0, fbo = 0;

    // create buffers and textures via a lambda so we can call it on resolution change
    std::vector<int> heads; // host-side clear buffer for headSSBO
    auto createOrResizeResources = [&](int newW, int newH) {
        // delete previous resources if exist
        if (triSSBO) { glDeleteBuffers(1, &triSSBO); triSSBO = 0; }
        if (headSSBO) { glDeleteBuffers(1, &headSSBO); headSSBO = 0; }
        if (nodeSSBO) { glDeleteBuffers(1, &nodeSSBO); nodeSSBO = 0; }
        if (counterBuf) { glDeleteBuffers(1, &counterBuf); counterBuf = 0; }
        if (outTex) { glDeleteTextures(1, &outTex); outTex = 0; }
        if (fbo) { glDeleteFramebuffers(1, &fbo); fbo = 0; }

        // Prepare scaled triangles (virtual -> render-pixel coordinates)
        float scaleX = float(newW) / float(VIRTUAL_W);
        float scaleY = float(newH) / float(VIRTUAL_H);
        Tri scaledTris[3];
        for (int i = 0; i < 3; ++i) {
            scaledTris[i] = tris[i];
            scaledTris[i].v0[0] = tris[i].v0[0] * scaleX;
            scaledTris[i].v0[1] = tris[i].v0[1] * scaleY;
            scaledTris[i].v1[0] = tris[i].v1[0] * scaleX;
            scaledTris[i].v1[1] = tris[i].v1[1] * scaleY;
            scaledTris[i].v2[0] = tris[i].v2[0] * scaleX;
            scaledTris[i].v2[1] = tris[i].v2[1] * scaleY;
        }

        // tri SSBO (used by compute shader)
        glGenBuffers(1, &triSSBO);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, triSSBO);
        glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(scaledTris), scaledTris, GL_STATIC_DRAW);

        // head SSBO
        heads.assign(newW * newH, -1);
        glGenBuffers(1, &headSSBO);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, headSSBO);
        glBufferData(GL_SHADER_STORAGE_BUFFER, heads.size() * sizeof(int), heads.data(), GL_DYNAMIC_DRAW);

        // node pool SSBO (Node = 2 ints). allocate a conservative pool
        size_t nodeCount = size_t(newW) * size_t(newH) * 4; // tune if needed
        glGenBuffers(1, &nodeSSBO);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, nodeSSBO);
        glBufferData(GL_SHADER_STORAGE_BUFFER, nodeCount * sizeof(int) * 2, nullptr, GL_DYNAMIC_DRAW);

        // atomic counter
        GLuint zero = 0;
        glGenBuffers(1, &counterBuf);
        glBindBuffer(GL_ATOMIC_COUNTER_BUFFER, counterBuf);
        glBufferData(GL_ATOMIC_COUNTER_BUFFER, sizeof(GLuint), &zero, GL_DYNAMIC_DRAW);

        // output texture
        glGenTextures(1, &outTex);
        glBindTexture(GL_TEXTURE_2D, outTex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, newW, newH, 0, GL_RGBA, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

        // framebuffer object used for rasterization pass so gl_FragCoord is in render-texture space
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, outTex, 0);
        GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        if (status != GL_FRAMEBUFFER_COMPLETE) {
            std::cerr << "FBO incomplete for resolution " << newW << "x" << newH << " (status " << status << ")\n";
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        };

    // initial creation
    createOrResizeResources(resW, resH);

    // ---------------------------
    // Load shaders
    // ---------------------------
    GLuint buildProg = loadProgram("shaders/build_lists.vert", "shaders/build_lists.frag");
    GLuint resolveProg = loadCompute("shaders/resolve.comp");
    GLuint blitProg = loadProgram("shaders/blit.vert", "shaders/blit.frag");

    if (buildProg == 0 || resolveProg == 0 || blitProg == 0) {
        std::cerr << "One or more shader programs failed to compile/link. Check earlier logs for details.\n";
        return -1;
    }

    // ---------------------------
    // Triangle VBO/VAO for rasterization pass (virtual coordinates)
    // ---------------------------
    TriVertex triVertices[9];
    // triangle 0 (red)
    triVertices[0] = { tris[0].v0[0], tris[0].v0[1], tris[0].v0[2], 0 };
    triVertices[1] = { tris[0].v1[0], tris[0].v1[1], tris[0].v1[2], 0 };
    triVertices[2] = { tris[0].v2[0], tris[0].v2[1], tris[0].v2[2], 0 };
    // triangle 1 (green)
    triVertices[3] = { tris[1].v0[0], tris[1].v0[1], tris[1].v0[2], 1 };
    triVertices[4] = { tris[1].v1[0], tris[1].v1[1], tris[1].v1[2], 1 };
    triVertices[5] = { tris[1].v2[0], tris[1].v2[1], tris[1].v2[2], 1 };
    // triangle 2 (blue)
    triVertices[6] = { tris[2].v0[0], tris[2].v0[1], tris[2].v0[2], 2 };
    triVertices[7] = { tris[2].v1[0], tris[2].v1[1], tris[2].v1[2], 2 };
    triVertices[8] = { tris[2].v2[0], tris[2].v2[1], tris[2].v2[2], 2 };

    GLuint triVAO, triVBO;
    glGenVertexArrays(1, &triVAO);
    glGenBuffers(1, &triVBO);

    glBindVertexArray(triVAO);
    glBindBuffer(GL_ARRAY_BUFFER, triVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(triVertices), triVertices, GL_STATIC_DRAW);
    // location 0 = vec3 position
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(TriVertex), (void*)0);
    // location 1 = int tri index
    glEnableVertexAttribArray(1);
    glVertexAttribIPointer(1, 1, GL_INT, sizeof(TriVertex), (void*)(3 * sizeof(float)));
    glBindVertexArray(0);

    // ---------------------------
    // VAO/VBO/EBO for screen blit (full-screen quad)
    // ---------------------------
    GLuint screenVAO, screenVBO, screenEBO;
    glGenVertexArrays(1, &screenVAO);
    glGenBuffers(1, &screenVBO);
    glGenBuffers(1, &screenEBO);

    float quadVerts[] = {
        -1.0f, -1.0f, 0.0f, 0.0f,
         1.0f, -1.0f, 1.0f, 0.0f,
         1.0f,  1.0f, 1.0f, 1.0f,
        -1.0f,  1.0f, 0.0f, 1.0f
    };
    uint32_t quadIdx[] = { 0, 1, 2, 2, 3, 0 };

    glBindVertexArray(screenVAO);
    glBindBuffer(GL_ARRAY_BUFFER, screenVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quadVerts), quadVerts, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, screenEBO);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(quadIdx), quadIdx, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
    glBindVertexArray(0);

    // Precompute virtual -> clip MVP
    auto mvp = makeMVP(VIRTUAL_W, VIRTUAL_H);

    // Bind the blit program's sampler to unit 0 (if it exists)
    glUseProgram(blitProg);
    GLint locTex = glGetUniformLocation(blitProg, "uTexture");
    if (locTex >= 0) glUniform1i(locTex, 0);

    // Print current render resolution
    std::cout << "Initial render resolution: " << resW << "x" << resH << "  (virtual " << VIRTUAL_W << "x" << VIRTUAL_H << ")\n";
    std::cout << "Press '[' to lower render resolution (coarser). Press ']' to increase resolution (finer).\n";

    bool prevLeftBracket = false;
    bool prevRightBracket = false;

    // Main loop
    while (!glfwWindowShouldClose(win)) {
        glfwPollEvents();

        // keyboard handling (edge detect)
        int leftState = glfwGetKey(win, GLFW_KEY_LEFT_BRACKET);
        int rightState = glfwGetKey(win, GLFW_KEY_RIGHT_BRACKET);
        if (leftState == GLFW_PRESS && !prevLeftBracket) {
            if (scaleIndex + 1 < (int)scales.size()) {
                scaleIndex++;
                auto pr = calcRes(scaleIndex);
                resW = pr.first; resH = pr.second;
                createOrResizeResources(resW, resH);
                std::cout << "Render resolution: " << resW << "x" << resH << "\n";
            }
        }
        if (rightState == GLFW_PRESS && !prevRightBracket) {
            if (scaleIndex - 1 >= 0) {
                scaleIndex--;
                auto pr = calcRes(scaleIndex);
                resW = pr.first; resH = pr.second;
                createOrResizeResources(resW, resH);
                std::cout << "Render resolution: " << resW << "x" << resH << "\n";
            }
        }
        prevLeftBracket = (leftState == GLFW_PRESS);
        prevRightBracket = (rightState == GLFW_PRESS);

        // Reset heads + counter (for current render resolution)
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, headSSBO);
        glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, heads.size() * sizeof(int), heads.data());
        GLuint zero = 0;
        glBindBuffer(GL_ATOMIC_COUNTER_BUFFER, counterBuf);
        glBufferSubData(GL_ATOMIC_COUNTER_BUFFER, 0, sizeof(GLuint), &zero);

        // ---------------------------
        // PASS 1: build triangle lists (rasterization pass)
        // Render into FBO sized resW x resH so gl_FragCoord is in render-pixel space
        // ---------------------------
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glViewport(0, 0, resW, resH);
        glUseProgram(buildProg);

        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);
        glDisable(GL_STENCIL_TEST);

        // bind SSBOs and atomic counter
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, triSSBO);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, headSSBO);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, nodeSSBO);
        glBindBufferBase(GL_ATOMIC_COUNTER_BUFFER, 3, counterBuf);

        // uniform resolution for fragment shader indexing
        glUniform2i(glGetUniformLocation(buildProg, "uResolution"), resW, resH);

        // Pass uMVP that maps virtual coordinates to clip space (virtual space unchanged)
        GLint locMVP = glGetUniformLocation(buildProg, "uMVP");
        if (locMVP >= 0) glUniformMatrix4fv(locMVP, 1, GL_FALSE, mvp.data());

        glBindVertexArray(triVAO);
        glDrawArrays(GL_TRIANGLES, 0, 9);

        // ensure shader storage and atomic counter writes are visible
        glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_ATOMIC_COUNTER_BARRIER_BIT);

        // ---------------------------
        // PASS 2: resolve perfect AA (compute)
        // ---------------------------
        glUseProgram(resolveProg);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, triSSBO);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, headSSBO);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, nodeSSBO);

        // bind image (same texture attached to FBO)
        glBindImageTexture(4, outTex, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA32F);
        glUniform2i(glGetUniformLocation(resolveProg, "uResolution"), resW, resH);

        glDispatchCompute((resW + 7) / 8, (resH + 7) / 8, 1);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);

        // ---------------------------
        // PASS 3: blit to screen (sample outTex and draw full-screen quad)
        // Bind default framebuffer and full-window viewport so the low-res texture is scaled up
        // ---------------------------
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, WIN_W, WIN_H);
        glUseProgram(blitProg);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, outTex);
        glBindVertexArray(screenVAO);
        glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, nullptr);

        glfwSwapBuffers(win);
    }

    // Cleanup
    if (triSSBO) glDeleteBuffers(1, &triSSBO);
    if (headSSBO) glDeleteBuffers(1, &headSSBO);
    if (nodeSSBO) glDeleteBuffers(1, &nodeSSBO);
    if (counterBuf) glDeleteBuffers(1, &counterBuf);
    if (outTex) glDeleteTextures(1, &outTex);
    if (fbo) glDeleteFramebuffers(1, &fbo);

    glDeleteVertexArrays(1, &triVAO);
    glDeleteBuffers(1, &triVBO);
    glDeleteVertexArrays(1, &screenVAO);
    glDeleteBuffers(1, &screenVBO);
    glDeleteBuffers(1, &screenEBO);

    glfwTerminate();
    return 0;
}
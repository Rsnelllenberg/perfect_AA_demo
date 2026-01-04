#pragma once
#include <string>
#include <fstream>
#include <sstream>
#include <iostream>
#include <glad/glad.h>

inline GLuint loadShader(const char* path, GLenum type) {
    std::ifstream file(path);
    if (!file.is_open()) {
        std::cerr << "Failed to open shader file: " << path << "\n";
        return 0;
    }

    std::stringstream ss;
    ss << file.rdbuf();
    std::string src = ss.str();
    const char* csrc = src.c_str();

    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &csrc, nullptr);
    glCompileShader(shader);

    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &len);
        std::string log;
        log.resize(len ? len : 1);
        glGetShaderInfoLog(shader, len, nullptr, &log[0]);
        std::cerr << "Shader compile error in " << path << ":\n" << log << "\n";
        glDeleteShader(shader);
        return 0;
    }

    return shader;
}

inline GLuint linkProgram(GLuint program, const char* label = nullptr) {
    glLinkProgram(program);
    GLint ok = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        glGetProgramiv(program, GL_INFO_LOG_LENGTH, &len);
        std::string log;
        log.resize(len ? len : 1);
        glGetProgramInfoLog(program, len, nullptr, &log[0]);
        std::cerr << "Program link error";
        if (label) std::cerr << " (" << label << ")";
        std::cerr << ":\n" << log << "\n";
        glDeleteProgram(program);
        return 0;
    }
    return program;
}

inline GLuint loadProgram(const char* vs, const char* fs) {
    GLuint v = loadShader(vs, GL_VERTEX_SHADER);
    if (!v) return 0;
    GLuint f = loadShader(fs, GL_FRAGMENT_SHADER);
    if (!f) { glDeleteShader(v); return 0; }

    GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);

    GLuint linked = linkProgram(p, (std::string(vs) + "+" + std::string(fs)).c_str());
    // shaders can be detached/deleted after successful link (or on failure linkProgram already deleted p)
    glDetachShader(p, v);
    glDetachShader(p, f);
    glDeleteShader(v);
    glDeleteShader(f);

    return linked;
}

inline GLuint loadCompute(const char* cs) {
    GLuint c = loadShader(cs, GL_COMPUTE_SHADER);
    if (!c) return 0;

    GLuint p = glCreateProgram();
    glAttachShader(p, c);

    GLuint linked = linkProgram(p, cs);
    glDetachShader(p, c);
    glDeleteShader(c);

    return linked;
}
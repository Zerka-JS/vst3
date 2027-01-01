#pragma once
#include <juce_opengl/juce_opengl.h>

// The few OpenGL objects the animated windows need.
namespace ui {
using namespace juce;

// Null when this machine cannot run the shader.
inline std::unique_ptr<OpenGLShaderProgram> makeProgram(OpenGLContext& context, const char* vertex, const char* fragment) {
    auto p = std::make_unique<OpenGLShaderProgram>(context);
    if (p->addVertexShader(OpenGLHelpers::translateVertexShaderToV3(vertex))
        && p->addFragmentShader(OpenGLHelpers::translateFragmentShaderToV3(fragment)) && p->link()) return p;
    DBG(p->getLastError());
    return nullptr;
}

// Grey levels sampled with interpolation and no wrapping. The shader reads 8-bit levels from r, and
// 16-bit ones, needed where light follows the slope, as dot(rg, vec2(65280.0, 255.0) / 65535.0). Those
// must be read at the centre of a texel: graphics cards interpolate in 8 bits.
class GreyTexture {
public:
    void create() {
        using namespace ::juce::gl;
        glGenTextures(1, &id);
        glBindTexture(GL_TEXTURE_2D, id);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    void destroy() { ::juce::gl::glDeleteTextures(1, &id); }
    template <typename Level>
    void load(int unit, int width, int height, const Level* grey) {
        using namespace ::juce::gl;
        pixels.resize((size_t) (width * height) * 4); // the one format every version of OpenGL takes
        for (size_t i = 0; i < pixels.size() / 4; ++i) {
            const int v = grey[i];
            pixels[i * 4] = (uint8) (sizeof(Level) == 1 ? v : v >> 8);
            pixels[i * 4 + 1] = (uint8) (v & 255);
        }
        glActiveTexture(GL_TEXTURE0 + (GLenum) unit);
        glBindTexture(GL_TEXTURE_2D, id);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    }
private:
    GLuint id = 0;
    std::vector<uint8> pixels;
};

// Points handed to the attribute "corner" of a program.
class Vertices {
public:
    void create(OpenGLContext& c) { c.extensions.glGenBuffers(1, &id); }
    void destroy(OpenGLContext& c) { c.extensions.glDeleteBuffers(1, &id); }
    void draw(OpenGLContext& c, OpenGLShaderProgram& program, GLenum mode, const float* data, int count, int size) {
        using namespace ::juce::gl;
        c.extensions.glBindBuffer(GL_ARRAY_BUFFER, id);
        c.extensions.glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr) ((size_t) (count * size) * sizeof(float)), data, GL_STREAM_DRAW);
        const auto corner = (GLuint) c.extensions.glGetAttribLocation(program.getProgramID(), "corner");
        c.extensions.glEnableVertexAttribArray(corner);
        c.extensions.glVertexAttribPointer(corner, size, GL_FLOAT, GL_FALSE, 0, nullptr);
        glDrawArrays(mode, 0, count);
        c.extensions.glDisableVertexAttribArray(corner);
        c.extensions.glBindBuffer(GL_ARRAY_BUFFER, 0);
    }
    void drawEverywhere(OpenGLContext& c, OpenGLShaderProgram& program) {
        const float corners[] = {-1, -1, 3, -1, -1, 3}; // one triangle that covers the window
        draw(c, program, ::juce::gl::GL_TRIANGLES, corners, 3, 2);
    }
private:
    GLuint id = 0;
};
constexpr auto everywhere = "attribute vec2 corner; void main() { gl_Position = vec4(corner, 0.0, 1.0); }";
}

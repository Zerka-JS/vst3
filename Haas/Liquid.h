#pragma once
#include <juce_opengl/juce_opengl.h>

// What the audio thread tells the picture.
struct Loudness {
    std::atomic<float> rms{0};
    std::atomic<juce::uint32> blocks{0};
};

namespace ui {
using namespace juce;

// A ripple tank. The same signal leaves from the left and from the right, one of them late (shown in
// slow motion), and every point of the surface replays what was emitted as long ago as it is far
// away. Everything here runs on the OpenGL thread.
class Liquid {
public:
    struct Controls { float time, level; bool mono, on; };
    struct Place { float centreY, railWidth, puckX, puckRadius; }; // in proportion to the window

    explicit Liquid(const Loudness& l) : loudness(l) {
        for (int i = 0; i < history; ++i) emit();
    }

    void create(OpenGLContext& context) {
        using namespace ::juce::gl;
        auto p = std::make_unique<OpenGLShaderProgram>(context);
        if (p->addVertexShader(OpenGLHelpers::translateVertexShaderToV3("attribute vec2 corner; void main() { gl_Position = vec4(corner, 0.0, 1.0); }"))
            && p->addFragmentShader(OpenGLHelpers::translateFragmentShaderToV3(getShader())) && p->link())
            program = std::move(p);
        else
            DBG(p->getLastError());
        const float corners[] = {-1, -1, 3, -1, -1, 3}; // one triangle that covers the window
        context.extensions.glGenBuffers(1, &buffer);
        context.extensions.glBindBuffer(GL_ARRAY_BUFFER, buffer);
        context.extensions.glBufferData(GL_ARRAY_BUFFER, sizeof(corners), corners, GL_STATIC_DRAW);
        context.extensions.glBindBuffer(GL_ARRAY_BUFFER, 0);
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);
    }

    void destroy(OpenGLContext& context) {
        program.reset();
        context.extensions.glDeleteBuffers(1, &buffer);
        ::juce::gl::glDeleteTextures(1, &texture);
    }

    void render(OpenGLContext& context, int width, int height, Controls c, Place place) {
        using namespace ::juce::gl;
        glViewport(0, 0, width, height);
        OpenGLHelpers::clear(Colour(0xff06080a));
        advance(c);
        if (program == nullptr) return; // no shaders on this machine: the controls still work on black

        std::array<uint8, history * 4> pixels{};
        for (size_t i = 0; i < history; ++i)
            for (size_t k = 0; k < 4; ++k) pixels[i * 4 + k] = emitted[i];
        glDisable(GL_BLEND);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, history, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());

        program->use();
        const float w = (float) width, h = (float) height, unit = jmin(w * 0.76f, h * 1.05f);
        auto set = [&](const char* name, auto... v) { program->setUniform(name, v...); };
        set("res", w, h);
        program->setUniform("env", (GLint) 0);
        set("frac", pending);
        set("phase", std::fmod((float) (tick % 2600) + pending, 26.0f));
        set("late", jmax(0.0f, time) * slowMotion, jmax(0.0f, -time) * slowMotion);
        set("amp", time > 0.05f ? jmin(1.6f, level) : 1.0f, time < -0.05f ? jmin(1.6f, level) : 1.0f);
        set("sep", apart * place.railWidth * w / unit);
        set("cy", 1.0f - place.centreY);
        set("puck", (place.puckX - 0.5f) * w / unit, place.puckRadius * w / unit);

        context.extensions.glBindBuffer(GL_ARRAY_BUFFER, buffer);
        const auto corner = (GLuint) context.extensions.glGetAttribLocation(program->getProgramID(), "corner");
        context.extensions.glEnableVertexAttribArray(corner);
        context.extensions.glVertexAttribPointer(corner, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        context.extensions.glDisableVertexAttribArray(corner);
        context.extensions.glBindBuffer(GL_ARRAY_BUFFER, 0);
        glBindTexture(GL_TEXTURE_2D, 0);
    }

private:
    static constexpr int history = 256; // emissions, 60 a second
    static constexpr float slowMotion = 1.3f;
    const Loudness& loudness;
    std::unique_ptr<OpenGLShaderProgram> program;
    GLuint buffer = 0, texture = 0;
    std::array<uint8, history> emitted{}; // newest first
    int64 tick = 0;
    uint32 lastBlock = 0;
    int idle = 1000;
    double before = 0;
    float pending = 0, loudest = 0.2f, smoothed = 0;
    float time = 0, apart = 0.5f, level = 1;

    void emit() {
        const auto block = loudness.blocks.load();
        const bool stopped = block == lastBlock && idle > 6;
        const float rms = loudness.rms.load();
        idle = block == lastBlock || rms < 0.0003f ? idle + 1 : 0;
        lastBlock = block;
        float v = 0;
        if (idle > 90) { // nothing to show: a drop falls now and then
            const float k = (float) (tick % 84);
            v = 0.62f * std::exp(-k / 20) * jmin(1.0f, k / 4);
        } else if (! stopped && std::isfinite(rms)) {
            loudest = jmax(rms, loudest * 0.998f, 0.02f);
            v = std::pow(rms / loudest, 2.4f);
        }
        smoothed += (v - smoothed) * (v > smoothed ? 0.35f : 0.09f);
        std::copy_backward(emitted.begin(), emitted.end() - 1, emitted.end());
        emitted[0] = (uint8) roundToInt(jlimit(0.0f, 1.0f, smoothed) * 255.0f);
        ++tick;
    }

    void advance(Controls c) {
        const double now = Time::getMillisecondCounterHiRes() * 0.001;
        const float dt = before > 0 ? (float) jlimit(0.0, 0.1, now - before) : 0.0f;
        before = now;
        for (pending += dt * 60; pending >= 1; --pending) emit();
        const float k = 1 - std::exp(-dt * 14);
        time += ((c.on ? c.time : 0.0f) - time) * k;
        apart += ((c.mono ? 0.0f : 0.5f) - apart) * k * 0.6f;
        level += ((c.on ? Decibels::decibelsToGain(c.level) : 1.0f) - level) * k;
    }

    static const char* getShader() {
        return R"(
        #ifdef GL_ES
        precision highp float;
        #endif
        uniform vec2 res, late, amp, puck;
        uniform sampler2D env;
        uniform float frac, phase, sep, cy;

        float wave(vec2 p, float x, float lag, float gain, float soft) {
            float d = length((p - vec2(x, 0.0)) * vec2(1.0, 1.55));
            float age = d * 130.0 + frac - lag;
            float e = 0.0;
            for (int i = -2; i < 3; i++) e += texture2D(env, vec2((age + 0.5 + float(i) * soft) / 256.0, 0.5)).r * 0.2;
            e *= smoothstep(0.0, 9.0, age) * (1.0 - smoothstep(196.0, 250.0, age));
            return gain * e * sin((phase - age) * 6.28318 / 26.0) * exp(-d * 1.5);
        }
        float height(vec2 p, float soft) { return wave(p, -sep, late.x, amp.x, soft) + wave(p, sep, late.y, amp.y, soft); }

        void main() {
            vec2 uv = gl_FragCoord.xy / res;
            float unit = min(res.x * 0.76, res.y * 1.05);
            vec2 p = (gl_FragCoord.xy - vec2(res.x * 0.5, res.y * cy)) / unit;
            // the handle is a disc of frosted glass
            float glass = 1.0 - smoothstep(puck.y - 0.004, puck.y, length(p - vec2(puck.x, 0.0)));
            float q = clamp(1.6 / unit * res.x / 420.0, 0.004, 0.008) * (1.0 + 5.0 * glass), soft = 3.0 + 3.0 * glass;
            float c = height(p, soft), dx = height(p + vec2(q, 0.0), soft) - c, dy = height(p + vec2(0.0, q), soft) - c;
            vec3 n = normalize(vec3(-dx / q * 0.10, -dy / q * 0.10, 1.0));

            vec3 ice = vec3(0.50, 0.76, 1.0), ember = vec3(1.0, 0.36, 0.14);
            vec3 v = normalize(vec3(-p * 0.5, 1.3));
            vec3 a = normalize(vec3(-0.95, 0.42, 0.55) - vec3(p * 0.35, 0.0));
            vec3 b = normalize(vec3(0.95, 0.42, 0.55) - vec3(p * 0.35, 0.0));
            vec3 t = normalize(vec3(0.0, 0.9, 0.6));
            float da = max(dot(n, a), 0.0) - max(a.z, 0.0), db = max(dot(n, b), 0.0) - max(b.z, 0.0);
            float sa = pow(max(dot(n, normalize(a + v)), 0.0), 38.0), sb = pow(max(dot(n, normalize(b + v)), 0.0), 38.0);
            float st = pow(max(dot(n, normalize(t + v)), 0.0), 90.0);

            vec3 col = vec3(0.018, 0.026, 0.034) + vec3(0.012, 0.018, 0.024) * (1.0 - length(p));
            col += ice * (max(da, 0.0) * 0.75 + sa * 1.25) + ember * (max(db, 0.0) * 0.8 + sb * 1.35) + vec3(1.0, 0.97, 0.93) * st * 0.55;
            vec2 l = p + vec2(sep, 0.0), r = p - vec2(sep, 0.0);
            col += ice * exp(-60.0 * dot(l, l)) * 0.10 * amp.x + ember * exp(-60.0 * dot(r, r)) * 0.10 * amp.y;

            // the surface sinks into the dark behind the figures and the controls
            float off = uv.y - cy;
            col *= mix(0.07, 1.0, smoothstep(-0.25, -0.07, off)) * mix(1.0, 0.10, smoothstep(0.08, 0.29, off));
            col = pow(col / (1.0 + 0.45 * col), vec3(0.86));
            float grain = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453);
            gl_FragColor = vec4(col + (grain - 0.5) / 160.0, 1.0);
        })";
    }
};
}

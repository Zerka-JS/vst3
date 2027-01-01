#pragma once
#include "../Common/Shader.h"
#include "Picture.h"

namespace ui {
// Draws the sound as a lit liquid tube that the equaliser bends. Everything here runs on the OpenGL
// thread.
class Tube {
public:
    struct Layout { // in panel units, from the top left corner
        float width;
        float left, length; // from 20 Hz to 20 kHz
        float middle;       // height of 0 dB
        float reach;        // from there to the highest setting
        float range;        // dB over that distance
        std::array<float, 3> handles; // 0 to 1 along the tube
    };

    void create(OpenGLContext& context) {
        liquid = makeProgram(context, everywhere, getLiquid());
        vertices.create(context);
        curve.create();
        spectrum.create();
    }

    void destroy(OpenGLContext& context) {
        liquid.reset();
        vertices.destroy(context);
        curve.destroy();
        spectrum.destroy();
    }

    void render(OpenGLContext& context, int width, int height, const Picture& picture, int selected, const Layout& l) {
        using namespace ::juce::gl;
        glViewport(0, 0, width, height);
        OpenGLHelpers::clear(Colour(0xff06080a));
        if (liquid == nullptr) return; // no shaders on this machine: the controls still work on black
        picture.getFrame(frame);

        const float unit = (float) width / l.width;
        glDisable(GL_BLEND);
        liquid->use();
        spectrum.load(0, Spectrum::bins, Spectrum::history, frame.spectrum.data());
        curve.load(1, Picture::steps + 1, 1, frame.curve.data());
        liquid->setUniform("spec", (GLint) 0);
        liquid->setUniform("bend", (GLint) 1);
        liquid->setUniform("box", l.left * unit, (float) height - l.middle * unit, l.length * unit, l.reach * unit);
        liquid->setUniform("unit", unit);
        liquid->setUniform("range", l.range);
        liquid->setUniform("deepest", Picture::deepest);
        liquid->setUniform("handle", l.handles[0], l.handles[1], l.handles[2]);
        liquid->setUniform("sel", (float) selected);
        vertices.drawEverywhere(context, *liquid);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, 0);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, 0);
    }

private:
    std::unique_ptr<OpenGLShaderProgram> liquid;
    GreyTexture curve, spectrum;
    Vertices vertices;
    Picture::Frame frame;

    static const char* getLiquid() {
        return R"(
        #ifdef GL_ES
        precision highp float;
        #endif
        uniform vec4 box; // left, height of 0 dB, length, reach
        uniform float unit, range, deepest, sel;
        uniform vec3 handle;
        uniform sampler2D spec, bend;
        const vec3 ice = vec3(0.50, 0.76, 1.0), ember = vec3(1.0, 0.36, 0.14), night = vec3(0.020, 0.027, 0.034);

        // a blue lamp on the left, an orange one on the right and a white one above
        vec3 light(vec3 n, vec3 v) {
            vec3 a = vec3(-0.818, 0.361, 0.473), b = vec3(0.818, 0.361, 0.473), t = vec3(0.0, 0.832, 0.555);
            float da = max(max(dot(n, a), 0.0) - a.z, 0.0), db = max(max(dot(n, b), 0.0) - b.z, 0.0);
            float sa = pow(max(dot(n, normalize(a + v)), 0.0), 38.0), sb = pow(max(dot(n, normalize(b + v)), 0.0), 38.0);
            float st = pow(max(dot(n, normalize(t + v)), 0.0), 90.0);
            return ice * (da * 0.8 + sa * 1.25) + ember * (db * 0.85 + sb * 1.35) + vec3(1.0, 0.97, 0.93) * st * 0.6;
        }
        float line(float distance) { return exp(-pow(distance, 2.0)); }
        float energy(float x, float age) {
            float e = texture2D(spec, vec2(x, (age + 0.5) / 24.0)).r * 0.125;
            for (int i = -2; i < 3; i++) e += texture2D(spec, vec2(x + float(i) * 0.006, (age + 0.5) / 24.0)).r * 0.175;
            return e;
        }
        float thickness(float x, float age) { return 7.0 * unit + box.w * 0.34 * pow(energy(x, age), 0.8); }
        float curveAt(float texel) { return dot(texture2D(bend, vec2((texel + 0.5) / 257.0, 0.5)).rg, vec2(65280.0, 255.0) / 65535.0); }
        float curve(float x) { // in pixels
            float t = clamp(x, 0.0, 0.9999) * 256.0, i = floor(t);
            return (mix(curveAt(i), curveAt(i + 1.0), t - i) - 0.5) * deepest * box.w / range;
        }
        float glowOf(float at, float number, float x) {
            return line((x - at) * box.z / (70.0 * unit)) * (abs(number - sel) < 0.5 ? 1.0 : 0.35);
        }

        void main() {
            vec2 g = gl_FragCoord.xy;
            float x = (g.x - box.x) / box.z, y = g.y - box.y;
            vec3 hue = mix(ice, ember, smoothstep(0.05, 0.95, x));
            vec3 col = night + hue * 0.018 * line((x - 0.5) * 1.5) * line(y / (box.w * 1.1));

            // 0 dB, and 10 dB either way
            float ten = box.w * 10.0 / range, thin = 0.8 * unit;
            float guides = line(y / thin) * 0.10 + (line((y - ten) / thin) + line((y + ten) / thin)) * 0.05;
            col += vec3(0.8, 0.9, 1.0) * guides * step(0.5, fract(g.x / (7.0 * unit)));

            float q = 0.006, c = curve(x), slope = (curve(x + q) - curve(x - q)) / (2.0 * q * box.z);
            float shrink = 1.0 / sqrt(1.0 + slope * slope), d = (y - c) * shrink; // distance to the heart of the tube
            float glow = glowOf(handle.x, 0.0, x) + glowOf(handle.y, 1.0, x) + glowOf(handle.z, 2.0, x);

            // what is added or taken away: the space between the tube and 0 dB
            float side = c < 0.0 ? -1.0 : 1.0, between = smoothstep(-unit, unit, y * side) * smoothstep(-unit, unit, (c - y) * side);
            col += hue * between * (0.030 + 0.055 * abs(y) / box.w);

            for (int i = 3; i >= 0; i--) { // the sound of a moment ago stays behind as a veil
                float age = float(i) * 7.0, thick = thickness(x, age);
                float swell = (thickness(x + 0.008, age) - thick) / (0.008 * box.z), u = clamp(abs(d) / thick, 0.0, 1.0);
                float soft = 0.8 * unit * sqrt(1.0 + swell * swell), inTube = 1.0 - smoothstep(-soft, soft, abs(d) - thick);
                if (i > 0) col += hue * inTube * 0.040;
                else {
                    col += hue * exp(-max(abs(d) - thick, 0.0) / (26.0 * unit)) * 0.05 * (1.0 - inTube);
                    vec2 across = vec2(-slope, 1.0) * shrink, along = vec2(1.0, slope) * shrink;
                    vec3 n = normalize(vec3(across * (d < 0.0 ? -1.0 : 1.0) * u * u * 1.25 - along * swell * 0.55 * (1.0 - u * 0.3), 1.0));
                    vec3 v = normalize(vec3(-(x - 0.5) * 0.6, -y / box.w * 0.15, 1.3));
                    vec3 tube = vec3(0.05, 0.065, 0.08) + hue * (0.15 + 0.24 * energy(x, 0.0) + 0.10 * glow) + light(n, v) * 1.15;
                    col = mix(col, tube + pow(u, 10.0) * 0.10, inTube);
                }
            }
            // it gets lost in the dark above and below
            col = mix(night, col, smoothstep(-1.28, -1.02, y / box.w) * (1.0 - smoothstep(1.06, 1.30, y / box.w)));
            col = pow(max(col / (1.0 + 0.45 * col), 0.0), vec3(0.86));
            float grain = fract(sin(dot(g, vec2(12.9898, 78.233))) * 43758.5453);
            gl_FragColor = vec4(col + (grain - 0.5) / 160.0, 1.0);
        })";
    }
};
}

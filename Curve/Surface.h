#pragma once
#include "../Common/Shader.h"
#include "Picture.h"

namespace ui {
// Draws the sound as a lit liquid and, above it, the equaliser as a line of light. Everything here runs
// on the OpenGL thread.
class Surface {
public:
    struct Layout { // in panel units, from the top left corner; the spectrum takes the whole width
        float width;
        float middle; // height of 0 dB
        float bottom; // where the liquid lies
        float reach;  // from 0 dB to the highest level
        float range;  // dB over that distance
    };

    void create(OpenGLContext& context) {
        liquid = makeProgram(context, everywhere, getLiquid());
        vertices.create(context);
        curves.create();
        spectrum.create();
    }

    void destroy(OpenGLContext& context) {
        liquid.reset();
        vertices.destroy(context);
        curves.destroy();
        spectrum.destroy();
    }

    void render(OpenGLContext& context, int width, int height, const Picture& picture, const Layout& l) {
        using namespace ::juce::gl;
        glViewport(0, 0, width, height);
        OpenGLHelpers::clear(Colour(0xff06080a));
        if (liquid == nullptr) return; // no shaders on this machine: the controls still work on black
        picture.getFrame(frame);

        const float unit = (float) width / l.width;
        glDisable(GL_BLEND);
        liquid->use();
        spectrum.load(0, Spectrum::bins, Spectrum::history, frame.spectrum.data());
        curves.load(1, Picture::points, 2, frame.curves.data());
        liquid->setUniform("spec", (GLint) 0);
        liquid->setUniform("bend", (GLint) 1);
        liquid->setUniform("box", (float) height - l.middle * unit, (float) height - l.bottom * unit, (float) width, l.reach * unit);
        liquid->setUniform("unit", unit);
        liquid->setUniform("range", l.range);
        liquid->setUniform("deepest", Picture::deepest);
        liquid->setUniform("chosen", frame.chosen);
        vertices.drawEverywhere(context, *liquid);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, 0);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, 0);
    }

private:
    std::unique_ptr<OpenGLShaderProgram> liquid;
    GreyTexture curves, spectrum;
    Vertices vertices;
    Picture::Frame frame;

    static const char* getLiquid() {
        return R"(
        #ifdef GL_ES
        precision highp float;
        #endif
        uniform vec4 box; // height of 0 dB, height of the floor, width, reach
        uniform float unit, range, deepest, chosen;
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
        float surface(float x, float age) { return 4.0 * unit + box.w * 1.24 * pow(energy(x, age), 1.15); }
        float curveAt(float texel, float row) { return dot(texture2D(bend, vec2((texel + 0.5) / 513.0, (row + 0.5) / 2.0)).rg, vec2(65280.0, 255.0) / 65535.0); }
        float curve(float x, float row) { // in pixels
            float t = clamp(x, 0.0, 0.9999) * 512.0, i = floor(t);
            return (mix(curveAt(i, row), curveAt(i + 1.0, row), t - i) - 0.5) * deepest * box.w / range;
        }
        float between(float y, float c) { // the space between a curve and 0 dB
            float side = c < 0.0 ? -1.0 : 1.0;
            return smoothstep(-unit, unit, y * side) * smoothstep(-unit, unit, (c - y) * side);
        }

        void main() {
            vec2 g = gl_FragCoord.xy;
            float x = g.x / box.z, y = g.y - box.x, up = g.y - box.y;
            vec3 hue = mix(ice, ember, smoothstep(0.05, 0.95, x));
            vec3 col = night + hue * 0.016 * line((x - 0.5) * 1.5) * line(y / box.w);

            // 0 dB, and every 6 dB
            float six = box.w * 6.0 / range, thin = 0.8 * unit, guides = line(y / thin) * 0.13;
            for (int i = 1; i < 4; i++) guides += (line((y - float(i) * six) / thin) + line((y + float(i) * six) / thin)) * 0.045;
            col += vec3(0.8, 0.9, 1.0) * guides * step(0.5, fract(g.x / (7.0 * unit)));

            for (int i = 3; i >= 0; i--) { // the sound of a moment ago stays behind as a veil
                float age = float(i) * 7.0, h = surface(x, age);
                float slope = (surface(x + 0.008, age) - h) / (0.008 * box.z), shrink = 1.0 / sqrt(1.0 + slope * slope);
                float d = (h - up) * shrink, under = smoothstep(-0.8 * unit, 0.8 * unit, d) * step(0.0, up);
                if (i > 0) col += hue * under * 0.030;
                else {
                    float skin = exp(-max(d, 0.0) / (15.0 * unit)), deep = exp(-max(d, 0.0) / (box.w * 0.55));
                    vec3 v = normalize(vec3(-(x - 0.5) * 0.6, 0.1, 1.3)), n = normalize(vec3(vec2(-slope, 1.0) * shrink * skin * 1.25, 1.0));
                    vec3 body = vec3(0.030, 0.040, 0.050) + hue * (0.05 + 0.20 * deep * (0.35 + energy(x, 0.0))) + light(n, v) * 1.1 * smoothstep(0.0, 0.25, skin);
                    col += hue * exp(-max(-d, 0.0) / (22.0 * unit)) * 0.05 * (1.0 - under);
                    col = mix(col, body, under * 0.92);
                }
            }

            // what the selected band does, then the whole equaliser
            col += hue * between(y, curve(x, 1.0)) * (0.10 + 0.14 * min(abs(y) / box.w, 1.0)) * chosen;
            float q = 0.0035, c = curve(x, 0.0), slope = (curve(x + q, 0.0) - curve(x - q, 0.0)) / (2.0 * q * box.z);
            float d = abs(y - c) / sqrt(1.0 + slope * slope);
            float seen = smoothstep(-1.0, -0.98, y / box.w) * (1.0 - smoothstep(0.98, 1.0, y / box.w));
            col += hue * (between(y, c) * 0.035 + exp(-d / (9.0 * unit)) * 0.20 * seen);
            col = mix(col, mix(hue, vec3(1.0), 0.72) * 1.5, (1.0 - smoothstep(0.9 * unit, 1.9 * unit, d)) * seen);

            col = mix(night, col, smoothstep(-26.0 * unit, 0.0, up)); // dark below the floor
            col = pow(max(col / (1.0 + 0.45 * col), 0.0), vec3(0.86));
            float grain = fract(sin(dot(g, vec2(12.9898, 78.233))) * 43758.5453);
            gl_FragColor = vec4(col + (grain - 0.5) / 160.0, 1.0);
        })";
    }
};
}

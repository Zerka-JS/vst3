#pragma once
#include "../Common/Shader.h"
#include "Imager.h"
#include "Picture.h"

namespace ui {
// Draws the stereo scope and the frequency bar as lit liquid under glass. Everything here runs on
// the OpenGL thread.
class Surface {
public:
    struct Controls {
        std::array<float, Imager::numSplits> split{}; // 0 to 1 along the bar
        std::array<float, Imager::numBands> open{};   // 0 closed, 0.5 as recorded, 1 twice as wide
        std::array<bool, Imager::numBands> audible{};
        int selected = 0;
        Picture::View view = Picture::polar;
    };
    struct Layout { // in panel units, from the top left corner
        float width, height;
        Point<float> centre; // of the scope's base line
        float radius;
        Rectangle<float> bar;
    };

    void create(OpenGLContext& context) {
        glass = makeProgram(context, everywhere, getGlass());
        dots = makeProgram(context, getDotVertex(), getDotFragment());
        vertices.create(context);
        cloud.create();
        spectrum.create();
    }

    void destroy(OpenGLContext& context) {
        glass.reset();
        dots.reset();
        vertices.destroy(context);
        cloud.destroy();
        spectrum.destroy();
    }

    void render(OpenGLContext& context, int width, int height, const Picture& picture, const Controls& c, const Layout& l) {
        using namespace ::juce::gl;
        glViewport(0, 0, width, height);
        OpenGLHelpers::clear(Colour(0xff06080a));
        advance(c);
        if (glass == nullptr) return; // no shaders on this machine: the controls still work on black
        picture.getFrame(frame);

        const float w = (float) width, h = (float) height, unit = w / l.width;
        const float x = l.centre.x * unit, y = h - l.centre.y * unit, r = l.radius * unit;
        glDisable(GL_BLEND);
        glass->use();
        cloud.load(0, Picture::cloudW, Picture::cloudH, frame.cloud.data());
        spectrum.load(1, Spectrum::bins, Spectrum::history, frame.spectrum.data());
        glass->setUniform("cloud", (GLint) 0);
        glass->setUniform("spec", (GLint) 1);
        glass->setUniform("c", x, y);
        glass->setUniform("R", r);
        glass->setUniform("unit", unit);
        glass->setUniform("sel", (float) c.selected);
        glass->setUniform("xy", c.view == Picture::lissajous ? 1.0f : 0.0f);
        glass->setUniform("bar", l.bar.getX() * unit, h - l.bar.getBottom() * unit, l.bar.getWidth() * unit, l.bar.getHeight() * unit);
        glass->setUniform("cut", split[0], split[1], split[2]);
        glass->setUniform("open", open[0], open[1], open[2], open[3]);
        glass->setUniform("lit", lit[0], lit[1], lit[2], lit[3]);
        vertices.drawEverywhere(context, *glass);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, 0);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, 0);

        if (dots != nullptr && ! frame.points.empty()) {
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE);
            glEnable(GL_PROGRAM_POINT_SIZE);
            dots->use();
            dots->setUniform("res", w, h);
            dots->setUniform("c", x, y);
            dots->setUniform("R", r);
            dots->setUniform("unit", unit);
            vertices.draw(context, *dots, GL_POINTS, frame.points.data(), (int) frame.points.size() / 3, 3);
            glDisable(GL_PROGRAM_POINT_SIZE);
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        }
    }

private:
    std::unique_ptr<OpenGLShaderProgram> glass, dots;
    GreyTexture cloud, spectrum;
    Vertices vertices;
    Picture::Frame frame;
    double before = 0;
    std::array<float, Imager::numSplits> split{};
    std::array<float, Imager::numBands> open{}, lit{1, 1, 1, 1};

    void advance(const Controls& c) {
        const double now = Time::getMillisecondCounterHiRes() * 0.001;
        const float dt = (float) jlimit(0.0, 0.1, now - before), k = before > 0 ? 1 - std::exp(-dt * 18) : 1.0f;
        before = now;
        for (size_t i = 0; i < split.size(); ++i) split[i] += (c.split[i] - split[i]) * jmin(1.0f, k * 1.5f);
        for (size_t i = 0; i < open.size(); ++i) {
            open[i] += (c.open[i] - open[i]) * k;
            lit[i] += ((c.audible[i] ? 1.0f : 0.22f) - lit[i]) * k;
        }
    }

    static const char* getGlass() {
        return R"(
        #ifdef GL_ES
        precision highp float;
        #endif
        uniform vec2 c;
        uniform float R, unit, sel, xy;
        uniform vec4 bar, open, lit;
        uniform vec3 cut;
        uniform sampler2D cloud, spec;
        const vec3 ice = vec3(0.50, 0.76, 1.0), ember = vec3(1.0, 0.36, 0.14);

        // a blue lamp on the left, an orange one on the right and a white one above
        vec3 light(vec3 n, vec3 v) {
            vec3 a = vec3(-0.818, 0.361, 0.473), b = vec3(0.818, 0.361, 0.473), t = vec3(0.0, 0.832, 0.555);
            float da = max(max(dot(n, a), 0.0) - a.z, 0.0), db = max(max(dot(n, b), 0.0) - b.z, 0.0);
            float sa = pow(max(dot(n, normalize(a + v)), 0.0), 38.0), sb = pow(max(dot(n, normalize(b + v)), 0.0), 38.0);
            float st = pow(max(dot(n, normalize(t + v)), 0.0), 90.0);
            return ice * (da * 0.8 + sa * 1.25) + ember * (db * 0.85 + sb * 1.35) + vec3(1.0, 0.97, 0.93) * st * 0.55;
        }
        float line(float distance) { return exp(-pow(distance, 2.0)); }

        float cloudAt(vec2 texel) { return dot(texture2D(cloud, (texel + 0.5) / vec2(160.0, 84.0)).rg, vec2(65280.0, 255.0) / 65535.0); }
        // A cubic spline through the cloud, so that the light shows no trace of its grid: the slope and the height.
        vec4 weights(float f) { return vec4((1.0 - f) * (1.0 - f) * (1.0 - f), 4.0 - 6.0 * f * f + 3.0 * f * f * f, 1.0 + 3.0 * f + 3.0 * f * f - 3.0 * f * f * f, f * f * f) / 6.0; }
        vec4 slopes(float f) { return vec4(-(1.0 - f) * (1.0 - f), 3.0 * f * f - 4.0 * f, 1.0 + 2.0 * f - 3.0 * f * f, f * f) * 0.5; }
        vec3 height(vec2 p) {
            vec2 t = vec2((p.x / 1.06 + 1.0) * 79.5, p.y / 1.06 * 81.0 + 1.0), i = floor(t), f = t - i;
            vec4 wx = weights(f.x), wy = weights(f.y), sx = slopes(f.x), sy = slopes(f.y);
            vec3 sum = vec3(0.0);
            for (int k = 0; k < 4; k++) {
                float j = i.y + float(k) - 1.0;
                vec4 row = vec4(cloudAt(vec2(i.x - 1.0, j)), cloudAt(vec2(i.x, j)), cloudAt(vec2(i.x + 1.0, j)), cloudAt(vec2(i.x + 2.0, j)));
                vec4 pick = k == 0 ? vec4(1.0, 0.0, 0.0, 0.0) : k == 1 ? vec4(0.0, 1.0, 0.0, 0.0) : k == 2 ? vec4(0.0, 0.0, 1.0, 0.0) : vec4(0.0, 0.0, 0.0, 1.0);
                sum += vec3(dot(row, sx) * dot(wy, pick), dot(row, wx) * dot(sy, pick), dot(row, wx) * dot(wy, pick));
            }
            return sum * vec3(79.5 / 1.06, 81.0 / 1.06, 1.0);
        }
        float energy(float x, float age) {
            float e = texture2D(spec, vec2(x, (age + 0.5) / 24.0)).r * 0.125;
            for (int i = -2; i < 3; i++) e += texture2D(spec, vec2(x + float(i) * 0.006, (age + 0.5) / 24.0)).r * 0.175;
            return e;
        }

        vec3 scope(vec2 p, vec3 col) {
            float mirror = p.y < 0.0 ? 0.30 * exp(p.y * 11.0) : 1.0; // the base line reflects what stands on it
            vec2 m = vec2(p.x, abs(p.y));
            float r = length(m), angle = atan(m.x, max(m.y, 0.0005)), px = 1.0 / R, thin = unit / R;
            float edge = xy > 0.5 ? (abs(m.x) + abs(m.y - 0.5) - 0.5) * 0.7071 : r - 1.0;
            vec3 hue = mix(ice, ember, smoothstep(-0.7, 0.7, m.x));
            float inside = 1.0 - smoothstep(-px, px, edge), h = 0.0;
            vec2 slope = vec2(0.0);
            if (inside > 0.0) { vec3 s = height(m); slope = s.xy; h = s.z; }
            float rim = clamp(1.0 + edge / 0.022, 0.0, 1.0);
            vec2 outward = xy > 0.5 ? vec2(m.x < 0.0 ? -0.7071 : 0.7071, m.y < 0.5 ? -0.7071 : 0.7071) : m / max(r, 0.001);
            vec3 n = normalize(vec3(-slope * 0.34 + outward * rim * rim * 0.85, 1.0)), v = normalize(vec3(-p * 0.4, 1.3));
            vec3 plate = vec3(0.018, 0.025, 0.032) + hue * 0.022 * (1.0 - r * 0.5) + light(n, v) * mix(0.55, 1.0, clamp(h * 3.0, 0.0, 1.0)) + hue * h * h * 0.16;
            float guide = xy > 0.5 ? (line(m.x / thin) + line((m.y - 0.5) / thin)) * 0.13
                                   : line((abs(angle) - 0.7854) * r / thin) * 0.20 + line((r - 0.5) / thin) * 0.13;
            plate += guide * hue * (1.0 - h * 0.8);
            col = mix(col, plate, inside * mirror);
            return col + hue * exp(-max(edge, 0.0) * 9.0) * (1.0 - inside) * 0.05 * (p.y < 0.0 ? exp(p.y * 5.0) : 1.0);
        }

        // distance to a rounded box
        float box(vec2 z, vec2 halfSize, float corner) {
            vec2 d = abs(z) - halfSize + corner;
            return length(max(d, 0.0)) + min(max(d.x, d.y), 0.0) - corner;
        }

        // Each band is a basin. The plate in it opens from the middle as the band gets wider, and the
        // spectrum swells with it.
        vec3 basin(vec2 at, float stripe, vec3 col) {
            vec4 k = at.x < cut.x ? vec4(1.0, 0.0, 0.0, 0.0) : at.x < cut.y ? vec4(0.0, 1.0, 0.0, 0.0) : at.x < cut.z ? vec4(0.0, 0.0, 1.0, 0.0) : vec4(0.0, 0.0, 0.0, 1.0);
            float from = dot(k, vec4(0.0, cut)), to = dot(k, vec4(cut, 1.0)), wide = max(dot(k, open), 0.022);
            float chosen = abs(dot(k, vec4(0.0, 1.0, 2.0, 3.0)) - sel) < 0.5 ? 1.0 : 0.0;
            float tall = bar.w * 0.5, y = (at.y - 0.5) * bar.w;
            vec2 z = vec2((at.x - (from + to) * 0.5) * bar.z, y), halfSize = vec2((to - from) * 0.5 * bar.z - 3.0 * unit, tall);
            float inBasin = 1.0 - smoothstep(-0.7, 0.7, box(z, halfSize, 9.0 * unit));
            halfSize.y = wide * tall;
            float d = box(z, halfSize, min(9.0 * unit, halfSize.y)), inPlate = 1.0 - smoothstep(-0.7, 0.7, d);

            vec3 hue = mix(ice, ember, smoothstep(0.0, 1.0, at.x)), v = normalize(vec3(-(at.x - 0.5) * 0.5, -y / tall * 0.12, 1.3));
            vec3 floorColour = vec3(0.026, 0.034, 0.042) + vec3(0.06) * line((abs(y) - tall * 0.5) / (0.8 * unit)) * stripe;
            float bevel = clamp(1.0 + d / (6.0 * unit), 0.0, 1.0);
            vec2 outward = max(abs(z) - halfSize + 6.0 * unit, 0.0) * sign(z);
            outward /= max(length(outward), 0.001);
            vec3 plate = vec3(0.030, 0.040, 0.050) + hue * (0.022 + 0.026 * chosen) + light(normalize(vec3(outward * bevel * bevel * 0.85, 1.0)), v) * 0.8;
            for (int i = 3; i >= 0; i--) { // the sound of a moment ago stays behind as a veil
                float age = float(i) * 7.0, e = energy(at.x, age);
                float thick = wide * tall * (0.045 + 0.90 * pow(e, 0.8)), next = wide * tall * (0.045 + 0.90 * pow(energy(at.x + 0.008, age), 0.8));
                float slope = (next - thick) / (0.008 * bar.z), u = clamp(abs(y) / max(thick, 1.0), 0.0, 1.0), soft = 0.8 * unit * sqrt(1.0 + slope * slope);
                float in2 = 1.0 - smoothstep(-soft, soft, abs(y) - thick);
                if (i > 0) plate += hue * in2 * 0.045;
                else {
                    vec3 n = normalize(vec3(-slope * 0.55 * (1.0 - u * 0.3), sign(y) * u * u * 1.15, 1.0));
                    plate = mix(plate, vec3(0.05, 0.065, 0.08) + hue * (0.16 + 0.22 * e) + light(n, v) * 1.1, in2);
                }
            }
            plate += mix(hue, vec3(1.0), chosen) * line(d / (1.2 * unit)) * (0.25 + 0.60 * chosen);
            return mix(col, mix(floorColour, plate, inPlate) * dot(k, lit), inBasin);
        }

        void main() {
            vec2 g = gl_FragCoord.xy, at = (g - bar.xy) / bar.zw;
            vec3 col = scope((g - c) / R, vec3(0.020, 0.027, 0.034));
            if (at.x > -0.02 && at.x < 1.02 && at.y > -0.1 && at.y < 1.1) col = basin(at, step(0.5, fract(g.x / (7.0 * unit))), col);
            col = pow(max(col / (1.0 + 0.45 * col), 0.0), vec3(0.86));
            float grain = fract(sin(dot(g, vec2(12.9898, 78.233))) * 43758.5453);
            gl_FragColor = vec4(col + (grain - 0.5) / 160.0, 1.0);
        })";
    }

    static const char* getDotVertex() {
        return R"(
        attribute vec3 corner; // x, y, age
        uniform vec2 res, c;
        uniform float R, unit;
        varying vec4 tint;
        void main() {
            gl_Position = vec4((c + corner.xy * R) / res * 2.0 - 1.0, 0.0, 1.0);
            gl_PointSize = 1.5 * max(1.0, unit);
            float fresh = 1.0 - corner.z;
            tint = vec4(mix(vec3(0.72, 0.88, 1.0), vec3(1.0, 0.66, 0.48), smoothstep(-0.35, 0.35, corner.x)) * fresh * fresh * 0.30, 1.0);
        })";
    }
    static const char* getDotFragment() {
        return R"(
        #ifdef GL_ES
        precision mediump float;
        #endif
        varying vec4 tint;
        void main() { gl_FragColor = tint; })";
    }
};
}

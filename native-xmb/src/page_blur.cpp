#include "page_blur.h"

#include <QtDebug>
#include <algorithm>
#include <cmath>

namespace xmb {
namespace {
const char* kVertex = R"(#version 330 core
out vec2 uv;
void main(){ vec2 p = vec2((gl_VertexID & 1) * 2.0, (gl_VertexID >> 1) * 2.0); uv = p; gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); })";
// 13 taps, weights for sigma 3.125 texels (12.5 px at full 1080p over a quarter-size buffer).
const char* kBlur = R"(#version 330 core
in vec2 uv; out vec4 colour;
uniform sampler2D source; uniform vec2 step; uniform float weights[7];
void main(){
    vec4 sum = texture(source, uv) * weights[0];
    for (int i = 1; i < 7; ++i) sum += (texture(source, uv + step * float(i)) + texture(source, uv - step * float(i))) * weights[i];
    colour = sum;
})";
const char* kDraw = R"(#version 330 core
in vec2 uv; out vec4 colour;
uniform sampler2D source; uniform float amount;
void main(){ colour = vec4(texture(source, uv).rgb, amount); })";
}

bool PageBlur::ensure(QOpenGLFunctions_3_3_Core& gl, int width, int height) {
    if (failed_) return false;
    if (!programs_) {
        if (!blur_.addShaderFromSourceCode(QOpenGLShader::Vertex, kVertex) || !blur_.addShaderFromSourceCode(QOpenGLShader::Fragment, kBlur) || !blur_.link()
            || !draw_.addShaderFromSourceCode(QOpenGLShader::Vertex, kVertex) || !draw_.addShaderFromSourceCode(QOpenGLShader::Fragment, kDraw) || !draw_.link()) {
            qWarning().noquote() << "page blur: shaders unavailable:" << blur_.log() << draw_.log();
            failed_ = true; return false;
        }
        gl.glGenVertexArrays(1, &vao_);
        programs_ = true;
    }
    if (width == width_ && height == height_ && resolveFbo_) return true;
    release(gl);
    width_ = width; height_ = height;
    const auto make = [&](GLuint& fbo, GLuint& tex, int w, int h) {
        gl.glGenTextures(1, &tex); gl.glBindTexture(GL_TEXTURE_2D, tex);
        gl.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        gl.glGenFramebuffers(1, &fbo); gl.glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        gl.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    };
    make(resolveFbo_, resolveTex_, width, height);
    const int qw = std::max(1, width / 4), qh = std::max(1, height / 4);
    make(fbo_[0], tex_[0], qw, qh); make(fbo_[1], tex_[1], qw, qh);
    gl.glBindTexture(GL_TEXTURE_2D, 0);
    // Never blit or draw through an incomplete target: on AMD drivers that is a driver error instead of a skipped effect.
    bool complete = true;
    for (const GLuint fbo : {resolveFbo_, fbo_[0], fbo_[1]}) {
        gl.glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        if (gl.glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) complete = false;
    }
    if (!complete) {
        qWarning().noquote() << "page blur: framebuffers incomplete; page blur disabled";
        release(gl); failed_ = true; return false;
    }
    return true;
}

void PageBlur::apply(QOpenGLFunctions_3_3_Core& gl, GLuint framebuffer, int width, int height, double amount) {
    if (amount <= 0.001 || width <= 0 || height <= 0) return;
    if (!ensure(gl, width, height)) { gl.glBindFramebuffer(GL_FRAMEBUFFER, framebuffer); return; }   // ensure() leaves its own target bound
    const int qw = std::max(1, width / 4), qh = std::max(1, height / 4);
    // State the blits and fullscreen passes must not inherit from the UI painter.
    gl.glDisable(GL_SCISSOR_TEST); gl.glDisable(GL_DEPTH_TEST); gl.glDisable(GL_STENCIL_TEST); gl.glDisable(GL_CULL_FACE); gl.glDisable(GL_FRAMEBUFFER_SRGB);
    gl.glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    // 1. Resolve the (possibly multisampled) framebuffer 1:1, then downscale it to a quarter.
    gl.glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer); gl.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolveFbo_);
    gl.glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    gl.glBindFramebuffer(GL_READ_FRAMEBUFFER, resolveFbo_); gl.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo_[0]);
    gl.glBlitFramebuffer(0, 0, width, height, 0, 0, qw, qh, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    // 2. Separable Gaussian at quarter size; sigma follows the framebuffer height (12.5 px at 1080p).
    const float sigma = float(12.5 * height / 1080.0 / 4.0);
    float weights[7]; float total = 0;
    for (int i = 0; i < 7; ++i) { weights[i] = std::exp(-float(i * i) / (2.f * sigma * sigma)); total += i ? 2 * weights[i] : weights[i]; }
    for (float& w : weights) w /= total;
    gl.glDisable(GL_BLEND); gl.glViewport(0, 0, qw, qh); gl.glBindVertexArray(vao_);
    blur_.bind(); blur_.setUniformValue("source", 0); blur_.setUniformValueArray("weights", weights, 7, 1);
    gl.glActiveTexture(GL_TEXTURE0);
    const float scale = std::max(1.f, sigma / 3.f);   // a wider blur spreads the taps instead of adding more
    gl.glBindFramebuffer(GL_FRAMEBUFFER, fbo_[1]); gl.glBindTexture(GL_TEXTURE_2D, tex_[0]);
    blur_.setUniformValue("step", QVector2D(scale / float(qw), 0.f)); gl.glDrawArrays(GL_TRIANGLES, 0, 3);
    gl.glBindFramebuffer(GL_FRAMEBUFFER, fbo_[0]); gl.glBindTexture(GL_TEXTURE_2D, tex_[1]);
    blur_.setUniformValue("step", QVector2D(0.f, scale / float(qh))); gl.glDrawArrays(GL_TRIANGLES, 0, 3);
    blur_.release();
    // 3. Draw it back over the framebuffer at `amount`.
    gl.glBindFramebuffer(GL_FRAMEBUFFER, framebuffer); gl.glViewport(0, 0, width, height);
    gl.glEnable(GL_BLEND); gl.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    draw_.bind(); draw_.setUniformValue("source", 0); draw_.setUniformValue("amount", float(std::clamp(amount, 0.0, 1.0)));
    gl.glBindTexture(GL_TEXTURE_2D, tex_[0]); gl.glDrawArrays(GL_TRIANGLES, 0, 3);
    draw_.release(); gl.glDisable(GL_BLEND); gl.glBindVertexArray(0); gl.glBindTexture(GL_TEXTURE_2D, 0);
}

void PageBlur::release(QOpenGLFunctions_3_3_Core& gl) {
    if (resolveFbo_) { gl.glDeleteFramebuffers(1, &resolveFbo_); gl.glDeleteTextures(1, &resolveTex_); resolveFbo_ = resolveTex_ = 0; }
    for (int i = 0; i < 2; ++i) if (fbo_[i]) { gl.glDeleteFramebuffers(1, &fbo_[i]); gl.glDeleteTextures(1, &tex_[i]); fbo_[i] = tex_[i] = 0; }
    width_ = height_ = 0;
}

} // namespace xmb

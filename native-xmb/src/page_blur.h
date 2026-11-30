#pragma once

#include <QOpenGLFunctions_3_3_Core>
#include <QOpenGLShaderProgram>

namespace xmb {

// The console blurs a theme's or wallpaper's picture behind an open page (fitted 2026-11-30 against the recaptured
// Air Paint System Settings frame: no scale, a Gaussian of about 12.5 px at 1080p, and none of the root's 35/255
// veil). PageBlur blurs whatever the framebuffer holds at the moment it is called - the backdrop, before any row or
// icon is drawn - and draws the result back over it at `amount` (0 = untouched, 1 = fully blurred).
// The blur runs at a quarter of the framebuffer's size: a separable 13-tap Gaussian there, then a linear upscale.
class PageBlur {
public:
    void apply(QOpenGLFunctions_3_3_Core& gl, GLuint framebuffer, int width, int height, double amount);
    void release(QOpenGLFunctions_3_3_Core& gl);
private:
    bool ensure(QOpenGLFunctions_3_3_Core& gl, int width, int height);
    QOpenGLShaderProgram blur_, draw_;
    bool programs_ = false, failed_ = false;
    GLuint resolveFbo_ = 0, resolveTex_ = 0, fbo_[2] = {0, 0}, tex_[2] = {0, 0}, vao_ = 0;
    int width_ = 0, height_ = 0;
};

} // namespace xmb

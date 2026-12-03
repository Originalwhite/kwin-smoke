#include "smokeeffect.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string>

#include <KConfigGroup>
#include <QImage>
#include <QLoggingCategory>

#include "core/output.h"
#include "core/region.h"
#include "core/rendertarget.h"
#include "core/renderviewport.h"
#include "effect/effecthandler.h"

#include "smoke_shaders_generated.hpp"

Q_LOGGING_CATEGORY(KWIN_SMOKE, "kwin_effect_hyprsmoke", QtInfoMsg)

using namespace Qt::StringLiterals;

namespace KWin
{

namespace
{

// Saves every piece of GL state the smoke passes touch and puts it back on destruction, so
// KWin's own renderer never notices we were there.
class GlStateGuard
{
public:
    GlStateGuard()
    {
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &m_drawFbo);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &m_readFbo);
        glGetIntegerv(GL_VIEWPORT, m_viewport.data());
        glGetIntegerv(GL_CURRENT_PROGRAM, &m_program);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &m_vao);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &m_arrayBuffer);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &m_activeTexture);
        for (GLuint i = 0; i < UNITS; ++i) {
            glActiveTexture(GL_TEXTURE0 + i);
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &m_tex2d[i]);
            glGetIntegerv(GL_TEXTURE_BINDING_3D, &m_tex3d[i]);
        }
        glActiveTexture(static_cast<GLenum>(m_activeTexture));
        m_blend = glIsEnabled(GL_BLEND);
        m_scissor = glIsEnabled(GL_SCISSOR_TEST);
        glGetIntegerv(GL_BLEND_SRC_RGB, &m_blendSrcRgb);
        glGetIntegerv(GL_BLEND_DST_RGB, &m_blendDstRgb);
        glGetIntegerv(GL_BLEND_SRC_ALPHA, &m_blendSrcAlpha);
        glGetIntegerv(GL_BLEND_DST_ALPHA, &m_blendDstAlpha);
        glGetFloatv(GL_COLOR_CLEAR_VALUE, m_clear.data());
    }
    ~GlStateGuard()
    {
        for (GLuint i = 0; i < UNITS; ++i) {
            glActiveTexture(GL_TEXTURE0 + i);
            glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(m_tex2d[i]));
            glBindTexture(GL_TEXTURE_3D, static_cast<GLuint>(m_tex3d[i]));
        }
        glActiveTexture(static_cast<GLenum>(m_activeTexture));
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(m_drawFbo));
        glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(m_readFbo));
        glViewport(m_viewport[0], m_viewport[1], m_viewport[2], m_viewport[3]);
        glUseProgram(static_cast<GLuint>(m_program));
        glBindVertexArray(static_cast<GLuint>(m_vao));
        glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(m_arrayBuffer));
        m_blend ? glEnable(GL_BLEND) : glDisable(GL_BLEND);
        m_scissor ? glEnable(GL_SCISSOR_TEST) : glDisable(GL_SCISSOR_TEST);
        glBlendFuncSeparate(m_blendSrcRgb, m_blendDstRgb, m_blendSrcAlpha, m_blendDstAlpha);
        glClearColor(m_clear[0], m_clear[1], m_clear[2], m_clear[3]);
    }
    GlStateGuard(const GlStateGuard &) = delete;
    GlStateGuard &operator=(const GlStateGuard &) = delete;

private:
    static constexpr GLuint UNITS = 7; // the smoke material uses units 0-6
    GLint m_drawFbo = 0, m_readFbo = 0, m_program = 0, m_vao = 0, m_arrayBuffer = 0, m_activeTexture = GL_TEXTURE0;
    std::array<GLint, 4> m_viewport{};
    std::array<GLint, UNITS> m_tex2d{}, m_tex3d{};
    GLboolean m_blend = GL_FALSE, m_scissor = GL_FALSE;
    GLint m_blendSrcRgb = GL_ONE, m_blendDstRgb = GL_ZERO, m_blendSrcAlpha = GL_ONE, m_blendDstAlpha = GL_ZERO;
    std::array<GLfloat, 4> m_clear{};
};

bool contextIsGles()
{
    const auto *version = reinterpret_cast<const char *>(glGetString(GL_VERSION));
    return version && std::strstr(version, "OpenGL ES");
}

// The hyprimate shaders target GLSL ES 3.00. Desktop GL contexts get the equivalent 3.30
// core header; precision qualifiers are accepted (and ignored) there.
std::string withVersion(std::string_view source, bool gles)
{
    constexpr std::string_view ES_HEADER = "#version 300 es";
    std::string text(source);
    if (!gles && text.starts_with(ES_HEADER)) {
        text.replace(0, ES_HEADER.size(), "#version 330 core");
    }
    return text;
}

GLuint compileStage(GLenum stage, const std::string &source, const char *label)
{
    const GLuint shader = glCreateShader(stage);
    const char *text = source.c_str();
    glShaderSource(shader, 1, &text, nullptr);
    glCompileShader(shader);
    GLint ok = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        std::array<char, 4096> log{};
        glGetShaderInfoLog(shader, log.size(), nullptr, log.data());
        qCWarning(KWIN_SMOKE) << "shader" << label << "failed to compile:" << log.data();
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

GLuint linkProgram(const std::string &vertex, const std::string &fragment, const char *label)
{
    const GLuint vs = compileStage(GL_VERTEX_SHADER, vertex, label);
    const GLuint fs = compileStage(GL_FRAGMENT_SHADER, fragment, label);
    if (!vs || !fs) {
        glDeleteShader(vs);
        glDeleteShader(fs);
        return 0;
    }
    const GLuint program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        std::array<char, 4096> log{};
        glGetProgramInfoLog(program, log.size(), nullptr, log.data());
        qCWarning(KWIN_SMOKE) << "program" << label << "failed to link:" << log.data();
        glDeleteProgram(program);
        return 0;
    }
    return program;
}

constexpr std::string_view BLIT_VERTEX = R"GLSL(#version 300 es
precision highp float;
layout(location = 0) in vec2 a_position;
layout(location = 1) in vec2 a_texcoord;
uniform mat4 u_mvp;
out vec2 v_uv;
void main() {
    v_uv = a_texcoord;
    gl_Position = u_mvp * vec4(a_position, 0.0, 1.0);
}
)GLSL";

constexpr std::string_view BLIT_FRAGMENT = R"GLSL(#version 300 es
precision highp float;
uniform sampler2D u_texture;
in vec2 v_uv;
out vec4 frag;
void main() { frag = texture(u_texture, v_uv); }
)GLSL";

// Debug aid: with HYPRSMOKE_DUMP=<dir>, frame 20 of every animation saves the window snapshot
// and the smoke canvas as PNGs (raw GL rows, so they appear upside down).
void dumpFramebuffer(GLuint fbo, const QSize &size, const QString &path)
{
    QImage image(size, QImage::Format_RGBA8888);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, size.width(), size.height(), GL_RGBA, GL_UNSIGNED_BYTE, image.bits());
    image.save(path);
}

// KWin's GLTexture applies filter/wrap lazily in its own bind(); the smoke shaders bind the raw
// texture, so set real sampler state up front. Without it the default mipmapped min filter
// leaves the texture incomplete and every sample reads opaque black.
std::unique_ptr<GLTexture> allocateSampledTexture(const QSize &size)
{
    auto texture = GLTexture::allocate(GL_RGBA8, size);
    if (!texture) {
        return nullptr;
    }
    GLint previous = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous);
    glBindTexture(GL_TEXTURE_2D, texture->texture());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previous));
    // Keep KWin's bookkeeping in agreement in case it ever binds these itself.
    texture->setFilter(GL_LINEAR);
    texture->setWrapMode(GL_CLAMP_TO_EDGE);
    return texture;
}

QSize devicePixels(double width, double height, double scale)
{
    return QSize(std::max(1, int(std::ceil(width * scale))), std::max(1, int(std::ceil(height * scale))));
}

} // namespace

SmokeEffect::SmokeEffect()
{
    connect(effects, &EffectsHandler::windowAdded, this, &SmokeEffect::windowAdded);
    connect(effects, &EffectsHandler::windowClosed, this, &SmokeEffect::windowClosed);
    connect(effects, &EffectsHandler::windowDeleted, this, &SmokeEffect::windowDeleted);
    connect(effects, &EffectsHandler::windowDataChanged, this, &SmokeEffect::windowDataChanged);
    reconfigure(ReconfigureAll);
    for (EffectWindow *w : effects->stackingOrder()) {
        watchWindow(w);
    }
    qCInfo(KWIN_SMOKE) << "smoke effect loaded";
}

void SmokeEffect::reconfigure(ReconfigureFlags)
{
    effects->config()->reparseConfiguration();
    m_settings = HyprSmoke::Settings::load(HyprSmoke::Settings::group(effects->config()));
    auto &p = m_params;
    p = hyprimate::SmokeParams{};
    p.strength = m_settings.movement ? m_settings.strength : 0.0;
    p.turbulence = m_settings.turbulence;
    p.trail = m_settings.trail;
    p.reform = m_settings.reform;
    p.mass = m_settings.mass;
    p.roundness = m_settings.roundness;
    p.density = m_settings.density;
    p.variation = m_settings.variation;
    p.color = m_settings.color;
    p.close_residual = m_settings.fadeOut / 1000.0;
    smoke_set_grid_resolution(m_settings.gridResolution);
    for (auto &[window, anim] : m_animations) {
        anim->params = m_params;
    }
    qCInfo(KWIN_SMOKE) << "settings: density" << p.density << "color" << Qt::hex << p.color << Qt::dec
                       << "grid" << m_settings.gridResolution << "close" << m_settings.closeDirection
                       << "walls" << m_settings.walls << "movement" << m_settings.movement;
}

SmokeEffect::Animation &SmokeEffect::createAnimation(EffectWindow *w)
{
    auto &slot = m_animations[w];
    if (!slot) {
        slot = std::make_unique<Animation>();
        slot->smoke.seed(hyprimate::splitmix64(m_seed));
        slot->params = m_params;
        slot->lastGeometry = w->frameGeometry();
    }
    return *slot;
}

bool SmokeEffect::isInteractive(EffectWindow *w)
{
    return w->isUserMove() || w->isUserResize();
}

SmokeEffect::~SmokeEffect()
{
    // Stop listening first: dropping a closing window's deleted-ref below emits windowDeleted,
    // which must not reach a half-destroyed map.
    disconnect(effects, nullptr, this, nullptr);
    auto animations = std::move(m_animations);
    m_animations.clear();
    if (effects->makeOpenGLContextCurrent()) {
        for (auto &[window, anim] : animations) {
            releaseAnimation(*anim);
        }
        releaseGl();
    }
    animations.clear();
}

bool SmokeEffect::supported()
{
    return effects->isOpenGLCompositing() && effects->animationsSupported();
}

bool SmokeEffect::ensureGl()
{
    if (m_glReady || m_glFailed) {
        return m_glReady;
    }
    // Setup binds textures and switches the active unit; KWin expects all of that untouched.
    const GlStateGuard guard;
    const bool gles = contextIsGles();
    const std::string vertex = withVersion(smoke_shader::VERTEX, gles);
    const std::array<std::pair<std::string_view, const char *>, SSmokePrograms::ProgramCount> fragments{{
        {smoke_shader::VELOCITY, "velocity"},
        {smoke_shader::DIVERGENCE, "divergence"},
        {smoke_shader::PRESSURE, "pressure"},
        {smoke_shader::PROJECT, "project"},
        {smoke_shader::ADVECT, "advect"},
        {smoke_shader::DYE, "dye"},
        {smoke_shader::COMPOSITE, "composite"},
    }};
    SSmokePrograms programs;
    bool ok = true;
    for (std::size_t i = 0; i < fragments.size() && ok; ++i) {
        programs.ids[i] = linkProgram(vertex, withVersion(fragments[i].first, gles), fragments[i].second);
        ok = programs.ids[i] != 0;
    }
    m_programs = programs.ids;
    m_blitProgram = ok ? linkProgram(withVersion(BLIT_VERTEX, gles), withVersion(BLIT_FRAGMENT, gles), "blit") : 0;
    ok = ok && m_blitProgram != 0 && m_material.initialize(programs);
    if (ok) {
        m_blitMvp = glGetUniformLocation(m_blitProgram, "u_mvp");
        m_blitTexture = glGetUniformLocation(m_blitProgram, "u_texture");
        GLint previousVao = 0, previousBuffer = 0;
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &previousVao);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &previousBuffer);
        glGenVertexArrays(1, &m_blitVao);
        glGenBuffers(1, &m_blitVbo);
        glBindVertexArray(m_blitVao);
        glBindBuffer(GL_ARRAY_BUFFER, m_blitVbo);
        glBufferData(GL_ARRAY_BUFFER, 24 * sizeof(GLfloat), nullptr, GL_STREAM_DRAW);
        glEnableVertexAttribArray(0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat), nullptr);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat), reinterpret_cast<void *>(2 * sizeof(GLfloat)));
        glBindVertexArray(static_cast<GLuint>(previousVao));
        glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(previousBuffer));
    }
    if (!ok) {
        qCWarning(KWIN_SMOKE) << "smoke effect disabled: GL setup failed";
        releaseGl();
        m_glFailed = true;
        return false;
    }
    qCInfo(KWIN_SMOKE) << "smoke effect GL ready, gles =" << gles;
    m_glReady = true;
    return true;
}

void SmokeEffect::releaseGl()
{
    m_material.release();
    for (GLuint &program : m_programs) {
        if (program) {
            glDeleteProgram(program);
        }
        program = 0;
    }
    if (m_blitProgram) {
        glDeleteProgram(m_blitProgram);
    }
    if (m_blitVbo) {
        glDeleteBuffers(1, &m_blitVbo);
    }
    if (m_blitVao) {
        glDeleteVertexArrays(1, &m_blitVao);
    }
    m_blitProgram = m_blitVbo = m_blitVao = 0;
    m_glReady = false;
}

void SmokeEffect::releaseAnimation(Animation &anim)
{
    anim.field.release();
    anim.snapshotFbo.reset();
    anim.snapshot.reset();
    anim.canvasFbo.reset();
    anim.canvas.reset();
}

bool SmokeEffect::isRealWindow(EffectWindow *w)
{
    if (w->isPopupWindow() || w->isOutline() || w->isLockScreen()) {
        return false;
    }
    if (w->isX11Client() && !w->isManaged()) {
        return false;
    }
    return w->isNormalWindow() || w->isDialog();
}

hyprimate::SmokeRoute SmokeEffect::closeRoute(EffectWindow *w) const
{
    // "inside" swirls away in place; an edge sends the smoke out through that screen edge.
    // reach is the distance from the window centre to the edge, as in hyprimate.
    const LogicalOutput *screen = w->screen();
    const QString &direction = m_settings.closeDirection;
    if (!screen || direction == u"inside"_s) {
        return {};
    }
    const RectF frame = w->frameGeometry();
    const Rect area = screen->geometry();
    const double cx = frame.x() + frame.width() / 2.0;
    const double cy = frame.y() + frame.height() / 2.0;
    hyprimate::SmokeRoute route{.edge = true};
    if (direction == u"top"_s) {
        route.direction = {.x = 0, .y = -1};
        route.reach = cy - area.y();
    } else if (direction == u"left"_s) {
        route.direction = {.x = -1, .y = 0};
        route.reach = cx - area.x();
    } else if (direction == u"right"_s) {
        route.direction = {.x = 1, .y = 0};
        route.reach = double(area.x() + area.width()) - cx;
    } else {
        route.direction = {.x = 0, .y = 1};
        route.reach = double(area.y() + area.height()) - cy;
    }
    return route.reach > 0 ? route : hyprimate::SmokeRoute{};
}

void SmokeEffect::watchWindow(EffectWindow *w)
{
    connect(w, &EffectWindow::windowStartUserMovedResized, this, &SmokeEffect::moveStarted, Qt::UniqueConnection);
}

void SmokeEffect::moveStarted(EffectWindow *w)
{
    // KWin only calls paint hooks on active effects, so the drag itself has to create the
    // animation that makes this effect active.
    if (!m_settings.movement || effects->activeFullScreenEffect() || !isRealWindow(w) || m_animations.contains(w)) {
        return;
    }
    createAnimation(w).moving = true;
    qCInfo(KWIN_SMOKE) << "move start" << w->caption();
    effects->addRepaintFull();
}

void SmokeEffect::windowAdded(EffectWindow *w)
{
    watchWindow(w);
    // A window that appears minimised or on another desktop is never painted, so its
    // animation would never advance; it simply shows up normally later.
    if (effects->activeFullScreenEffect() || !isRealWindow(w) || !w->isVisible()) {
        return;
    }
    const void *grab = w->data(WindowAddedGrabRole).value<void *>();
    if (grab && grab != this) {
        return;
    }
    w->setData(WindowAddedGrabRole, QVariant::fromValue(static_cast<void *>(this)));

    Animation &anim = createAnimation(w);
    const RectF frame = w->frameGeometry();
    anim.opening = true;
    anim.smoke.begin(hyprimate::Transition::Open, m_settings.openDuration / 1000.0, {.x = frame.width(), .y = frame.height()});
    qCInfo(KWIN_SMOKE) << "open start" << w->caption() << frame;
    effects->addRepaintFull();
}

void SmokeEffect::windowClosed(EffectWindow *w)
{
    if (effects->activeFullScreenEffect() || !isRealWindow(w) || !w->isVisible()) {
        return;
    }
    const void *grab = w->data(WindowClosedGrabRole).value<void *>();
    if (grab && grab != this) {
        return;
    }
    w->setData(WindowClosedGrabRole, QVariant::fromValue(static_cast<void *>(this)));

    // A window still opening or moving keeps its fluid; the close takes over from it.
    Animation *slot = &createAnimation(w);
    const RectF frame = w->frameGeometry();
    slot->closing = true;
    slot->deletedRef = EffectWindowDeletedRef(w);
    qCInfo(KWIN_SMOKE) << "close start" << w->caption() << frame;
    slot->smoke.begin(hyprimate::Transition::Close, m_settings.closeDuration / 1000.0, {.x = frame.width(), .y = frame.height()}, closeRoute(w));
    // Hyprimate's close eases in slowly; skip the nearly static first moments so the
    // window visibly starts breaking up on the first frame.
    slot->smoke.advance(0.15, {.x = frame.width(), .y = frame.height()}, slot->params);
    effects->addRepaintFull();
}

void SmokeEffect::windowDeleted(EffectWindow *w)
{
    const auto it = m_animations.find(w);
    if (it == m_animations.end()) {
        return;
    }
    if (effects->makeOpenGLContextCurrent()) {
        releaseAnimation(*it->second);
    }
    m_animations.erase(it);
}

void SmokeEffect::windowDataChanged(EffectWindow *w, int role)
{
    if (role != WindowAddedGrabRole && role != WindowClosedGrabRole) {
        return;
    }
    const void *grab = w->data(role).value<void *>();
    if (!grab || grab == this) {
        return;
    }
    // Another effect claimed this window; let it have it.
    windowDeleted(w);
}

void SmokeEffect::prePaintScreen(ScreenPrePaintData &data)
{
    // A window being dragged or resized gets a fluid of its own; prePaintWindow turns its
    // motion into flow.
    if (m_settings.movement && !effects->activeFullScreenEffect()) {
        for (EffectWindow *w : effects->stackingOrder()) {
            if (isInteractive(w) && isRealWindow(w) && !m_animations.contains(w)) {
                createAnimation(w).moving = true;
                qCInfo(KWIN_SMOKE) << "move start" << w->caption() << "strength" << m_params.strength;
            }
        }
    }
    if (!m_animations.empty()) {
        data.mask |= PAINT_SCREEN_WITH_TRANSFORMED_WINDOWS;
    }
    effects->prePaintScreen(data);
}

void SmokeEffect::prePaintWindow(RenderView *view, EffectWindow *w, WindowPrePaintData &data)
{
    const auto it = m_animations.find(w);
    if (it != m_animations.end()) {
        Animation &anim = *it->second;
        const double elapsed = anim.clock.tick(view).count() / 1000.0;
        anim.age += elapsed;
        const RectF frame = w->frameGeometry();
        if (!anim.closing) {
            // Movement drives the fluid by the change of the window centre and size, as
            // hyprimate does for every captured frame.
            const RectF &last = anim.lastGeometry;
            const hyprimate::Vec2 moved{.x = frame.center().x() - last.center().x(), .y = frame.center().y() - last.center().y()};
            const hyprimate::Vec2 resized{.x = frame.width() - last.width(), .y = frame.height() - last.height()};
            const bool changed = moved.x != 0 || moved.y != 0 || resized.x != 0 || resized.y != 0;
            if (changed) {
                anim.smoke.drive(moved, false, resized);
            }
            anim.idle = changed || isInteractive(w) || anim.smoke.opening() ? 0.0 : anim.idle + elapsed;
            anim.lastGeometry = frame;
        }
        anim.smoke.advance(std::min(elapsed, hyprimate::STALL_SECONDS), {.x = frame.width(), .y = frame.height()}, anim.params, w->isUserMove());
        // The smoke is see-through and reaches well beyond the window: keep KWin from
        // skipping whatever lies underneath.
        data.setTranslucent();
        data.setTransformed();
    }
    effects->prePaintWindow(view, w, data);
}

bool SmokeEffect::paintWindow(const RenderTarget &renderTarget, const RenderViewport &viewport, EffectWindow *w,
                              int mask, const Region &deviceRegion, WindowPaintData &data)
{
    const auto it = m_animations.find(w);
    if (it == m_animations.end() || !ensureGl()) {
        return effects->paintWindow(renderTarget, viewport, w, mask, deviceRegion, data);
    }
    Animation &anim = *it->second;
    if (!anim.closing && !anim.smoke.opening()) {
        // A moved window that has fully re-formed with no smoke left is drawn by KWin itself,
        // which keeps its outline and shadow (the snapshot only covers the frame).
        const RectF frame = w->frameGeometry();
        const hyprimate::SmokeFrame f = anim.smoke.frame({.x = frame.width(), .y = frame.height()});
        if (f.smoke <= 0.0 && f.mass <= 0.0 && f.fade <= 0.0) {
            return effects->paintWindow(renderTarget, viewport, w, mask, deviceRegion, data);
        }
    }
    if (renderSmoke(anim, w, viewport)) {
        if (anim.opening && !anim.closing && anim.smoke.opening() && m_settings.instantOpen) {
            // The real, usable window fades in over the forming smoke right away.
            // Let the smoke gather first, then fade the real window in from about a third of
            // the way through, fully there by about two thirds.
            const double duration = m_settings.openDuration / 1000.0;
            const double t = std::clamp((anim.age - 0.3 * duration) / (0.35 * duration), 0.0, 1.0);
            const double reveal = t * t * (3.0 - 2.0 * t);
            if (reveal > 0.0) {
                data.multiplyOpacity(reveal);
                return effects->paintWindow(renderTarget, viewport, w, mask, deviceRegion, data);
            }
        }
        return true;
    }
    // Something failed on the GL side; show the plain window rather than nothing.
    return effects->paintWindow(renderTarget, viewport, w, mask, deviceRegion, data);
}

bool SmokeEffect::renderSmoke(Animation &anim, EffectWindow *w, const RenderViewport &viewport)
{
    const double scale = viewport.scale();
    const RectF frame = w->frameGeometry();
    const QSize snapSize = devicePixels(frame.width(), frame.height(), scale);
    // Logical size as the simulation sees it: exactly the snapshot, like hyprimate's capture.
    const hyprimate::Vec2 size{.x = snapSize.width() / scale, .y = snapSize.height() / scale};

    hyprimate::Box bounds = anim.smoke.bounds(size);
    bounds.x -= 2.0;
    bounds.y -= 2.0;
    bounds.w += 4.0;
    bounds.h += 4.0;
    const QSize canvasSize = devicePixels(bounds.w, bounds.h, scale);

    if (!anim.snapshot || anim.snapshot->size() != snapSize) {
        anim.snapshotFbo.reset();
        anim.snapshot = allocateSampledTexture(snapSize);
        if (!anim.snapshot) {
            qCWarning(KWIN_SMOKE) << "snapshot texture allocation failed" << snapSize;
            return false;
        }
        anim.snapshotFbo = std::make_unique<GLFramebuffer>(anim.snapshot.get());
    }
    if (!anim.canvas || anim.canvas->size() != canvasSize) {
        anim.canvasFbo.reset();
        anim.canvas = allocateSampledTexture(canvasSize);
        if (!anim.canvas) {
            qCWarning(KWIN_SMOKE) << "canvas texture allocation failed" << canvasSize;
            return false;
        }
        anim.canvasFbo = std::make_unique<GLFramebuffer>(anim.canvas.get());
    }
    if (!anim.snapshotFbo->valid() || !anim.canvasFbo->valid()) {
        qCWarning(KWIN_SMOKE) << "framebuffer invalid: snapshot" << anim.snapshotFbo->valid() << snapSize
                              << "canvas" << anim.canvasFbo->valid() << canvasSize;
        return false;
    }

    {
        const GlStateGuard guard;

        // 1. The window as it looks right now (closing windows keep their last contents).
        {
            RenderTarget snapTarget(anim.snapshotFbo.get());
            RenderViewport snapViewport(frame, scale, snapTarget, QPoint());
            GLFramebuffer::pushFramebuffer(anim.snapshotFbo.get());
            glClearColor(0, 0, 0, 0);
            glClear(GL_COLOR_BUFFER_BIT);
            WindowPaintData snapData;
            snapData.setOpacity(1.0);
            const bool drawn = effects->drawWindow(snapTarget, snapViewport, w,
                                                   PAINT_WINDOW_TRANSFORMED | PAINT_WINDOW_TRANSLUCENT,
                                                   Region::infinite(), snapData);
            GLFramebuffer::popFramebuffer();
            if (!drawn) {
                qCWarning(KWIN_SMOKE) << "drawWindow into snapshot failed";
                return false;
            }
        }

        // Canvas pixels run top-down (row 0 = top of the fluid domain), matching hyprimate's
        // y-down window coordinates. KWin's snapshot is bottom-up, so its rows are addressed
        // with a negative height.
        const SSmokeTarget target{
            .origin = {},
            .source_pos = {.x = -bounds.x * scale, .y = -bounds.y * scale},
            .source_size = {.x = double(snapSize.width()), .y = double(snapSize.height())},
        };
        const SSmokeImages images{
            .window = anim.snapshot->texture(),
            .texture_origin = {.x = target.source_pos.x, .y = target.source_pos.y + snapSize.height()},
            .texture_size = {.x = double(snapSize.width()), .y = -double(snapSize.height())},
        };
        hyprimate::SmokeFrame smokeFrame = anim.smoke.frame(size);
        if (m_settings.walls && w->screen()) {
            // The screen rectangle around the window centre, which is where the fluid's
            // window-relative coordinates start.
            const Rect area = w->screen()->geometry();
            const double cx = frame.x() + frame.width() / 2.0;
            const double cy = frame.y() + frame.height() / 2.0;
            smokeFrame.walls = {area.x() - cx, area.y() - cy, area.x() + area.width() - cx, area.y() + area.height() - cy};
            smokeFrame.wall_on = 1.0;
        }

        glDisable(GL_BLEND);
        glDisable(GL_SCISSOR_TEST);
        // 2. Step the fluid (does nothing if this frame's time was already simulated, e.g.
        //    when the window spans two monitors).
        if (!m_material.simulate(anim.field, smokeFrame, target, images)) {
            qCWarning(KWIN_SMOKE) << "fluid simulation step failed (field allocation?)";
            return false;
        }
        // 3. Composite smoke and window material into the canvas.
        glBindFramebuffer(GL_FRAMEBUFFER, anim.canvasFbo->handle());
        glViewport(0, 0, canvasSize.width(), canvasSize.height());
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT);
        m_material.draw(anim.field, smokeFrame, target, images);

        static const QString dumpDir = qEnvironmentVariable("HYPRSMOKE_DUMP");
        if (!dumpDir.isEmpty() && (anim.frames == 60 || anim.frames == 150 || anim.frames == 250 || anim.frames == 350 || anim.frames == 450)) {
            const QString stem = QStringLiteral("%1/%2-%3-f%4-").arg(dumpDir, anim.closing ? u"close"_s : u"open"_s).arg(quintptr(w), 0, 16).arg(anim.frames, 3, 10, QLatin1Char('0'));
            dumpFramebuffer(anim.snapshotFbo->handle(), snapSize, stem + u"snapshot.png"_s);
            dumpFramebuffer(anim.canvasFbo->handle(), canvasSize, stem + u"canvas.png"_s);
            qCInfo(KWIN_SMOKE) << "dumped" << stem << "bounds" << bounds.x << bounds.y << bounds.w << bounds.h;
        }
    }

    // 4. Put the canvas on screen where the fluid domain lies.
    const RectF canvasRect(frame.x() + bounds.x, frame.y() + bounds.y, canvasSize.width() / scale, canvasSize.height() / scale);
    drawCanvas(anim, canvasRect, viewport);
    if (const GLenum error = glGetError(); error != GL_NO_ERROR) {
        qCWarning(KWIN_SMOKE) << "GL error after smoke frame:" << Qt::hex << error;
    }
    ++anim.frames;
    return true;
}

void SmokeEffect::drawCanvas(Animation &anim, const RectF &rect, const RenderViewport &viewport)
{
    const GlStateGuard guard;
    const double s = viewport.scale();
    const GLfloat l = rect.x() * s, t = rect.y() * s;
    const GLfloat r = (rect.x() + rect.width()) * s, b = (rect.y() + rect.height()) * s;
    // texcoord v = 0 is canvas row 0, which holds the top of the domain.
    const std::array<GLfloat, 24> vertices{
        l, t, 0, 0, r, t, 1, 0, r, b, 1, 1,
        l, t, 0, 0, r, b, 1, 1, l, b, 0, 1,
    };
    const QMatrix4x4 mvp = viewport.projectionMatrix();

    glUseProgram(m_blitProgram);
    glUniformMatrix4fv(m_blitMvp, 1, GL_FALSE, mvp.constData());
    glUniform1i(m_blitTexture, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, anim.canvas->texture());
    glBindVertexArray(m_blitVao);
    glBindBuffer(GL_ARRAY_BUFFER, m_blitVbo);
    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(vertices), vertices.data());
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); // the composite is premultiplied
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

void SmokeEffect::postPaintScreen()
{
    if (!m_animations.empty()) {
        bool contextReady = false;
        for (auto it = m_animations.begin(); it != m_animations.end();) {
            const auto &smoke = it->second->smoke;
            const Animation &a = *it->second;
            const bool held = !a.closing && isInteractive(it->first);
            // Safety nets for anything that would otherwise linger: a window that isn't being
            // painted can't advance, and settled smoke gets a few seconds at most.
            const bool stale = !a.closing && (!it->first->isVisible() || a.idle > 2.5);
            if (!stale && (held || (smoke.active() && !smoke.closed()))) {
                ++it;
                continue;
            }
            if (!contextReady) {
                contextReady = effects->makeOpenGLContextCurrent();
            }
            if (contextReady) {
                releaseAnimation(*it->second);
            }
            EffectWindow *w = it->first;
            qCInfo(KWIN_SMOKE) << (it->second->closing ? "close" : it->second->opening ? "open" : "move") << "finished after"
                               << it->second->frames << "smoke frames," << it->second->age << "s";
            // Take the animation out before destroying it: dropping a closing window's
            // deleted-ref can emit windowDeleted synchronously, which looks in the map.
            std::unique_ptr<Animation> finished = std::move(it->second);
            it = m_animations.erase(it);
            if (finished->opening && !finished->closing) {
                w->setData(WindowAddedGrabRole, QVariant());
            }
            finished.reset();
        }
        // The smoke reaches beyond the window; repaint everything while it is alive, and once
        // more after the last animation so no stale smoke is left behind.
        effects->addRepaintFull();
    }
    effects->postPaintScreen();
}

bool SmokeEffect::isActive() const
{
    return !m_animations.empty();
}

} // namespace KWin

#include "moc_smokeeffect.cpp"

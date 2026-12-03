#pragma once

#include <memory>
#include <unordered_map>

#include "effect/effect.h"
#include "effect/effectwindow.h"
#include "effect/timeline.h"
#include "opengl/glframebuffer.h"
#include "opengl/gltexture.h"

#include "window/smoke/Smoke.hpp"
#include "window/smoke/SmokeMaterial.hpp"

#include "smokesettings.h"

namespace KWin
{

// Plays hyprimate's smoke simulation when windows open and close.
//
// Each animating window gets its own fluid field. Every frame we render the window into a
// snapshot texture, step the fluid, composite smoke + window into a canvas covering the whole
// fluid domain, and draw that canvas in place of the window.
class SmokeEffect : public Effect
{
    Q_OBJECT

public:
    SmokeEffect();
    ~SmokeEffect() override;

    static bool supported();

    void prePaintScreen(ScreenPrePaintData &data) override;
    void postPaintScreen() override;
    void prePaintWindow(RenderView *view, EffectWindow *w, WindowPrePaintData &data) override;
    bool paintWindow(const RenderTarget &renderTarget, const RenderViewport &viewport, EffectWindow *w,
                     int mask, const Region &deviceRegion, WindowPaintData &data) override;
    bool isActive() const override;
    void reconfigure(ReconfigureFlags flags) override;
    int requestedEffectChainPosition() const override
    {
        return 50;
    }

private:
    struct Animation {
        hyprimate::Smoke smoke;
        hyprimate::SmokeParams params;
        CSmokeField field;
        AnimationClock clock;
        EffectWindowDeletedRef deletedRef;
        std::unique_ptr<GLTexture> snapshot;
        std::unique_ptr<GLFramebuffer> snapshotFbo;
        std::unique_ptr<GLTexture> canvas;
        std::unique_ptr<GLFramebuffer> canvasFbo;
        bool closing = false;
        bool opening = false;
        bool moving = false;
        double age = 0; // seconds since the animation started
        double idle = 0; // seconds without motion or an open/close phase
        RectF lastGeometry; // for turning window movement into fluid drive
        int frames = 0; // frames actually drawn as smoke, for diagnostics
    };

    void windowAdded(EffectWindow *w);
    void watchWindow(EffectWindow *w);
    void moveStarted(EffectWindow *w);
    void windowClosed(EffectWindow *w);
    void windowDeleted(EffectWindow *w);
    void windowDataChanged(EffectWindow *w, int role);

    bool ensureGl();
    void releaseGl();
    void releaseAnimation(Animation &anim);
    bool renderSmoke(Animation &anim, EffectWindow *w, const RenderViewport &viewport);
    void drawCanvas(Animation &anim, const RectF &logicalRect, const RenderViewport &viewport);

    static bool isRealWindow(EffectWindow *w);
    hyprimate::SmokeRoute closeRoute(EffectWindow *w) const;
    Animation &createAnimation(EffectWindow *w);
    static bool isInteractive(EffectWindow *w);

    HyprSmoke::Settings m_settings;
    hyprimate::SmokeParams m_params; // derived from m_settings

    std::unordered_map<EffectWindow *, std::unique_ptr<Animation>> m_animations;
    CSmokeMaterial m_material;
    std::array<GLuint, SSmokePrograms::ProgramCount> m_programs{};
    GLuint m_blitProgram = 0;
    GLuint m_blitVao = 0;
    GLuint m_blitVbo = 0;
    GLint m_blitMvp = -1;
    GLint m_blitTexture = -1;
    bool m_glReady = false;
    bool m_glFailed = false;
    std::uint64_t m_seed = 0x5eed5eedULL;
};

} // namespace KWin

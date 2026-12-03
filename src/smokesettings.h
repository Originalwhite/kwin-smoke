#pragma once
// Settings shared by the effect and its System Settings page. They live in kwinrc under
// [Effect-hyprsmoke]; names follow hyprimate's smoke options where one exists.

#include <KConfigGroup>
#include <KSharedConfig>
#include <QString>

namespace HyprSmoke
{

struct Settings {
    // Smoke colour: 0 = take the window's own colours. Otherwise ARGB; alpha is tint strength.
    uint color = 0;
    double density = 1.5; // optical thickness; hyprimate's default is 1, which reads thin
    double turbulence = 0.75;
    double trail = 0.65;
    double variation = 0.5;
    // Movement
    bool movement = true;
    double strength = 0.85; // how readily motion unravels the window
    double mass = 0.6; // size of the gathered smoke body (fraction of the window)
    double roundness = 0.35; // 0 keeps window proportions, 1 rounds it into a ball
    double reform = 0.48; // seconds to condense back after moving
    // Opening / closing
    int openDuration = 1400; // ms
    bool instantOpen = true; // show the real window right away, over the forming smoke
    int closeDuration = 1600; // ms
    int fadeOut = 1400; // ms the last closing smoke lingers (hyprimate: 600)
    QString closeDirection = QStringLiteral("bottom"); // inside, bottom, top, left, right
    bool walls = true; // screen edges stop the smoke (kwin port addition)
    // Quality
    int gridResolution = 480; // fluid cells along the longer side

    static KConfigGroup group(const KSharedConfigPtr &config)
    {
        return config->group(QStringLiteral("Effect-hyprsmoke"));
    }

    static Settings load(const KConfigGroup &g)
    {
        Settings s;
        bool ok = false;
        const uint color = g.readEntry("Color", QStringLiteral("0x00000000")).toUInt(&ok, 0);
        s.color = ok ? color : 0;
        s.density = g.readEntry("Density", s.density);
        s.turbulence = g.readEntry("Turbulence", s.turbulence);
        s.trail = g.readEntry("Trail", s.trail);
        s.variation = g.readEntry("Variation", s.variation);
        s.movement = g.readEntry("Movement", s.movement);
        s.strength = g.readEntry("Strength", s.strength);
        s.mass = g.readEntry("Mass", s.mass);
        s.roundness = g.readEntry("Roundness", s.roundness);
        s.reform = g.readEntry("Reform", s.reform);
        s.openDuration = g.readEntry("OpenDuration", s.openDuration);
        s.instantOpen = g.readEntry("InstantOpen", s.instantOpen);
        s.closeDuration = g.readEntry("CloseDuration", s.closeDuration);
        s.fadeOut = g.readEntry("FadeOut", s.fadeOut);
        s.closeDirection = g.readEntry("CloseDirection", s.closeDirection).toLower();
        s.walls = g.readEntry("Walls", s.walls);
        s.gridResolution = g.readEntry("GridResolution", s.gridResolution);
        return s;
    }

    void save(KConfigGroup &g) const
    {
        g.writeEntry("Color", QStringLiteral("0x%1").arg(color, 8, 16, QLatin1Char('0')));
        g.writeEntry("Density", density);
        g.writeEntry("Turbulence", turbulence);
        g.writeEntry("Trail", trail);
        g.writeEntry("Variation", variation);
        g.writeEntry("Movement", movement);
        g.writeEntry("Strength", strength);
        g.writeEntry("Mass", mass);
        g.writeEntry("Roundness", roundness);
        g.writeEntry("Reform", reform);
        g.writeEntry("OpenDuration", openDuration);
        g.writeEntry("InstantOpen", instantOpen);
        g.writeEntry("CloseDuration", closeDuration);
        g.writeEntry("FadeOut", fadeOut);
        g.writeEntry("CloseDirection", closeDirection);
        g.writeEntry("Walls", walls);
        g.writeEntry("GridResolution", gridResolution);
    }
};

} // namespace HyprSmoke

// System Settings page for the smoke effect (Desktop Effects -> Smoke -> configure).

#include <algorithm>

#include <KCModule>
#include <KColorButton>
#include <KPluginFactory>
#include <KSharedConfig>

#include <QCheckBox>
#include <QComboBox>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QSpinBox>
#include <QVBoxLayout>

#include "smokesettings.h"

class SmokeConfig : public KCModule
{
    Q_OBJECT

public:
    SmokeConfig(QObject *parent, const KPluginMetaData &data)
        : KCModule(parent, data)
    {
        auto *root = new QVBoxLayout(widget());

        // Appearance
        auto *look = new QGroupBox(QStringLiteral("Appearance"), widget());
        auto *lookForm = new QFormLayout(look);
        m_windowColors = new QCheckBox(QStringLiteral("Take colours from the window"), look);
        m_tint = new KColorButton(look);
        m_tint->setAlphaChannelEnabled(true);
        m_tint->setToolTip(QStringLiteral("Tint colour. Opacity sets how strongly it replaces the window's colours."));
        lookForm->addRow(QStringLiteral("Colour:"), m_windowColors);
        lookForm->addRow(QStringLiteral("Tint:"), m_tint);
        m_density = spin(lookForm, QStringLiteral("Density:"), 0.25, 3.0, 0.05,
                         QStringLiteral("Optical thickness. Higher is darker and more layered."));
        m_turbulence = spin(lookForm, QStringLiteral("Turbulence:"), 0.0, 1.0, 0.05,
                            QStringLiteral("Strength of folds and curling eddies."));
        m_trail = spin(lookForm, QStringLiteral("Trail:"), 0.0, 1.0, 0.05,
                       QStringLiteral("How much smoke is shed into the wake."));
        m_variation = spin(lookForm, QStringLiteral("Variation:"), 0.0, 1.0, 0.05,
                           QStringLiteral("Randomness between animations. Zero makes every animation alike."));
        m_grid = new QSpinBox(look);
        m_grid->setRange(128, 1024);
        m_grid->setSingleStep(32);
        m_grid->setSuffix(QStringLiteral(" cells"));
        m_grid->setToolTip(QStringLiteral("Fluid resolution along the longer side. Higher is sharper and costs more GPU time."));
        lookForm->addRow(QStringLiteral("Resolution:"), m_grid);
        root->addWidget(look);

        // Opening and closing
        auto *transitions = new QGroupBox(QStringLiteral("Opening and closing"), widget());
        auto *transForm = new QFormLayout(transitions);
        m_openDuration = msSpin(transForm, QStringLiteral("Open duration:"));
        m_instantOpen = new QCheckBox(QStringLiteral("Show the window right away while the smoke forms around it"), transitions);
        transForm->addRow(QStringLiteral("Opening:"), m_instantOpen);
        connect(m_instantOpen, &QCheckBox::toggled, this, &SmokeConfig::markChanged);
        m_closeDuration = msSpin(transForm, QStringLiteral("Close duration:"));
        m_fadeOut = msSpin(transForm, QStringLiteral("Fade-out time:"));
        m_fadeOut->setToolTip(QStringLiteral("How long the last smoke lingers and thins after a window closes."));
        m_closeDirection = new QComboBox(transitions);
        m_closeDirection->addItem(QStringLiteral("Swirl away in place"), QStringLiteral("inside"));
        m_closeDirection->addItem(QStringLiteral("Fall to the bottom edge"), QStringLiteral("bottom"));
        m_closeDirection->addItem(QStringLiteral("Rise to the top edge"), QStringLiteral("top"));
        m_closeDirection->addItem(QStringLiteral("Drift to the left edge"), QStringLiteral("left"));
        m_closeDirection->addItem(QStringLiteral("Drift to the right edge"), QStringLiteral("right"));
        transForm->addRow(QStringLiteral("Closing smoke:"), m_closeDirection);
        m_walls = new QCheckBox(QStringLiteral("Smoke spreads along screen edges instead of passing through"), transitions);
        transForm->addRow(QStringLiteral("Screen edges:"), m_walls);
        root->addWidget(transitions);

        // Movement
        auto *moving = new QGroupBox(QStringLiteral("Moving windows"), widget());
        auto *moveForm = new QFormLayout(moving);
        m_movement = new QCheckBox(QStringLiteral("Turn windows to smoke while dragging or resizing"), moving);
        moveForm->addRow(QString(), m_movement);
        m_strength = spin(moveForm, QStringLiteral("Strength:"), 0.0, 1.5, 0.05,
                          QStringLiteral("How readily motion unravels the window."));
        m_mass = spin(moveForm, QStringLiteral("Body size:"), 0.05, 1.0, 0.05,
                      QStringLiteral("Size of the gathered smoke body as a fraction of the window."));
        m_roundness = spin(moveForm, QStringLiteral("Roundness:"), 0.0, 1.0, 0.05,
                           QStringLiteral("0 keeps the window's proportions, 1 rounds the body into a ball."));
        m_reform = spin(moveForm, QStringLiteral("Reform time:"), 0.05, 3.0, 0.05,
                        QStringLiteral("Seconds for the smoke to condense back into the window."));
        root->addWidget(moving);
        root->addStretch();

        connect(m_windowColors, &QCheckBox::toggled, this, [this](bool on) {
            m_tint->setEnabled(!on);
            markChanged();
        });
        connect(m_tint, &KColorButton::changed, this, &SmokeConfig::markChanged);
        connect(m_grid, &QSpinBox::valueChanged, this, &SmokeConfig::markChanged);
        connect(m_closeDirection, &QComboBox::currentIndexChanged, this, &SmokeConfig::markChanged);
        connect(m_walls, &QCheckBox::toggled, this, &SmokeConfig::markChanged);
        connect(m_movement, &QCheckBox::toggled, this, &SmokeConfig::markChanged);
    }

    void load() override
    {
        show(HyprSmoke::Settings::load(HyprSmoke::Settings::group(config())));
        setNeedsSave(false);
    }

    void defaults() override
    {
        show(HyprSmoke::Settings{});
        setNeedsSave(true);
    }

    void save() override
    {
        HyprSmoke::Settings s;
        if (m_windowColors->isChecked()) {
            s.color = 0;
        } else {
            const QColor c = m_tint->color();
            // A tint with zero alpha would mean "window colours"; keep at least a trace.
            s.color = (uint(std::max(c.alpha(), 1)) << 24) | (uint(c.red()) << 16) | (uint(c.green()) << 8) | uint(c.blue());
        }
        s.density = m_density->value();
        s.turbulence = m_turbulence->value();
        s.trail = m_trail->value();
        s.variation = m_variation->value();
        s.gridResolution = m_grid->value();
        s.openDuration = m_openDuration->value();
        s.instantOpen = m_instantOpen->isChecked();
        s.closeDuration = m_closeDuration->value();
        s.fadeOut = m_fadeOut->value();
        s.closeDirection = m_closeDirection->currentData().toString();
        s.walls = m_walls->isChecked();
        s.movement = m_movement->isChecked();
        s.strength = m_strength->value();
        s.mass = m_mass->value();
        s.roundness = m_roundness->value();
        s.reform = m_reform->value();

        auto group = HyprSmoke::Settings::group(config());
        s.save(group);
        group.sync();
        setNeedsSave(false);

        // Ask the running KWin to pick the new values up immediately.
        auto message = QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"), QStringLiteral("/Effects"),
                                                      QStringLiteral("org.kde.kwin.Effects"), QStringLiteral("reconfigureEffect"));
        message << QStringLiteral("hyprsmoke");
        QDBusConnection::sessionBus().send(message);
    }

private:
    static KSharedConfigPtr config()
    {
        return KSharedConfig::openConfig(QStringLiteral("kwinrc"));
    }

    void markChanged()
    {
        setNeedsSave(true);
    }

    QDoubleSpinBox *spin(QFormLayout *form, const QString &label, double min, double max, double step, const QString &tip)
    {
        auto *box = new QDoubleSpinBox(form->parentWidget());
        box->setRange(min, max);
        box->setSingleStep(step);
        box->setDecimals(2);
        box->setToolTip(tip);
        form->addRow(label, box);
        connect(box, &QDoubleSpinBox::valueChanged, this, &SmokeConfig::markChanged);
        return box;
    }

    QSpinBox *msSpin(QFormLayout *form, const QString &label)
    {
        auto *box = new QSpinBox(form->parentWidget());
        box->setRange(200, 5000);
        box->setSingleStep(100);
        box->setSuffix(QStringLiteral(" ms"));
        form->addRow(label, box);
        connect(box, &QSpinBox::valueChanged, this, &SmokeConfig::markChanged);
        return box;
    }

    void show(const HyprSmoke::Settings &s)
    {
        const bool fromWindow = s.color == 0;
        m_windowColors->setChecked(fromWindow);
        m_tint->setEnabled(!fromWindow);
        m_tint->setColor(fromWindow ? QColor(0, 0, 0, 255) : QColor::fromRgba(s.color));
        m_density->setValue(s.density);
        m_turbulence->setValue(s.turbulence);
        m_trail->setValue(s.trail);
        m_variation->setValue(s.variation);
        m_grid->setValue(s.gridResolution);
        m_openDuration->setValue(s.openDuration);
        m_instantOpen->setChecked(s.instantOpen);
        m_closeDuration->setValue(s.closeDuration);
        m_fadeOut->setValue(s.fadeOut);
        const int direction = m_closeDirection->findData(s.closeDirection);
        m_closeDirection->setCurrentIndex(direction >= 0 ? direction : 1);
        m_walls->setChecked(s.walls);
        m_movement->setChecked(s.movement);
        m_strength->setValue(s.strength);
        m_mass->setValue(s.mass);
        m_roundness->setValue(s.roundness);
        m_reform->setValue(s.reform);
    }

    QCheckBox *m_windowColors = nullptr;
    KColorButton *m_tint = nullptr;
    QDoubleSpinBox *m_density = nullptr, *m_turbulence = nullptr, *m_trail = nullptr, *m_variation = nullptr;
    QSpinBox *m_grid = nullptr, *m_openDuration = nullptr, *m_closeDuration = nullptr, *m_fadeOut = nullptr;
    QComboBox *m_closeDirection = nullptr;
    QCheckBox *m_walls = nullptr, *m_movement = nullptr, *m_instantOpen = nullptr;
    QDoubleSpinBox *m_strength = nullptr, *m_mass = nullptr, *m_roundness = nullptr, *m_reform = nullptr;
};

K_PLUGIN_CLASS(SmokeConfig)

#include "smokeconfig.moc"

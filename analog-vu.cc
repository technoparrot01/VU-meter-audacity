#include <libaudcore/plugin.h>
#include <libaudcore/preferences.h>

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFormLayout>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QSettings>
#include <QTimer>
#include <QWidget>

#include <algorithm>
#include <array>
#include <cmath>

#include "spectrum.h"

namespace {

enum Mode { RMS, Peak, Spectrum };

struct Settings
{
    Mode mode;
    double threshold;
    double gain;

    static Settings load()
    {
        QSettings config("Audacious", "AnalogStereoVU");
        return {
            static_cast<Mode>(std::clamp(config.value("mode", Spectrum).toInt(), 0, 2)),
            std::clamp(config.value("threshold", -65).toDouble(), -90.0, -25.0),
            std::clamp(config.value("gain", 0).toDouble(), -20.0, 20.0)
        };
    }
};

constexpr int meter_width = 300;
constexpr int meter_height = 200;
constexpr double reference_db = -18;

double angle(double vu)
{
    return (-55 + 110 * (std::clamp(vu, -20.0, 3.0) + 20) / 23)
           * spectrum::pi / 180;
}

QPointF point(double a, double radius)
{
    return {150 + radius * std::sin(a), 170 - radius * std::cos(a)};
}

void draw_meter(QPainter & painter, double level, const QString & channel,
                bool spectral)
{
    const QColor ink("#332c23");
    const QColor red("#a52b20");

    painter.save();
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor("#36332e"));
    painter.drawRoundedRect(QRectF(2, 2, 296, 194), 4, 4);

    QLinearGradient background(0, 0, 0, 190);
    background.setColorAt(0, QColor("#f4e4bb"));
    background.setColorAt(1, QColor("#c9b184"));
    painter.setBrush(background);
    painter.drawRect(QRectF(8, 8, 284, 182));

    QFont font = painter.font();
    font.setPixelSize(11);
    font.setBold(false);
    painter.setFont(font);
    for (int i = -20; i <= 3; ++i)
    {
        const bool major = i == -20 || i == -15 || i == -10 || i == -7 ||
                           i == -5 || i == -3 || i == 0 || i == 3;
        painter.setPen(QPen(i >= 0 ? red : ink, major ? 1.8 : 0.8));
        painter.drawLine(point(angle(i), 138), point(angle(i), major ? 126 : 132));
        if (major)
        {
            const auto pos = point(angle(i), 113);
            const QString label = i > 0 ? QString("+%1").arg(i) : QString::number(i);
            painter.drawText(QRectF(pos.x() - 15, pos.y() - 8, 30, 16),
                             Qt::AlignCenter, label);
        }
    }

    QPainterPath arc;
    arc.moveTo(point(angle(0), 143));
    for (int i = 1; i <= 30; ++i)
        arc.lineTo(point(angle(i / 10.0), 143));
    painter.setPen(QPen(red, 3));
    painter.drawPath(arc);

    painter.setPen(ink);
    font.setPixelSize(24);
    font.setBold(true);
    painter.setFont(font);
    painter.drawText(QRectF(0, 83, 300, 34), Qt::AlignCenter, spectral ? "SPEC" : "VU");
    font.setPixelSize(11);
    font.setBold(false);
    painter.setFont(font);
    painter.drawText(QRectF(0, 118, 300, 20), Qt::AlignCenter, channel);

    const double vu = spectral ? -20 + 23 * std::clamp(level, 0.0, 1.0)
                               : 20 * std::log10(std::max(level, 1e-8)) - reference_db;
    painter.setPen(QPen(QColor("#29251f"), 2, Qt::SolidLine, Qt::RoundCap));
    painter.drawLine(point(angle(vu), 0), point(angle(vu), 144));
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor("#39342c"));
    painter.drawEllipse(QPointF(150, 170), 8, 8);
    painter.restore();
}

class Meter : public QWidget
{
public:
    Meter()
    {
        setMinimumSize(240, 85);
        m_clock.start();
        m_last_audio.start();
        m_timer.setTimerType(Qt::PreciseTimer);
        connect(&m_timer, &QTimer::timeout, this, &Meter::advance);
        m_timer.start(16);
    }

    QSize sizeHint() const override { return {600, 200}; }

    void feed(const float * pcm, int channels)
    {
        if (!pcm || channels < 1)
            return;

        m_last_audio.restart();
        const double gain = std::pow(10.0, m_settings.gain / 20);
        for (int c = 0; c < 2; ++c)
        {
            const int channel = std::min(c, channels - 1);
            double level = 0;
            if (m_settings.mode == Spectrum)
                level = spectrum::occupancy(pcm, channels, channel, m_settings.threshold);
            else
            {
                double sum = 0;
                double peak = 0;
                for (int i = 0; i < spectrum::N; ++i)
                {
                    const double sample = pcm[i * channels + channel];
                    sum += sample * sample;
                    peak = std::max(peak, std::abs(sample));
                }
                level = m_settings.mode == RMS ? std::sqrt(sum / spectrum::N) : peak;
            }
            m_target[c] = level * gain;
            if (m_settings.mode == Spectrum)
                m_target[c] = std::clamp(m_target[c], 0.0, 1.0);
        }
    }

    void reset() { m_target.fill(0); }

    void reload_settings()
    {
        m_settings = Settings::load();
        reset();
        m_needle.fill(0);
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), QColor("#191919"));
        painter.setRenderHint(QPainter::Antialiasing);
        const double scale = std::min(width() / (2.0 * meter_width),
                                      height() / double(meter_height));
        painter.translate((width() - 2 * meter_width * scale) / 2,
                          (height() - meter_height * scale) / 2);
        painter.scale(scale, scale);
        draw_meter(painter, m_needle[0], "LEFT", m_settings.mode == Spectrum);
        painter.translate(meter_width, 0);
        draw_meter(painter, m_needle[1], "RIGHT", m_settings.mode == Spectrum);
    }

private:
    void advance()
    {
        const double dt = std::clamp(m_clock.restart() / 1000.0, 0.001, 0.1);
        if (m_last_audio.elapsed() > 120)
            reset();

        for (int c = 0; c < 2; ++c)
        {
            const double tau = m_target[c] > m_needle[c] ? 0.085 : 0.23;
            m_needle[c] += (m_target[c] - m_needle[c]) * (1 - std::exp(-dt / tau));
        }
        update();
    }

    Settings m_settings = Settings::load();
    std::array<double, 2> m_target {};
    std::array<double, 2> m_needle {};
    QElapsedTimer m_clock;
    QElapsedTimer m_last_audio;
    QTimer m_timer;
};

QPointer<Meter> widget;

void save_setting(const char * key, const QVariant & value)
{
    QSettings config("Audacious", "AnalogStereoVU");
    config.setValue(key, value);
    config.sync();
    if (widget)
        widget->reload_settings();
}

void * create_preferences()
{
    const auto settings = Settings::load();
    auto * panel = new QWidget;
    auto * layout = new QFormLayout(panel);
    auto * mode = new QComboBox(panel);
    mode->addItems({"RMS (average energy)", "Peak (maximum amplitude)", "Spectrum occupancy"});
    mode->setCurrentIndex(settings.mode);

    auto * threshold = new QDoubleSpinBox(panel);
    threshold->setRange(-90, -25);
    threshold->setDecimals(0);
    threshold->setSuffix(" dBFS");
    threshold->setValue(settings.threshold);
    threshold->setEnabled(settings.mode == Spectrum);

    auto * gain = new QDoubleSpinBox(panel);
    gain->setRange(-20, 20);
    gain->setDecimals(1);
    gain->setSingleStep(0.5);
    gain->setSuffix(" dB");
    gain->setValue(settings.gain);

    layout->addRow("Measurement mode:", mode);
    layout->addRow("Spectrum threshold:", threshold);
    layout->addRow("Sensitivity:", gain);

    QObject::connect(mode, &QComboBox::currentIndexChanged, panel, [threshold](int value) {
        threshold->setEnabled(value == Spectrum);
        save_setting("mode", value);
    });
    QObject::connect(threshold, &QDoubleSpinBox::valueChanged, panel, [](double value) {
        save_setting("threshold", value);
    });
    QObject::connect(gain, &QDoubleSpinBox::valueChanged, panel, [](double value) {
        save_setting("gain", value);
    });
    return panel;
}

const PreferencesWidget widgets[] = {WidgetCustomQt(create_preferences)};
const PluginPreferences preferences = {{widgets}};

class AnalogVU : public VisPlugin
{
public:
    static constexpr PluginInfo info = {
        "Analog Stereo VU", nullptr, "Stereo analog RMS, peak and spectrum meter",
        &preferences, PluginQtOnly
    };

    constexpr AnalogVU() : VisPlugin(info, Visualizer::MultiPCM) {}

    void * get_qt_widget() override
    {
        if (!widget)
            widget = new Meter;
        return widget.data();
    }

    void render_multi_pcm(const float * pcm, int channels) override
    {
        if (widget)
            widget->feed(pcm, channels);
    }

    void clear() override
    {
        if (widget)
            widget->reset();
    }
};

} // namespace

__attribute__((visibility("default"))) AnalogVU aud_plugin_instance;

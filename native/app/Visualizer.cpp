#include "Visualizer.h"

#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

Visualizer::Visualizer(QQuickItem* parent) : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    timer_.setInterval(33);
    connect(&timer_, &QTimer::timeout, this, [this] {
        if (!isVisible() || !engine_) return;
        const bool was = live_;
        live_ = engine_->masterTelemetry(scope_, spectrum_);
        bool falling = false;
        for (size_t i = 0; i < 64; ++i)
        {
            const float now = live_ ? (float) spectrum_[i] / 255.0f : 0.0f;
            level_[i] = std::max(now, level_[i] * 0.80f - 0.002f);
            peak_[i] = std::max(level_[i], peak_[i] - 0.012f);
            falling = falling || peak_[i] > 0.0f;
        }
        if (live_ || was || falling) update();   // goes on after the sound stops until everything has come to rest
    });
    timer_.start();
    connect(this, &Visualizer::inkChanged, this, [this] { update(); });
}

void Visualizer::paint(QPainter* p)
{
    const double w = width(), h = height();
    p->setRenderHint(QPainter::Antialiasing);
    const double pitch = w / 64, bar = std::max(2.0, std::floor(pitch * 0.52)), dot = std::min(bar, 4.0), floor = h - 2;
    QLinearGradient fill(0, floor, 0, h * 0.08);   // stronger the higher it reaches
    QColor low = accent_, peak = ink_;
    low.setAlphaF(0.38f);
    fill.setColorAt(0, low);
    fill.setColorAt(0.75, accent_);
    p->setPen(Qt::NoPen);
    for (int i = 0; i < 64; ++i)
    {
        const double x = (i + 0.5) * pitch - bar / 2, bh = level_[(size_t) i] * (h - 8), ph = peak_[(size_t) i] * (h - 8);
        if (bh > dot) { p->setBrush(fill); p->drawRoundedRect(QRectF(x, floor - bh, bar, bh), bar / 2, bar / 2); }
        else { p->setBrush(rest_); p->drawRoundedRect(QRectF((i + 0.5) * pitch - dot / 2, floor - dot, dot, dot), dot / 2, dot / 2); }
        if (ph > dot + 3) { peak.setAlphaF(0.55f); p->setBrush(peak); p->drawRoundedRect(QRectF(x, floor - ph - 3.5, bar, 2), 1, 1); }
    }
    if (!live_ || std::all_of(scope_.begin(), scope_.end(), [](int v) { return v == 0; })) return;   // silent: only the dots
    p->setBrush(Qt::NoBrush);
    p->setPen(QPen(ink_, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    QPainterPath path;
    for (int i = 0; i < 128; ++i)
    {
        const double y = h / 2 - scope_[(size_t) i] / 127.0 * h * 0.42;
        const double x = i / 127.0 * w;
        if (i) path.lineTo(x, y); else path.moveTo(x, y);
    }
    p->drawPath(path);
}

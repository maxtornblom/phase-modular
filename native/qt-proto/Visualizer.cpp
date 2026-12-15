#include "Visualizer.h"

#include <QPainter>
#include <QPainterPath>

Visualizer::Visualizer(QQuickItem* parent) : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    timer_.setInterval(33);
    connect(&timer_, &QTimer::timeout, this, [this] {
        if (!isVisible() || !engine_) return;
        const bool was = live_;
        live_ = engine_->masterTelemetry(scope_, spectrum_);
        if (live_ || was) update();   // one more repaint after the sound stops so the display settles
    });
    timer_.start();
}

void Visualizer::paint(QPainter* p)
{
    const double w = width(), h = height();
    p->setRenderHint(QPainter::Antialiasing);
    if (live_)
    {
        const double bw = w / 64;
        for (int i = 0; i < 64; ++i)
        {
            const double bh = spectrum_[(size_t) i] / 255.0 * h * 0.95;
            p->fillRect(QRectF(i * bw + 1, h - bh, bw - 2, bh), QColor::fromHslF(std::fmod(28 + i * 2.6, 360.0) / 360.0, 0.85, 0.60, 0.55));
        }
    }
    p->setPen(QPen(ink_, 1.2));
    QPainterPath path;
    for (int i = 0; i < 128; ++i)
    {
        const double y = h / 2 - (live_ ? scope_[(size_t) i] / 127.0 : 0.0) * h * 0.45;
        const double x = i / 127.0 * w;
        if (i) path.lineTo(x, y); else path.moveTo(x, y);
    }
    p->drawPath(path);
}

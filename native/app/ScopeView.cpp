#include "ScopeView.h"

#include <QPainter>

#include <algorithm>
#include <cmath>

ScopeView::ScopeView(QQuickItem* parent) : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    timer_.setInterval(16);
    timer_.setTimerType(Qt::PreciseTimer);
    connect(&timer_, &QTimer::timeout, this, &ScopeView::tick);
    timer_.start();
    connect(this, &ScopeView::changed, this, [this] { fit(); update(); });
}

double ScopeView::loudest() const
{
    float most = 0;
    for (const auto& [lo, hi] : shown_) most = std::max({ most, -lo, hi });
    return most;
}

void ScopeView::geometryChange(const QRectF& now, const QRectF& before)
{
    QQuickPaintedItem::geometryChange(now, before);
    shown_.assign((size_t) std::max(2.0, now.width()), { 0.0f, 0.0f });   // a column for every unit
    fit();
    update();
}

void ScopeView::tick()
{
    if (!engine_ || !isVisible() || shown_.empty()) return;
    const size_t n = shown_.size();
    const quint64 head = running_ ? engine_->moduleScope(module_, standing_ ? 3 * n : n, fresh_) : 0;
    const quint64 come = head > seen_ && seen_ > 0 ? head - seen_ : 0;
    seen_ = head;
    still_ = come ? 0 : still_ + 1;
    if (standing_)
    {
        if (come && fresh_.size() >= 2 * n)
        {
            size_t from = fresh_.size() - n;   // the newest stretch that begins where the wave comes up through the middle
            for (size_t i = from; i > n / 2; --i)
                if (fresh_[i - 1].first + fresh_[i - 1].second < 0 && fresh_[i].first + fresh_[i].second >= 0) { from = i; break; }
            std::copy_n(fresh_.begin() + (std::ptrdiff_t) from, n, shown_.begin());
        }
        else if (still_ > 8)
            for (auto& [lo, hi] : shown_) lo = std::fabs(lo) < 0.002f ? 0 : lo * 0.7f, hi = std::fabs(hi) < 0.002f ? 0 : hi * 0.7f;
    }
    else
    {
        // the engine stands still (no sound device, a new rack): the rest goes by all the same
        const size_t rest = still_ > 8 ? 2 : 0, k = std::min(n, come ? std::min((size_t) come, fresh_.size()) : rest);
        if (k > 0)
        {
            std::move(shown_.begin() + (std::ptrdiff_t) k, shown_.end(), shown_.begin());
            for (size_t i = 0; i < k; ++i) shown_[n - k + i] = come ? fresh_[fresh_.size() - k + i] : std::pair<float, float> { 0.0f, 0.0f };
        }
    }
    const float most = (float) loudest();
    const bool silent = most < 0.002f;
    if (silent && asleep_) return;   // at rest: nothing to draw
    peak_ = silent ? 0 : std::max(most, peak_ * 0.995f);
    asleep_ = silent;
    ++drawn_;
    update();
}

/** The picture is as large as it is on the screen, whatever the rack is zoomed to (Qt adds the scale of the screen itself). */
void ScopeView::fit()
{
    const double k = std::clamp(zoom_, 0.1, 4.0);
    setTextureSize(QSize((int) std::ceil(width() * k), (int) std::ceil(height() * k)));
}

void ScopeView::paint(QPainter* p)
{
    const size_t n = shown_.size();
    if (n < 2) return;
    const double pixel = 1 / std::clamp(zoom_, 0.1, 4.0), middle = height() / 2, thin = std::max(0.75, 0.6 * pixel), half = middle - thin;
    const double gain = 0.94 / std::max(peak_, 0.12f);   // (a quiet module fills its display too, a very quiet one does not)
    const auto at = [&](double v) { return middle - std::clamp(v * gain, -1.0, 1.0) * half; };
    QPolygonF body((qsizetype) (2 * n));
    for (size_t i = 0; i < n; ++i)
    {
        float lo = shown_[i].first, hi = shown_[i].second;
        if (standing_ && i > 0) lo = std::min(lo, shown_[i - 1].second), hi = std::max(hi, shown_[i - 1].first);   // (a steep wave stays one line)
        const double x = (double) i * width() / (double) (n - 1);
        body[(qsizetype) i] = { x, at(hi) - thin };
        body[(qsizetype) (2 * n - 1 - i)] = { x, at(lo) + thin };
    }
    QColor c = color_;
    if (asleep_) c.setAlphaF(0.55f);
    p->setRenderHint(QPainter::Antialiasing);
    p->setPen(Qt::NoPen);
    p->setBrush(c);
    p->drawPolygon(body);
}

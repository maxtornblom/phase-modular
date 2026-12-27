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
    const size_t each = control_ ? (size_t) std::max(1, stretch_) : 1;
    // control: the columns of n groups and of the one not yet full, as far as the engine's ring safely holds them
    const size_t want = control_ ? std::min<size_t>(992, (n + 1) * each) : standing_ ? 3 * n : n;
    const quint64 head = running_ ? engine_->moduleScope(module_, want, fresh_) : 0;
    const quint64 come = head > seen_ && seen_ > 0 ? head - seen_ : 0;
    const quint64 before = seen_;
    seen_ = head;
    still_ = come ? 0 : still_ + 1;
    if (control_)
    {
        // Columns are grouped by their number since the start, so that a group stays the same group while it scrolls (no shimmer)
        const quint64 first = head - std::min<quint64>(head, fresh_.size()), full = head / each, whole = (first + each - 1) / each;
        const size_t rest = still_ > 8 ? 2 : 0;
        const size_t k = std::min(n, !come ? rest : full > whole ? (size_t) std::min<quint64>(full - before / each, full - whole) : 0);
        if (k == 0) return;   // no group is complete yet
        std::move(shown_.begin() + (std::ptrdiff_t) k, shown_.end(), shown_.begin());
        for (size_t i = 0; i < k; ++i)
        {
            std::pair<float, float> column { 0.0f, 0.0f };
            if (come)
            {
                const size_t from = (size_t) ((full - k + i) * each - first);
                column = fresh_[from];
                for (size_t j = from + 1; j < from + each; ++j)
                    column.first = std::min(column.first, fresh_[j].first), column.second = std::max(column.second, fresh_[j].second);
            }
            shown_[n - k + i] = column;
        }
    }
    else if (standing_)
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
    if (melody_) { if (silent) low_ = high_ = 0; else reach(); }
    ++drawn_;
    update();
}

/** The range of the picture: the notes in sight with a little room, an octave at least. It glides there, so nothing jumps when a note leaves. */
void ScopeView::reach()
{
    double lo = 1e9, hi = -1e9;
    for (const auto& [a, b] : shown_)
        if (b > 0) lo = std::min(lo, (double) (a > 0 ? a : b)), hi = std::max(hi, (double) b);
    if (hi < lo) return;
    const double middle = (lo + hi) / 2, half = std::max(6.0, (hi - lo) / 2 + 1);
    const double ease = high_ > low_ ? 0.15 : 1;
    low_ += (middle - half - low_) * ease, high_ += (middle + half - high_) * ease;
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
    if (melody_ && !asleep_ && high_ > low_) { paintMelody(p); return; }
    // a control signal is a line of about 2 px
    const double pixel = 1 / std::clamp(zoom_, 0.1, 4.0), middle = height() / 2;
    const double thin = control_ ? std::max(1.0, pixel) : std::max(0.75, 0.6 * pixel), half = middle - thin;
    // (a quiet module fills its display too, a very quiet one does not; a control signal less so: its depth shows as height)
    const double gain = 0.94 / std::max(peak_, control_ ? 0.5f : 0.12f);
    const bool fromZero = control_ && unipolar_;   // zero at the bottom, 1 at the top
    const auto at = [&](double v) {
        return fromZero ? height() - thin - std::clamp(v, 0.0, 1.0) * (height() - 2 * thin) : middle - std::clamp(v * gain, -1.0, 1.0) * half;
    };
    QPolygonF body((qsizetype) (2 * n));
    for (size_t i = 0; i < n; ++i)
    {
        float lo = shown_[i].first, hi = shown_[i].second;
        if ((standing_ || control_) && i > 0) lo = std::min(lo, shown_[i - 1].second), hi = std::max(hi, shown_[i - 1].first);   // (a steep wave or a jump stays one line)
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

/** The notes, each a bar at its height; one that slides to the next is one line with it. A column in which a note begins or ends (its low is 0) starts anew. */
void ScopeView::paintMelody(QPainter* p)
{
    const size_t n = shown_.size();
    const double pixel = 1 / std::clamp(zoom_, 0.1, 4.0), thin = std::max(1.5, pixel), step = width() / (double) n;
    const auto at = [&](float midi) { return height() - thin - std::clamp((midi - low_) / (high_ - low_), 0.0, 1.0) * (height() - 2 * thin); };
    p->setRenderHint(QPainter::Antialiasing);
    p->setPen(Qt::NoPen);
    p->setBrush(color_);
    QPolygonF top, bottom;
    const auto finish = [&] {
        if (top.isEmpty()) return;
        std::reverse(bottom.begin(), bottom.end());
        p->drawPolygon(top + bottom);
        top.clear(), bottom.clear();
    };
    for (size_t i = 0; i < n; ++i)
    {
        const auto [low, hi] = shown_[i];
        if (low <= 0) finish();
        if (hi <= 0) continue;
        const float lo = low > 0 ? low : hi;
        const double x = (double) i * step;
        for (const double edge : { x, x + step * 0.8 })
            top << QPointF(edge, at(hi) - thin), bottom << QPointF(edge, at(lo) + thin);
    }
    finish();
}

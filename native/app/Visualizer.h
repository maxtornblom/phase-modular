// The bottom bar's sound display in the two tones of the mark: 64 log-frequency bands as slim orange bars, each with a
// light peak that falls slowly, and the wave as a light line over them. A row of dots while nothing sounds.
#pragma once

#include "EngineController.h"

#include <QColor>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

class Visualizer : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(EngineController* engine READ engine WRITE setEngine NOTIFY engineChanged)
    Q_PROPERTY(QColor accent MEMBER accent_ NOTIFY inkChanged)
    Q_PROPERTY(QColor rest MEMBER rest_ NOTIFY inkChanged)
    Q_PROPERTY(QColor ink READ ink WRITE setInk NOTIFY inkChanged)

public:
    explicit Visualizer(QQuickItem* parent = nullptr);
    EngineController* engine() const { return engine_; }
    void setEngine(EngineController* e) { if (engine_ != e) { engine_ = e; emit engineChanged(); } }
    QColor ink() const { return ink_; }
    void setInk(const QColor& c) { if (ink_ != c) { ink_ = c; emit inkChanged(); update(); } }
    void paint(QPainter* p) override;

signals:
    void engineChanged();
    void inkChanged();

private:
    QPointer<EngineController> engine_;
    QColor ink_ { 240, 240, 240, 217 };
    QColor accent_ { 255, 90, 31 }, rest_ { 51, 52, 58 };   // the bars; the dots at rest
    QTimer timer_;
    std::array<int, 128> scope_ {};
    std::array<int, 64> spectrum_ {};
    std::array<float, 64> level_ {}, peak_ {};   // 0..1, falling
    bool live_ = false;
};

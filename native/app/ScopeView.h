// The sound of one module, live, in its display: what it played in the last second or two passes by from right to left (a tone that never
// stops stands still instead, wave by wave). A thin line while it is silent. Painted at the size it has on the screen: sharp at every zoom.
// A control signal (LFO, envelope) is drawn as a clear line, and may take more than one of the engine's columns for each of its own.
#pragma once

#include "EngineController.h"

#include <QColor>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

class ScopeView : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(EngineController* engine MEMBER engine_ NOTIFY changed)
    Q_PROPERTY(QString module MEMBER module_ NOTIFY changed)
    Q_PROPERTY(bool standing MEMBER standing_ NOTIFY changed)   // wave by wave
    Q_PROPERTY(bool running MEMBER running_ NOTIFY changed)
    Q_PROPERTY(bool control MEMBER control_ NOTIFY changed)     // a slow signal that moves something, not a sound
    Q_PROPERTY(bool unipolar MEMBER unipolar_ NOTIFY changed)   // (control) 0..1 with zero at the bottom
    Q_PROPERTY(bool melody MEMBER melody_ NOTIFY changed)       // (control) notes as MIDI numbers, 0 = none: a line for each, as high as it is
    Q_PROPERTY(int stretch MEMBER stretch_ NOTIFY changed)      // (control) engine columns in one of the picture's
    Q_PROPERTY(QColor color MEMBER color_ NOTIFY changed)
    Q_PROPERTY(double zoom MEMBER zoom_ NOTIFY changed)
    Q_PROPERTY(double loudest READ loudest)                     // of what is in sight, 0..1 (for the tests)
    Q_PROPERTY(int drawn READ drawn)

public:
    explicit ScopeView(QQuickItem* parent = nullptr);
    double loudest() const;
    int drawn() const { return drawn_; }
    void paint(QPainter* p) override;

signals:
    void changed();

protected:
    void geometryChange(const QRectF& now, const QRectF& before) override;

private:
    using Columns = std::vector<std::pair<float, float>>;
    void tick();
    void fit();
    void reach();
    void paintMelody(QPainter* p);

    QPointer<EngineController> engine_;
    QString module_;
    bool standing_ = false, running_ = true, asleep_ = true;
    bool control_ = false, unipolar_ = false, melody_ = false;
    int stretch_ = 1;
    QColor color_ { 255, 90, 31 };
    double zoom_ = 1;
    QTimer timer_;
    Columns shown_, fresh_;
    quint64 seen_ = 0;
    int still_ = 0, drawn_ = 0;   // ticks without anything new
    float peak_ = 0;
    double low_ = 0, high_ = 0;   // (melody) the pitches the picture reaches from and to
};

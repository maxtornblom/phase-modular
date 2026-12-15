// The bottom bar's level display, as in the web app: 64 log-frequency bands in warm colours under an oscilloscope line.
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
    QTimer timer_;
    std::array<int, 128> scope_ {};
    std::array<int, 64> spectrum_ {};
    bool live_ = false;
};

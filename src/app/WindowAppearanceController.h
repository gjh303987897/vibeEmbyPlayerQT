#pragma once

#include <QObject>
#include <QPointer>
#include <QRect>
#include <QString>
#include <QWindow>

class QQuickWindow;

class WindowAppearanceController final : public QObject {
    Q_OBJECT

public:
    explicit WindowAppearanceController(QObject* parent = nullptr);

    Q_INVOKABLE void attachWindow(QObject* window);
    Q_INVOKABLE void applyTheme(const QString& effectiveTheme);
    Q_INVOKABLE bool startSystemMove();
    Q_INVOKABLE bool startSystemResize(int edges);
    Q_INVOKABLE QRect availableGeometry(QWindow* window) const;

private:
    void apply();
    void scheduleApply();

    QPointer<QQuickWindow> m_window;
    QString m_effectiveTheme { QStringLiteral("dark") };
};

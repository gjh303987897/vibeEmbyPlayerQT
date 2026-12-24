#pragma once

#include <QObject>
#include <QPointer>
#include <QRect>
#include <QString>
#include <QWindow>
#include <memory>

class QQuickWindow;

class WindowAppearanceController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(int titleBarLeftInset READ titleBarLeftInset NOTIFY titleBarMetricsChanged)
    Q_PROPERTY(int unifiedTitleBarHeight READ unifiedTitleBarHeight NOTIFY titleBarMetricsChanged)

public:
    explicit WindowAppearanceController(QObject* parent = nullptr);

    Q_INVOKABLE void attachWindow(QObject* window);
    Q_INVOKABLE void applyTheme(const QString& effectiveTheme);
    Q_INVOKABLE bool startSystemMove();
    Q_INVOKABLE void moveWindowBy(QPoint offset);
    Q_INVOKABLE bool startSystemResize(int edges);
    Q_INVOKABLE void performTitleBarDoubleClick();
    Q_INVOKABLE QRect availableGeometry(QWindow* window) const;
    // Keeps `child` stacked directly above `parent` (macOS: NSWindow child
    // window, never hidden on app deactivation). No-op on other platforms,
    // where a transient parent already owns the stacking order.
    Q_INVOKABLE void attachChildWindow(QWindow* parent, QWindow* child);

    int titleBarLeftInset() const;
    int unifiedTitleBarHeight() const;

signals:
    void titleBarMetricsChanged();
    void macWindowTransitionFinished(int visibility);

private:
    void apply();
    void scheduleApply();
    void updateTitleBarMetrics(int leftInset, int titleBarHeight);

    QPointer<QQuickWindow> m_window;
#ifdef Q_OS_MACOS
    std::unique_ptr<QObject> m_macWindowObserver;
#endif
    QString m_effectiveTheme { QStringLiteral("dark") };
    int m_titleBarLeftInset { 0 };
    int m_unifiedTitleBarHeight { 0 };
};

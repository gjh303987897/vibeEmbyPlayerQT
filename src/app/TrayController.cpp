#include "app/TrayController.h"

#include <QAction>
#include <QApplication>
#include <QIcon>
#include <QMenu>
#include <QQuickWindow>
#include <QStyle>

#ifdef Q_OS_WIN
#include "viewmodels/AppViewModel.h"
#include <QGraphicsDropShadowEffect>
#include <QPainter>
#include <QStyleHints>

namespace {
QIcon powerIcon(bool dark)
{
    QIcon icon;
    for (const auto mode : {QIcon::Normal, QIcon::Active}) {
        const QColor color = mode == QIcon::Active
            ? (dark ? "#FF938B" : "#AC2624") : (dark ? "#C7C7CE" : "#54545C");
        QPixmap glyph(64, 64);
        glyph.fill(Qt::transparent);
        QPainter painter(&glyph);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.scale(4, 4);
        painter.setPen(QPen(color, 1.6, Qt::SolidLine, Qt::RoundCap));
        painter.drawArc(QRectF(2, 2.5, 12, 12), 125 * 16, 290 * 16);
        painter.drawLine(QPointF(8, 1.5), QPointF(8, 8));
        painter.end();
        icon.addPixmap(glyph, mode);
    }
    return icon;
}
}

void TrayController::attachWindowsMenu(AppViewModel& viewModel)
{
    m_menu->setWindowFlag(Qt::FramelessWindowHint);
    m_menu->setWindowFlag(Qt::NoDropShadowWindowHint);
    m_menu->setAttribute(Qt::WA_TranslucentBackground);
    m_menu->setMinimumWidth(172);
    auto* show = m_menu->addAction(m_trayIcon.icon(), QString{}, this, &TrayController::restoreWindow);
    m_menu->addSeparator();
    auto* quit = m_menu->addAction(QString{}, this, &TrayController::quitApplication);
    show->setIconVisibleInMenu(true);
    quit->setIconVisibleInMenu(true);

    const auto translate = [show, quit, &viewModel] {
        show->setText(viewModel.trText("tray.show"));
        quit->setText(viewModel.trText("tray.quit"));
    };
    const auto applyTheme = [this, quit, model = QPointer(&viewModel)] {
        if (!model) return;
        const bool dark = model->effectiveTheme() != "light";
        quit->setIcon(powerIcon(dark));
        m_menu->setStyleSheet(QStringLiteral(R"(
            QMenu {
                background: %1; color: %2; border: 1px solid %3;
                border-radius: 12px; margin: 6px; padding: 5px;
            }
            QMenu::item {
                padding: 8px 18px; min-height: 20px;
                border-radius: 7px; background: transparent;
            }
            QMenu::icon { padding-left: 20px; }
            QMenu::item:selected { background: %4; }
            QMenu::separator { height: 1px; margin: 4px 10px; background: %3; }
        )").arg(dark ? "#1C1C20" : "#FFFFFF", dark ? "#F5F5F7" : "#1D1D1F",
                dark ? "#38383F" : "#DCDCE1", dark ? "#303036" : "#EFEFF4"));
        // Qt's Windows 11 style installs a hard, offset shadow when polishing menus.
        m_menu->ensurePolished();
        auto* shadow = qobject_cast<QGraphicsDropShadowEffect*>(m_menu->graphicsEffect());
        if (!shadow) {
            shadow = new QGraphicsDropShadowEffect(m_menu);
            m_menu->setGraphicsEffect(shadow);
        }
        shadow->setOffset(0, 1);
        shadow->setBlurRadius(10);
        shadow->setColor(QColor(0, 0, 0, 55));
    };
    connect(&viewModel, &AppViewModel::translationsChanged, m_menu, translate);
    connect(&viewModel, &AppViewModel::effectiveThemeChanged, m_menu, applyTheme);
    connect(QApplication::styleHints(), &QStyleHints::colorSchemeChanged, m_menu, applyTheme);
    translate();
    applyTheme();
}
#endif

TrayController::TrayController(QObject* parent)
    : QObject(parent)
    , m_trayIcon(this)
{
    m_menu = new QMenu();
#ifdef Q_OS_MACOS
    QIcon icon(QStringLiteral(":/app/icons/vesper/menu-bar.svg"));
    if (!icon.pixmap(22, 22).isNull()) {
        icon.setIsMask(true);
        m_trayIcon.setIcon(icon);
    }
#else
#ifndef Q_OS_WIN
    m_menu->addAction(tr("Show %1").arg(QApplication::applicationDisplayName()), this, &TrayController::restoreWindow);
    m_menu->addAction(QStringLiteral("Quit"), this, &TrayController::quitApplication);
#endif
    connect(&m_trayIcon, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
            restoreWindow();
        }
    });

    m_trayIcon.setIcon(QApplication::style()->standardIcon(QStyle::SP_MediaPlay));
#endif
    m_trayIcon.setToolTip(QApplication::applicationDisplayName());
    m_trayIcon.setContextMenu(m_menu);
    updateTrayVisibility();
}

TrayController::~TrayController()
{
    delete m_menu;
}

bool TrayController::minimizeToTray() const
{
    return m_minimizeToTray;
}

bool TrayController::trayAvailable() const
{
    return QSystemTrayIcon::isSystemTrayAvailable();
}

void TrayController::setIcon(const QIcon& icon)
{
#ifdef Q_OS_MACOS
    if (m_trayIcon.icon().isMask()) return;
#endif
    if (!icon.isNull()) {
        m_trayIcon.setIcon(icon);
    }
}

void TrayController::setMinimizeToTray(bool value)
{
    if (m_minimizeToTray == value) {
        return;
    }
    m_minimizeToTray = value;
    updateTrayVisibility();
    emit minimizeToTrayChanged();
}

void TrayController::attachWindow(QObject* window)
{
    m_window = qobject_cast<QQuickWindow*>(window);
}

void TrayController::hideToTray()
{
    if (!m_minimizeToTray || !trayAvailable() || !m_window) {
        return;
    }
    m_window->hide();
    updateTrayVisibility();
}

void TrayController::restoreWindow()
{
    if (!m_window) {
        return;
    }

#if defined(Q_OS_MACOS) || defined(Q_OS_WIN)
    if (m_window->windowStates().testFlag(Qt::WindowMinimized)) {
        m_window->setWindowStates(m_window->windowStates() & ~Qt::WindowMinimized);
    }
#endif
    m_window->show();
    m_window->raise();
    m_window->requestActivate();
}

void TrayController::quitApplication()
{
    QApplication::quit();
}

void TrayController::updateTrayVisibility()
{
    if (m_minimizeToTray && trayAvailable()) {
        m_trayIcon.show();
    } else {
        m_trayIcon.hide();
    }
}

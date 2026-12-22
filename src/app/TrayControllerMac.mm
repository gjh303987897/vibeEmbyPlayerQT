#include "app/TrayController.h"

#include "app/MacMediaControls.h"
#include "player/MpvVideoItem.h"
#include "viewmodels/AppViewModel.h"

#include <QAction>
#include <QApplication>
#include <QFontMetrics>
#include <QMenu>
#include <QQuickWindow>

#import <MediaPlayer/MediaPlayer.h>

namespace {
bool canNavigate(const AppViewModel& model, const MpvVideoItem* player)
{
    const auto view = model.currentView();
    return (view == "services" || view == "local" || view == "link" || view == "settings")
        && !model.loading() && !model.editingServices() && !QApplication::modalWindow()
        && !model.webDavAudioPlaybackActive() && model.currentPlaybackUrl().isEmpty()
        && (!player || player->source().isEmpty());
}
}

void TrayController::attachMacMenu(AppViewModel& viewModel, MpvVideoItem* videoItem)
{
    const QPointer<MpvVideoItem> player(videoItem);
    const auto action = [this](const QString& symbol) {
        auto* item = m_menu->addAction(QIcon::fromTheme(symbol), QString{});
        item->setMenuRole(QAction::NoRole);
        item->setIconVisibleInMenu(true);
        return item;
    };
    auto* show = action("macwindow");
    auto* hide = action("eye.slash");
    connect(show, &QAction::triggered, this, &TrayController::restoreWindow);
    connect(hide, &QAction::triggered, this, &TrayController::hideToTray);

    auto* section = m_menu->addSeparator();
    const auto navigate = [this, player, &viewModel, action](const QString& symbol, auto open) {
        auto* item = action(symbol);
        connect(item, &QAction::triggered, &viewModel, [this, player, &viewModel, open] {
            restoreWindow();
            if (canNavigate(viewModel, player)) (viewModel.*open)();
        });
        return item;
    };
    auto* local = navigate("folder", &AppViewModel::openLocalMedia);
    auto* link = navigate("link", &AppViewModel::openLinkPlayback);

    auto* title = action("waveform");
    title->setEnabled(false);
    const auto control = [player, &viewModel, action](const QString& symbol, MacMediaCommand command) {
        auto* item = action(symbol);
        connect(item, &QAction::triggered, &viewModel, [player, &viewModel, command] {
            if (player && MPNowPlayingInfoCenter.defaultCenter.nowPlayingInfo.count) {
                handleMacMediaCommand(*player, viewModel, command);
            }
        });
        return item;
    };
    auto* play = control("play.fill", MacMediaCommand::Play);
    auto* pause = control("pause.fill", MacMediaCommand::Pause);
    auto* previous = control("backward.end.fill", MacMediaCommand::Previous);
    auto* next = control("forward.end.fill", MacMediaCommand::Next);
    auto* backward = control("gobackward.15", MacMediaCommand::SkipBackward);
    auto* forward = control("goforward.15", MacMediaCommand::SkipForward);
    m_menu->addSeparator();
    auto* settings = navigate("gearshape", &AppViewModel::openSettings);
    auto* quit = action("power");
    connect(quit, &QAction::triggered, this, &TrayController::quitApplication);

    const auto refresh = [=, this, &viewModel] {
        const bool active = m_window && m_window->isVisible() && m_window->isActive()
            && !m_window->windowStates().testFlag(Qt::WindowMinimized);
        show->setVisible(!active);
        hide->setVisible(active);
        show->setText(viewModel.trText("tray.show"));
        hide->setText(viewModel.trText("tray.hide"));
        quit->setText(viewModel.trText("tray.quit"));

        auto* info = MPNowPlayingInfoCenter.defaultCenter.nowPlayingInfo;
        auto* commands = MPRemoteCommandCenter.sharedCommandCenter;
        const bool playing = player && !player->source().isEmpty() && info.count;
        const bool navigation = !playing && canNavigate(viewModel, player);
        section->setVisible(playing || navigation);
        local->setVisible(navigation);
        link->setVisible(navigation);
        settings->setVisible(navigation);
        local->setText(viewModel.trText("local.title"));
        link->setText(viewModel.trText("link.title"));
        settings->setText(viewModel.trText("nav.settings") + QStringLiteral("…"));

        title->setVisible(playing);
        const auto name = playing && !viewModel.privacyMode()
            ? QString::fromNSString(info[MPMediaItemPropertyTitle]) : QString{};
        title->setText(name.isEmpty() ? viewModel.trText("app.title")
            : m_menu->fontMetrics().elidedText(name, Qt::ElideRight, 250).replace("&", "&&"));
        play->setVisible(playing && player->paused());
        pause->setVisible(playing && !player->paused());
        play->setText(viewModel.trText("action.play"));
        pause->setText(viewModel.trText("action.pause"));
        const bool queue = playing && (commands.previousTrackCommand.enabled || commands.nextTrackCommand.enabled);
        previous->setVisible(queue);
        next->setVisible(queue);
        previous->setEnabled(commands.previousTrackCommand.enabled);
        next->setEnabled(commands.nextTrackCommand.enabled);
        previous->setText(viewModel.trText("action.previous"));
        next->setText(viewModel.trText("action.next"));
        backward->setVisible(playing && commands.skipBackwardCommand.enabled);
        forward->setVisible(playing && commands.skipForwardCommand.enabled);
        backward->setText(viewModel.trText("tray.backward"));
        forward->setText(viewModel.trText("tray.forward"));
    };
    connect(m_menu, &QMenu::aboutToShow, &viewModel, refresh);
    connect(&viewModel, &AppViewModel::translationsChanged, m_menu, refresh);
    connect(&viewModel, &AppViewModel::privacyModeChanged, m_menu, refresh);
    refresh();
}

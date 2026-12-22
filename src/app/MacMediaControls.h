#pragma once

class AppViewModel;
class MpvVideoItem;

enum class MacMediaCommand { Play, Pause, Toggle, Seek, Previous, Next, SkipBackward, SkipForward };

void handleMacMediaCommand(MpvVideoItem& player, AppViewModel& viewModel, MacMediaCommand command, double position = 0);
void attachMacMediaControls(MpvVideoItem& player, AppViewModel& viewModel);

// license:GPLv3+
#pragma once

#include "KikiRuntime.h"

#include <filesystem>
#include <string>

namespace Kiki {

KikiRuntime& Runtime();
bool PauseWithVPX();
bool FastFlippersRequested();
int ProjectionBrightnessPercent();
bool SecondScreenPreviewEnabled();
int SecondScreenXPercent();
int SecondScreenYPercent();
int SecondScreenSizeIndex();
void SetProjectionControlsAvailable(bool available);
void SetSecondScreenControlsAvailable(bool available);
void SetFastFlippersControlsAvailable(bool available);
bool StartGame(std::string* error, std::string* activeProfile);
void StopGame();

/* The folder this plugin was loaded from; its assets and runtime libraries
 * live beside it. */
std::filesystem::path PluginDirectory();

/* Adds kikicontroller.vbs to the running table script, once per game. Called
 * when the table creates its Kiki.Controller, so the loader the table runs is
 * always the one built into this plugin. */
void ContributeScript();

/* The controller identity other VPX plugins see (DOF, PUP) derives from what
 * the table states; the script object reports its settings here. */
void SetControllerGameName(const std::string& gameName);
void SetControllerProfileId(const std::string& profileId);

/* Cabinet feedback (DOF, PUP) as B2S plugin events: type letter, number, value. */
void BroadcastFeedbackEvent(char type, int number, int value);

} // namespace Kiki

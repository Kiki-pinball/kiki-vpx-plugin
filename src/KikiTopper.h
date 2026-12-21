// license:GPLv3+
#pragma once
#include <array>

struct MsgPluginAPI;
struct VPXPluginAPI;
struct MsgSettingDef;

namespace Kiki {

/* Kiki's renderer for VPX's Topper window. The table's [Plugin.Kiki]
 * settings select one content source; without any the plugin offers VPX no
 * topper renderer at all:
 *  - TopperVideo: a looping video of the machine's topper.
 *  - TopperLayout: the topper's artwork with its live LED states drawn on.
 *  - TopperImage: the topper's artwork with the runtime's second display
 *    composited into the rectangle of the topper's own screen. */
void TopperLoad(const MsgPluginAPI* msgApi, VPXPluginAPI* vpxApi, unsigned int endpointId);
void TopperUnload();

/* A non-empty higher-precedence setting wins even when its file later fails
 * to load: falling through would hide a misconfigured table behind a
 * lower-priority source, so a failed source renders nothing and logs once. */
enum class TopperSource { None, Image, Layout, Video };
TopperSource ResolveTopperSource(const char* video, const char* layout, const char* image);
/* Register the topper settings; called wherever the plugin registers its own. */
void TopperRegisterSettings();
std::array<MsgSettingDef*, 5> TopperSettings();
/* The game stopped: forget the frame texture and the loaded image. */
void TopperOnGameEnd();

/* Presentation only: -1 follows contacts, 0 selects the base photo, 1..16
 * select a layout state. Reset at game end; never changes machine outputs. */
int TopperPreviewState();
void SetTopperPreviewState(int state);

} // namespace Kiki

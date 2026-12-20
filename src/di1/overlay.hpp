// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <d3d9.h>
#include <string>
#include <vector>

namespace crabe::di1 {
void toggleOverlay();
bool overlayInput(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
void setOverlayMods(std::vector<std::string> mods);
void setConsoleAvailable();
std::string takeConsoleCommand();
void finishConsoleCommand(std::string result);
void drawOverlay(IDirect3DDevice9* device, unsigned width, unsigned height, int cap);
void invalidateOverlay(IDirect3DDevice9* device);
bool releaseOverlay(IDirect3DDevice9* device);
}

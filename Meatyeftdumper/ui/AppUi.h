#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <Windows.h>

void SetUiOwnerWindow(HWND window);
void ApplyTheme();
void LoadFonts();
void RenderLoadingScreen();
void RenderMainUi();

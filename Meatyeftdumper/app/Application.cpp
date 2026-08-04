#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "Application.h"

#include "AppState.h"
#include "../data/DumpJson.h"
#include "../data/Settings.h"
#include "../dumper/DumpService.h"
#include "../ui/AppUi.h"

#include <d3d9.h>
#include <cstring>
#include <filesystem>
#include <string>
#include <tchar.h>

#include "imgui.h"
#include "imgui_impl_dx9.h"
#include "imgui_impl_win32.h"

#pragma comment(lib, "d3d9.lib")

namespace fs = std::filesystem;

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(
    HWND window,
    UINT message,
    WPARAM wordParameter,
    LPARAM longParameter);

namespace
{
    LPDIRECT3D9 g_direct3D = nullptr;
    LPDIRECT3DDEVICE9 g_device = nullptr;
    D3DPRESENT_PARAMETERS g_presentParameters{};
    HWND g_window = nullptr;

    bool CreateDevice(HWND window)
    {
        g_direct3D = Direct3DCreate9(D3D_SDK_VERSION);
        if (!g_direct3D)
            return false;

        ZeroMemory(&g_presentParameters, sizeof(g_presentParameters));
        g_presentParameters.Windowed = TRUE;
        g_presentParameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
        g_presentParameters.BackBufferFormat = D3DFMT_UNKNOWN;
        g_presentParameters.EnableAutoDepthStencil = TRUE;
        g_presentParameters.AutoDepthStencilFormat = D3DFMT_D16;
        g_presentParameters.PresentationInterval = D3DPRESENT_INTERVAL_ONE;

        return g_direct3D->CreateDevice(
            D3DADAPTER_DEFAULT,
            D3DDEVTYPE_HAL,
            window,
            D3DCREATE_HARDWARE_VERTEXPROCESSING,
            &g_presentParameters,
            &g_device) >= 0;
    }

    void CleanupDevice()
    {
        if (g_device)
        {
            g_device->Release();
            g_device = nullptr;
        }

        if (g_direct3D)
        {
            g_direct3D->Release();
            g_direct3D = nullptr;
        }
    }

    void ResetDevice()
    {
        ImGui_ImplDX9_InvalidateDeviceObjects();
        const HRESULT result = g_device->Reset(&g_presentParameters);
        if (result == D3DERR_INVALIDCALL)
            IM_ASSERT(0);
        ImGui_ImplDX9_CreateDeviceObjects();
    }

    LRESULT WINAPI WindowProcedure(
        HWND window,
        UINT message,
        WPARAM wordParameter,
        LPARAM longParameter)
    {
        if (ImGui_ImplWin32_WndProcHandler(window, message, wordParameter, longParameter))
            return true;

        switch (message)
        {
        case WM_SIZE:
            if (g_device && wordParameter != SIZE_MINIMIZED)
            {
                g_presentParameters.BackBufferWidth = LOWORD(longParameter);
                g_presentParameters.BackBufferHeight = HIWORD(longParameter);
                ResetDevice();
            }
            return 0;

        case WM_SYSCOMMAND:
            if ((wordParameter & 0xfff0) == SC_KEYMENU)
                return 0;
            break;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        }

        return DefWindowProc(window, message, wordParameter, longParameter);
    }

    void RenderFrame()
    {
        ImGui_ImplDX9_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        if (g_app.loadingComplete)
            RenderMainUi();
        else
            RenderLoadingScreen();

        ImGui::EndFrame();
        g_device->SetRenderState(D3DRS_ZENABLE, FALSE);
        g_device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        g_device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
        g_device->Clear(
            0,
            nullptr,
            D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER,
            D3DCOLOR_RGBA(6, 7, 9, 255),
            1.0f,
            0);

        if (g_device->BeginScene() >= 0)
        {
            ImGui::Render();
            ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
            g_device->EndScene();
        }

        const HRESULT result = g_device->Present(nullptr, nullptr, nullptr, nullptr);
        if (result == D3DERR_DEVICELOST &&
            g_device->TestCooperativeLevel() == D3DERR_DEVICENOTRESET)
        {
            ResetDevice();
        }
    }
}

int RunApplication(HINSTANCE instance)
{
    const std::string defaultDumpFilename = BuildDefaultDumpFilename();
    strncpy_s(
        g_app.dumpFilename,
        sizeof(g_app.dumpFilename),
        defaultDumpFilename.c_str(),
        _TRUNCATE);

    LoadConfig();
    LoadProfile(g_app.config.activeProfilePath);
    g_app.loadingStartMs = GetTickCount64();

    WNDCLASSEX windowClass = {
        sizeof(WNDCLASSEX),
        CS_CLASSDC,
        WindowProcedure,
        0L,
        0L,
        instance,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        _T("MeatyDumper"),
        nullptr
    };
    RegisterClassEx(&windowClass);

    g_window = CreateWindow(
        windowClass.lpszClassName,
        _T("MeatyDumper 1.0v"),
        WS_OVERLAPPEDWINDOW,
        100,
        100,
        g_app.config.windowW,
        g_app.config.windowH,
        nullptr,
        nullptr,
        windowClass.hInstance,
        nullptr);

    if (!CreateDevice(g_window))
    {
        CleanupDevice();
        UnregisterClass(windowClass.lpszClassName, windowClass.hInstance);
        return 1;
    }

    ShowWindow(g_window, SW_SHOWDEFAULT);
    UpdateWindow(g_window);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& inputOutput = ImGui::GetIO();
    inputOutput.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    SetUiOwnerWindow(g_window);
    LoadFonts();
    ApplyTheme();
    ImGui_ImplWin32_Init(g_window);
    ImGui_ImplDX9_Init(g_device);

    if (!g_app.config.lastDumpPath.empty() && fs::exists(g_app.config.lastDumpPath))
        LoadDumpJson(g_app.config.lastDumpPath);

    bool done = false;
    while (!done)
    {
        MSG message;
        while (PeekMessage(&message, nullptr, 0U, 0U, PM_REMOVE))
        {
            TranslateMessage(&message);
            DispatchMessage(&message);
            if (message.message == WM_QUIT)
                done = true;
        }

        if (!done)
            RenderFrame();
    }

    RECT windowRectangle{};
    if (GetWindowRect(g_window, &windowRectangle))
    {
        g_app.config.windowW = windowRectangle.right - windowRectangle.left;
        g_app.config.windowH = windowRectangle.bottom - windowRectangle.top;
        SaveConfig();
    }

    ShutdownDumpWorker();
    ImGui_ImplDX9_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    CleanupDevice();
    DestroyWindow(g_window);
    UnregisterClass(windowClass.lpszClassName, windowClass.hInstance);
    return 0;
}

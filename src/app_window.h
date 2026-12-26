// Normales Anwendungsfenster mit D3D11 und ImGui.
#pragma once
#include <windows.h>
#include <d3d11.h>

class AppWindow {
public:
    bool create(const wchar_t* title, int width, int height);
    bool pump();                                  // false, sobald das Fenster geschlossen wurde
    void beginFrame();
    void endFrame(float r, float g, float b);
    void destroy();

private:
    static LRESULT CALLBACK wndProc(HWND, UINT, WPARAM, LPARAM);
    void createTarget();
    void releaseTarget();
    void limitFrameRate();

    HWND                    hwnd_      = nullptr;
    ID3D11Device*           device_    = nullptr;
    ID3D11DeviceContext*    context_   = nullptr;
    IDXGISwapChain*         swapChain_ = nullptr;
    ID3D11RenderTargetView* target_    = nullptr;
    UINT                    resizeW_   = 0;
    UINT                    resizeH_   = 0;
    bool                    imgui_     = false;
    HANDLE                  timer_     = nullptr;
    LONGLONG                nextFrame_ = 0;       // QPC-Zeitpunkt des nächsten Bildes
};

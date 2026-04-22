#include "UI.h"
#include <windows.h>
#include <objbase.h>

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR pCmdLine, int nCmdShow) {
    // Initialize COM for the Folder Picker dialog
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (FAILED(hr)) return 0;

    UI app;
    if (!app.Initialize(hInstance, nCmdShow)) {
        return 0;
    }

    int ret = app.RunMessageLoop();

    CoUninitialize();
    return ret;
}

#pragma once
#include <windows.h>
#include <commctrl.h>
#include <string>
#include <vector>
#include <map>
#include <memory>
#include <mutex>
#include "Common.h"
#include "Disk.h"
#include "Scanner.h"
#include "Recovery.h"

#define WM_USER_PROGRESS (WM_USER + 10)
#define WM_USER_PREVIEW_DONE (WM_USER + 11)
#define WM_USER_RECOVER_DONE (WM_USER + 12)

class UI {
public:
    UI();
    ~UI();

    bool Initialize(HINSTANCE hInstance, int nCmdShow);
    int RunMessageLoop();

private:
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

    void CreateControls(HWND hwnd);
    void RefreshDrives();
    void OnStartScan();
    void OnStopScan();
    void OnRecoverSelected();
    void OnPreviewSelected();
    void OnRepairPartition();
    
    // UI Callbacks
    void OnFileFound(const FoundFile& file);
    void OnProgress(uint64_t bytesScanned, uint64_t totalBytes);

    HINSTANCE m_hInstance;
    HWND m_hwndMain;
    HWND m_hwndComboDrives;
    HWND m_hwndBtnScan;
    HWND m_hwndBtnStop;
    HWND m_hwndBtnRecover;
    HWND m_hwndBtnPreview;
    HWND m_hwndBtnRepair;
    HWND m_hwndProgress;
    HWND m_hwndListFiles;
    HWND m_hwndStatus;
    
    HWND m_hwndLblScanned;
    HWND m_hwndLblRemaining;
    HWND m_hwndLblRecoverable;

    std::shared_ptr<DiskAccess> m_disk;
    std::unique_ptr<Scanner> m_scanner;
    std::unique_ptr<Recovery> m_recovery;

    std::vector<DriveInfo> m_drives;
    std::vector<FoundFile> m_foundFiles;
    
    // Maps Directory Record Number to {Parent Record Number, Name}
    std::map<uint32_t, std::pair<uint32_t, std::string>> m_directories;
    
    std::vector<FoundFile> m_pendingFiles;
    std::mutex m_pendingMutex;
};

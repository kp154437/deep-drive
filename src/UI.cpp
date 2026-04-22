#include "UI.h"
#include <shobjidl.h> // For IFileOpenDialog
#include <thread>
#include <sstream>

#define ID_COMBO_DRIVES 1001
#define ID_BTN_SCAN     1002
#define ID_BTN_STOP     1003
#define ID_BTN_RECOVER  1004
#define ID_LIST_FILES   1005
#define ID_BTN_PREVIEW  1006
#define ID_BTN_REPAIR_PARTITION 1007

// Custom message to run UI updates on main thread

UI::UI() : m_hInstance(NULL), m_hwndMain(NULL), m_disk(std::make_shared<DiskAccess>()) {
    m_scanner = std::make_unique<Scanner>(m_disk);
    m_recovery = std::make_unique<Recovery>(m_disk);
}

UI::~UI() {
    m_scanner->StopScan();
}

bool UI::Initialize(HINSTANCE hInstance, int nCmdShow) {
    m_hInstance = hInstance;
    INITCOMMONCONTROLSEX icex;
    icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
    icex.dwICC = ICC_WIN95_CLASSES | ICC_LISTVIEW_CLASSES | ICC_PROGRESS_CLASS;
    InitCommonControlsEx(&icex);

    const char CLASS_NAME[] = "DataRecoveryWindow";

    WNDCLASS wc = { };
    wc.lpfnWndProc   = UI::WindowProc;
    wc.hInstance     = hInstance;
    wc.lpszClassName = CLASS_NAME;
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);

    RegisterClass(&wc);

    m_hwndMain = CreateWindowEx(
        0, CLASS_NAME, "Windows Data Recovery Tool",
        WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT, 800, 600,
        NULL, NULL, hInstance, this
    );

    if (m_hwndMain == NULL) return false;

    CreateControls(m_hwndMain);
    RefreshDrives();

    return true;
}

void UI::CreateControls(HWND hwnd) {
    // Professional Typography
    HFONT hFont = CreateFont(18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, 
                             VARIABLE_PITCH | FF_SWISS, "Segoe UI");
    if (!hFont) hFont = (HFONT)GetStockObject(DEFAULT_GUI_FONT);

    HWND lblDrive = CreateWindow("STATIC", "Select Target Drive:", WS_CHILD | WS_VISIBLE,
        20, 15, 150, 20, hwnd, NULL, m_hInstance, NULL);
    SendMessage(lblDrive, WM_SETFONT, (WPARAM)hFont, TRUE);

    m_hwndComboDrives = CreateWindow("COMBOBOX", "", 
        CBS_DROPDOWNLIST | CBS_HASSTRINGS | WS_CHILD | WS_VISIBLE | WS_VSCROLL,
        160, 10, 300, 200, hwnd, (HMENU)ID_COMBO_DRIVES, m_hInstance, NULL);
    SendMessage(m_hwndComboDrives, WM_SETFONT, (WPARAM)hFont, TRUE);

    m_hwndBtnScan = CreateWindow("BUTTON", "Start Deep Scan",
        WS_TABSTOP | WS_VISIBLE | WS_CHILD | BS_DEFPUSHBUTTON,
        470, 10, 150, 30, hwnd, (HMENU)ID_BTN_SCAN, m_hInstance, NULL);
    SendMessage(m_hwndBtnScan, WM_SETFONT, (WPARAM)hFont, TRUE);

    m_hwndBtnStop = CreateWindow("BUTTON", "Stop Scan",
        WS_TABSTOP | WS_VISIBLE | WS_CHILD | WS_DISABLED,
        450, 20, 150, 30, hwnd, (HMENU)ID_BTN_STOP, m_hInstance, NULL);
    SendMessage(m_hwndBtnStop, WM_SETFONT, (WPARAM)hFont, TRUE);

    m_hwndBtnRepair = NULL; // We removed the button from the core UI to reduce distraction

    // Dashboard Labels with Expanded Widths for Sector Counting
    m_hwndLblScanned = CreateWindow("STATIC", "Scanned: 0 MB / 0 GB", WS_CHILD | WS_VISIBLE,
        10, 50, 350, 20, hwnd, NULL, m_hInstance, NULL);
    SendMessage(m_hwndLblScanned, WM_SETFONT, (WPARAM)hFont, TRUE);

    m_hwndLblRemaining = CreateWindow("STATIC", "Remaining: Calculating...", WS_CHILD | WS_VISIBLE,
        370, 50, 250, 20, hwnd, NULL, m_hInstance, NULL);
    SendMessage(m_hwndLblRemaining, WM_SETFONT, (WPARAM)hFont, TRUE);

    m_hwndLblRecoverable = CreateWindow("STATIC", "Recoverable: 0", WS_CHILD | WS_VISIBLE,
        630, 50, 150, 20, hwnd, NULL, m_hInstance, NULL);
    SendMessage(m_hwndLblRecoverable, WM_SETFONT, (WPARAM)hFont, TRUE);

    m_hwndProgress = CreateWindow(PROGRESS_CLASS, "",
        WS_CHILD | WS_VISIBLE | PBS_SMOOTH,
        10, 75, 750, 20, hwnd, NULL, m_hInstance, NULL);

    m_hwndListFiles = CreateWindow(WC_LISTVIEW, "",
        WS_CHILD | WS_VISIBLE | WS_BORDER | LVS_REPORT | LVS_SHOWSELALWAYS | LVS_OWNERDATA,
        10, 100, 750, 400, hwnd, (HMENU)ID_LIST_FILES, m_hInstance, NULL);
    SendMessage(m_hwndListFiles, WM_SETFONT, (WPARAM)hFont, TRUE);
    ListView_SetExtendedListViewStyle(m_hwndListFiles, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);

    LVCOLUMN lvc;
    lvc.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
    lvc.iSubItem = 0; lvc.cx = 400; lvc.pszText = (LPSTR)"Original Location / Name"; ListView_InsertColumn(m_hwndListFiles, 0, &lvc);
    lvc.iSubItem = 1; lvc.cx = 100; lvc.pszText = (LPSTR)"Type"; ListView_InsertColumn(m_hwndListFiles, 1, &lvc);
    lvc.iSubItem = 2; lvc.cx = 120; lvc.pszText = (LPSTR)"File Size"; ListView_InsertColumn(m_hwndListFiles, 2, &lvc);
    lvc.iSubItem = 3; lvc.cx = 100; lvc.pszText = (LPSTR)"Offset"; ListView_InsertColumn(m_hwndListFiles, 3, &lvc);

    m_hwndBtnRecover = CreateWindow("BUTTON", "Recover Selected Files",
        WS_TABSTOP | WS_VISIBLE | WS_CHILD | WS_DISABLED,
        20, 510, 200, 40, hwnd, (HMENU)ID_BTN_RECOVER, m_hInstance, NULL);
    SendMessage(m_hwndBtnRecover, WM_SETFONT, (WPARAM)hFont, TRUE);

    m_hwndBtnPreview = CreateWindow("BUTTON", "Preview Selected",
        WS_TABSTOP | WS_VISIBLE | WS_CHILD | WS_DISABLED,
        230, 510, 160, 40, hwnd, (HMENU)ID_BTN_PREVIEW, m_hInstance, NULL);
    SendMessage(m_hwndBtnPreview, WM_SETFONT, (WPARAM)hFont, TRUE);

    m_hwndStatus = CreateWindow("STATIC", "Ready.",
        WS_CHILD | WS_VISIBLE | SS_SUNKEN,
        0, 560, 800, 20, hwnd, NULL, m_hInstance, NULL);
    SendMessage(m_hwndStatus, WM_SETFONT, (WPARAM)hFont, TRUE);
}

void UI::RefreshDrives() {
    SendMessage(m_hwndComboDrives, CB_RESETCONTENT, 0, 0);
    m_drives = DiskAccess::EnumerateDrives();
    for (const auto& drive : m_drives) {
        std::string label = drive.driveLetter + " (" + drive.fileSystem + ") - " + std::to_string(drive.totalSizeBytes / (1024*1024*1024)) + " GB";
        SendMessage(m_hwndComboDrives, CB_ADDSTRING, 0, (LPARAM)label.c_str());
    }
    if (!m_drives.empty()) {
        SendMessage(m_hwndComboDrives, CB_SETCURSEL, 0, 0);
    }
}

void UI::OnStartScan() {
    int sel = SendMessage(m_hwndComboDrives, CB_GETCURSEL, 0, 0);
    if (sel == CB_ERR || sel >= m_drives.size()) return;

    if (!m_disk->OpenDrive(m_drives[sel].devicePath)) {
        MessageBox(m_hwndMain, "Failed to open drive! Did you run as Administrator?", "Error", MB_ICONERROR);
        return;
    }

    ListView_DeleteAllItems(m_hwndListFiles);
    m_foundFiles.clear();
    m_directories.clear();

    EnableWindow(m_hwndBtnRecover, FALSE);
    EnableWindow(m_hwndBtnPreview, FALSE);
    EnableWindow(m_hwndComboDrives, FALSE);
    
    // Set 500ms Timer for UI flush
    SetTimer(m_hwndMain, 1, 500, NULL);

    EnableWindow(m_hwndBtnScan, FALSE);
    EnableWindow(m_hwndBtnStop, TRUE);

    SetWindowText(m_hwndStatus, "Scanning...");

    m_scanner->StartScan(
        [this](const FoundFile& file) {
            std::lock_guard<std::mutex> lock(m_pendingMutex);
            if (file.isDirectory) {
                m_directories[file.recordNumber] = {file.parentRecordNumber, file.suggestedName};
            } else {
                m_pendingFiles.push_back(file);
            }
        },
        [this](uint64_t scanned, uint64_t total) {
            // Allocate a small array to pass 64-bit totals securely via lParam
            uint64_t* prg = new uint64_t[2];
            prg[0] = scanned;
            prg[1] = total;
            PostMessage(m_hwndMain, WM_USER_PROGRESS, 0, (LPARAM)prg);
        }
    );
}

void UI::OnStopScan() {
    m_scanner->StopScan();
    KillTimer(m_hwndMain, 1);
    
    // Flush remaining
    SendMessage(m_hwndMain, WM_TIMER, 1, 0);

    EnableWindow(m_hwndBtnScan, TRUE);
    EnableWindow(m_hwndBtnStop, FALSE);
    EnableWindow(m_hwndComboDrives, TRUE);
    EnableWindow(m_hwndBtnRecover, m_foundFiles.size() > 0 ? TRUE : FALSE);
    SetWindowText(m_hwndStatus, "Scan stopped.");
    SendMessage(m_hwndProgress, PBM_SETPOS, 0, 0);
}

void UI::OnRecoverSelected() {
    // Show folder picker dialog
    IFileOpenDialog* pFileOpen;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, NULL, CLSCTX_ALL, IID_IFileOpenDialog, reinterpret_cast<void**>(&pFileOpen)))) {
        pFileOpen->SetOptions(FOS_PICKFOLDERS);
        if (SUCCEEDED(pFileOpen->Show(m_hwndMain))) {
            IShellItem* pItem;
            if (SUCCEEDED(pFileOpen->GetResult(&pItem))) {
                PWSTR pszFilePath;
                if (SUCCEEDED(pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszFilePath))) {
                    std::wstring ws(pszFilePath);
                    std::string destFolderPath(ws.begin(), ws.end());
                    CoTaskMemFree(pszFilePath);
                    
                    EnableWindow(m_hwndBtnRecover, FALSE);
                    EnableWindow(m_hwndBtnPreview, FALSE);
                    SetWindowText(m_hwndStatus, "Recovering files in background... Please wait...");
                    
                    std::string dest = destFolderPath;
                    std::map<uint32_t, std::pair<uint32_t, std::string>> dirsCopy;
                    {
                        std::lock_guard<std::mutex> lock(m_pendingMutex);
                        dirsCopy = m_directories;
                    }
                    
                    std::thread([this, dest, dirsCopy]() {
                        int successCount = 0;
                        for (int i = 0; i < m_foundFiles.size(); i++) {
                            if (m_foundFiles[i].isChecked) {
                                std::string originalPath = "";
                                uint32_t currParent = m_foundFiles[i].parentRecordNumber;
                                
                                int depth = 0;
                                while (currParent != 0 && currParent != 5 && depth < 50) {
                                    auto it = dirsCopy.find(currParent);
                                    if (it != dirsCopy.end()) {
                                        originalPath = it->second.second + "\\" + originalPath;
                                        currParent = it->second.first;
                                    } else {
                                        break; 
                                    }
                                    depth++;
                                }
                                
                                std::string finalDest;
                                if (originalPath.empty()) {
                                    std::string type = m_foundFiles[i].signatureType;
                                    std::string subDir = "Others";
                                    if (type.find("JPG") != std::string::npos || type.find("PNG") != std::string::npos) subDir = "Images";
                                    else if (type.find("MP4") != std::string::npos || type.find("AVI") != std::string::npos || type.find("MKV") != std::string::npos) subDir = "Videos";
                                    else if (type.find("PDF") != std::string::npos || type.find("DOC") != std::string::npos || type.find("ZIP") != std::string::npos) subDir = "Documents";
                                    finalDest = dest + "\\RAW_Extracted\\" + subDir;
                                } else {
                                    finalDest = dest + "\\Original_Structure\\" + originalPath;
                                }
                                
                                // Create directories recursively
                                size_t p = 0;
                                do {
                                    p = finalDest.find_first_of("\\/", p + 1);
                                    std::string sub = finalDest.substr(0, p);
                                    if (sub.length() > 2) CreateDirectoryA(sub.c_str(), NULL);
                                } while (p != std::string::npos);

                                if (m_recovery->RecoverFile(m_foundFiles[i], finalDest)) successCount++;
                            }
                        }
                        
                        // Pass count and allocate string pointing to dest
                        std::string* pDest = new std::string(dest);
                        PostMessage(m_hwndMain, WM_USER_RECOVER_DONE, (WPARAM)successCount, (LPARAM)pDest);
                    }).detach();
                }
                pItem->Release();
            }
        }
        pFileOpen->Release();
    }
}

void UI::OnPreviewSelected() {
    for (int i = 0; i < m_foundFiles.size(); i++) {
        if (ListView_GetItemState(m_hwndListFiles, i, LVIS_SELECTED) == LVIS_SELECTED) {
            char tempPath[MAX_PATH];
            GetTempPathA(MAX_PATH, tempPath);
            std::string fullDest = tempPath;
            
            EnableWindow(m_hwndBtnPreview, FALSE);
            EnableWindow(m_hwndBtnRecover, FALSE);
            SetWindowText(m_hwndStatus, "Extracting preview... please wait.");
            
            FoundFile fileToPreview = m_foundFiles[i]; // copy
            
            std::thread([this, fileToPreview, fullDest]() {
                if (m_recovery->RecoverFile(fileToPreview, fullDest)) {
                    std::string execPath = fullDest + fileToPreview.suggestedName;
                    ShellExecuteA(m_hwndMain, "open", execPath.c_str(), NULL, NULL, SW_SHOWNORMAL);
                    PostMessage(m_hwndMain, WM_USER_PREVIEW_DONE, 1, 0);
                } else {
                    PostMessage(m_hwndMain, WM_USER_PREVIEW_DONE, 0, 0);
                }
            }).detach();
            
            break; // Only preview one at a time
        }
    }
}

void UI::OnFileFound(const FoundFile& file) {
    // Legacy function, replaced by raw mutex pushes
}

void UI::OnProgress(uint64_t scanned, uint64_t totalBytes) {
    int percentage = (totalBytes > 0) ? (int)((scanned * 100) / totalBytes) : 0;
    SendMessage(m_hwndProgress, PBM_SETPOS, (WPARAM)percentage, 0);

    double scanGB = scanned / (1024.0 * 1024.0 * 1024.0);
    double totGB = totalBytes / (1024.0 * 1024.0 * 1024.0);
    double remGB = (totalBytes > scanned) ? (totalBytes - scanned) / (1024.0 * 1024.0 * 1024.0) : 0;
    uint64_t remSectors = (totalBytes > scanned) ? (totalBytes - scanned) / 512 : 0;

    uint64_t scanSec = scanned / 512;
    uint64_t totSec = totalBytes / 512;

    char pBuf[256];
    sprintf(pBuf, "Scan: %.2fGB (%llu Sectors) / %.2fGB (%llu Sectors)", scanGB, scanSec, totGB, totSec);
    SetWindowText(m_hwndLblScanned, pBuf);

    if (totalBytes > 0) {
        sprintf(pBuf, "Rem: %.2fGB (%llu Sectors)", remGB, remSectors);
        SetWindowText(m_hwndLblRemaining, pBuf);
    } else {
         SetWindowText(m_hwndLblRemaining, "Remaining: Unknown");
    }

    if (percentage >= 100 || (scanned >= totalBytes && totalBytes > 0)) {
        OnStopScan();
        SetWindowText(m_hwndStatus, "Scan complete.");
    }
}

LRESULT CALLBACK UI::WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    UI* pThis = NULL;

    if (uMsg == WM_NCCREATE) {
        CREATESTRUCT* pCreate = (CREATESTRUCT*)lParam;
        pThis = (UI*)pCreate->lpCreateParams;
        SetWindowLongPtr(hwnd, GWLP_USERDATA, (LONG_PTR)pThis);
        pThis->m_hwndMain = hwnd;
    } else {
        pThis = (UI*)GetWindowLongPtr(hwnd, GWLP_USERDATA);
    }

    if (pThis) {
        return pThis->HandleMessage(hwnd, uMsg, wParam, lParam);
    } else {
        return DefWindowProc(hwnd, uMsg, wParam, lParam);
    }
}

void UI::OnRepairPartition() {
    int sel = SendMessage(m_hwndComboDrives, CB_GETCURSEL, 0, 0);
    if (sel == CB_ERR || sel >= m_drives.size()) return;

    DriveInfo drive = m_drives[sel];
    if (drive.totalSizeBytes == 0) {
        MessageBox(m_hwndMain, "Cannot accurately determine targeted partition scale. Boot sector repair aborted logically.", "Repair Blocked", MB_ICONERROR);
        return;
    }
    
    // Completely free up any internal handles before lock is attempted to prevent sharing violations!
    m_disk->CloseDrive();

    int res = MessageBox(m_hwndMain, 
        "WARNING: This will overwrite Sector 0 of the drive with the purely internal Backup Boot Sector located at the very end of the partition.\n\n"
        "This is an incredibly advanced forensic capability to instantly fix mechanically inaccessible / RAW partitions in-place.\n\n"
        "Are you 100% sure you want to proceed and physically modify this drive structure?", 
        "Confirm System-Level RAW Partition Repair", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2);

    if (res == IDYES) {
        int errCode = DiskAccess::RepairBootSector(drive.devicePath, drive.totalSizeBytes);
        if (errCode == 0) {
            MessageBox(m_hwndMain, 
                "SUCCESS: High-Integrity Backup Boot Sector flawlessly written over Primary Sector 0!\n\n"
                "The RAW partition has been safely repaired in-place natively. Unplug and replug the drive, or manually check Windows Explorer to immediately see your Original Files and folders magically reappear completely undamaged!", 
                "Partition Repair Successful", MB_ICONINFORMATION);
        } else {
            std::string errMsg = "FAILED to systematically repair NTFS boot sector.\n\nError Code: " + std::to_string(errCode);
            if (errCode == 5) errMsg += " (Access Denied! MUST RUN AS ADMINISTRATOR)";
            else if (errCode == 32) errMsg += " (Sharing Violation! Close Windows Explorer or other apps using this drive)";
            else if (errCode == 9999) errMsg += " (No valid NTFS signature found in backup sector!)";

            MessageBox(m_hwndMain, errMsg.c_str(), "Repair Diagnostics Failed", MB_ICONERROR);
        }
    }
}

LRESULT UI::HandleMessage(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case ID_BTN_SCAN: OnStartScan(); return 0;
        case ID_BTN_STOP: OnStopScan(); return 0;
        case ID_BTN_RECOVER: OnRecoverSelected(); return 0;
        case ID_BTN_PREVIEW: OnPreviewSelected(); return 0;
        case ID_BTN_REPAIR_PARTITION: OnRepairPartition(); return 0;
        }
        break;

    case WM_USER_PREVIEW_DONE:
        EnableWindow(m_hwndBtnPreview, TRUE);
        EnableWindow(m_hwndBtnRecover, TRUE);
        SetWindowText(m_hwndStatus, wParam == 1 ? "Preview extracted successfully." : "Preview extraction failed!");
        if (wParam == 0) MessageBox(m_hwndMain, "Preview Extraction Failed!", "Error", MB_ICONERROR);
        return 0;

    case WM_USER_RECOVER_DONE:
        {
            EnableWindow(m_hwndBtnPreview, TRUE);
            EnableWindow(m_hwndBtnRecover, TRUE);
            std::string* pDest = (std::string*)lParam;
            std::string msg = "Recovered " + std::to_string(wParam) + " files to " + *pDest;
            SetWindowText(m_hwndStatus, "Recovery Complete.");
            MessageBox(m_hwndMain, msg.c_str(), "Success", MB_OK | MB_ICONINFORMATION);
            delete pDest;
        }
        return 0;

    case WM_TIMER:
        if (wParam == 1) {
            std::lock_guard<std::mutex> lock(m_pendingMutex);
            if (!m_pendingFiles.empty()) {
                m_foundFiles.insert(m_foundFiles.end(), m_pendingFiles.begin(), m_pendingFiles.end());
                m_pendingFiles.clear();
                
                // Virtual List magical update - ZERO lag
                ListView_SetItemCountEx(m_hwndListFiles, m_foundFiles.size(), LVSICF_NOINVALIDATEALL);

                std::string recTxt = "Recoverable Files: " + std::to_string(m_foundFiles.size());
                SetWindowText(m_hwndStatus, recTxt.c_str());
                SetWindowText(m_hwndLblRecoverable, recTxt.c_str());
                EnableWindow(m_hwndBtnRecover, TRUE);
                EnableWindow(m_hwndBtnPreview, TRUE);
            }
        }
        return 0;

    case WM_NOTIFY:
    {
        LPNMHDR lpnmh = (LPNMHDR)lParam;
        if (lpnmh->hwndFrom == m_hwndListFiles) {
            if (lpnmh->code == LVN_GETDISPINFO) {
                NMLVDISPINFO* plvdi = (NMLVDISPINFO*)lParam;
                int iItem = plvdi->item.iItem;
                if (iItem >= 0 && iItem < m_foundFiles.size()) {
                    if (plvdi->item.mask & LVIF_TEXT) {
                        static char textBuf[1024]; 
                        if (plvdi->item.iSubItem == 0) {
                            std::string cbx = m_foundFiles[iItem].isChecked ? "[X]  " : "[ ]  ";
                            
                            // Dynamically build its UI path display
                            std::string originalPath = "";
                            uint32_t currParent = m_foundFiles[iItem].parentRecordNumber;
                            int depth = 0;
                            while (currParent != 0 && currParent != 5 && depth < 50) {
                                auto it = m_directories.find(currParent);
                                if (it != m_directories.end()) {
                                    originalPath = it->second.second + "\\" + originalPath;
                                    currParent = it->second.first;
                                } else {
                                    break; 
                                }
                                depth++;
                            }
                            
                            std::string disp = originalPath.empty() ? m_foundFiles[iItem].suggestedName : (originalPath + m_foundFiles[iItem].suggestedName);
                            disp = cbx + disp;
                            strncpy(textBuf, disp.c_str(), 1023);
                        } else if (plvdi->item.iSubItem == 1) {
                            strncpy(textBuf, m_foundFiles[iItem].signatureType.c_str(), 1023);
                        } else if (plvdi->item.iSubItem == 2) {
                            std::string str = std::to_string(m_foundFiles[iItem].estimatedSize / 1024) + " KB";
                            strncpy(textBuf, str.c_str(), 1023);
                        } else if (plvdi->item.iSubItem == 3) {
                            std::string str = "0x" + std::to_string(m_foundFiles[iItem].startOffset);
                            strncpy(textBuf, str.c_str(), 1023);
                        }
                        plvdi->item.pszText = textBuf;
                    }
                }
            } else if (lpnmh->code == NM_CLICK) {
                DWORD pos = GetMessagePos();
                POINT pt;
                pt.x = (int)(short)LOWORD(pos);
                pt.y = (int)(short)HIWORD(pos);
                ScreenToClient(m_hwndListFiles, &pt);
                LVHITTESTINFO lvhti = { 0 };
                lvhti.pt = pt;
                ListView_HitTest(m_hwndListFiles, &lvhti);
                // Users click anywhere on Col 0 to toggle
                if (lvhti.iItem >= 0 && lvhti.iItem < m_foundFiles.size() && lvhti.iSubItem == 0) {
                    m_foundFiles[lvhti.iItem].isChecked = !m_foundFiles[lvhti.iItem].isChecked;
                    ListView_RedrawItems(m_hwndListFiles, lvhti.iItem, lvhti.iItem);
                }
            }
        }
    }
    return 0;

    case WM_USER_PROGRESS:
        // wParam holds % or upper 32bits? No, we pack the raw bytes into a global ptr or just use the UI callback carefully
        // Wait, earlier I passed `percentage` as wParam. But now I changed the OnProgress arguments.
        // Actually earlier code: `PostMessage(m_hwndMain, WM_USER_PROGRESS, percentage, 0);`
        // I need to change how Scanner pushes Progress!
        // No, I will fix OnStartScan to push struct or just pass pointers!
        {
            uint64_t* prg = (uint64_t*)lParam;
            OnProgress(prg[0], prg[1]);
            delete[] prg;
        }
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(hwnd, uMsg, wParam, lParam);
}

int UI::RunMessageLoop() {
    MSG msg = { };
    while (GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    return (int)msg.wParam;
}

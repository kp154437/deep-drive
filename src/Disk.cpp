#include "Disk.h"
#include <iostream>

DiskAccess::DiskAccess() : m_hDrive(INVALID_HANDLE_VALUE), m_driveSize(0), m_sectorSize(512) {
}

DiskAccess::~DiskAccess() {
    CloseDrive();
}

std::vector<DriveInfo> DiskAccess::EnumerateDrives() {
    std::vector<DriveInfo> drives;
    DWORD logicalDrives = GetLogicalDrives();

    for (int i = 0; i < 26; ++i) {
        if ((logicalDrives >> i) & 1) {
            char driveName[] = { (char)('A' + i), ':', '\\', '\0' };
            char devicePath[] = { '\\', '\\', '.', '\\', (char)('A' + i), ':', '\0' };
            
            char volumeName[MAX_PATH] = {0};
            char fileSystem[MAX_PATH] = {0};
            DWORD serialNumber = 0;
            DWORD maxComponentLen = 0;
            DWORD fileSystemFlags = 0;

            DriveInfo info;
            info.driveLetter = driveName;
            info.devicePath = devicePath;

            if (GetVolumeInformationA(driveName, volumeName, MAX_PATH, &serialNumber, &maxComponentLen, &fileSystemFlags, fileSystem, MAX_PATH)) {
                info.fileSystem = fileSystem;
            } else {
                info.fileSystem = "RAW"; // Could not read FS, might be corrupted
            }

            ULARGE_INTEGER freeBytesAvailable, totalNumberOfBytes, totalNumberOfFreeBytes;
            if (GetDiskFreeSpaceExA(driveName, &freeBytesAvailable, &totalNumberOfBytes, &totalNumberOfFreeBytes)) {
                info.totalSizeBytes = totalNumberOfBytes.QuadPart;
            } else {
                info.totalSizeBytes = 0;
            }

            // Fallback for RAW unmounted partitions where GetDiskFreeSpaceExA inherently fails
            if (info.totalSizeBytes == 0) {
                HANDLE hVol = CreateFileA(devicePath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
                if (hVol != INVALID_HANDLE_VALUE) {
                    GET_LENGTH_INFORMATION lengthInfo;
                    DWORD bytesReturned = 0;
                    if (DeviceIoControl(hVol, IOCTL_DISK_GET_LENGTH_INFO, NULL, 0, &lengthInfo, sizeof(lengthInfo), &bytesReturned, NULL)) {
                        info.totalSizeBytes = lengthInfo.Length.QuadPart;
                    }
                    CloseHandle(hVol);
                }
            }

            drives.push_back(info);
        }
    }

    // Also enumerate Physical Drives (0 to 10) for completely raw/unmounted USBs
    for (int i = 0; i < 10; ++i) {
        std::string devicePath = "\\\\.\\PhysicalDrive" + std::to_string(i);
        HANDLE hDrive = CreateFileA(devicePath.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (hDrive != INVALID_HANDLE_VALUE) {
            DriveInfo info;
            info.driveLetter = "PhysicalDrive" + std::to_string(i);
            info.devicePath = devicePath;
            info.fileSystem = "Physical/RAW";
            info.totalSizeBytes = 0;

            GET_LENGTH_INFORMATION lengthInfo;
            DWORD bytesReturned = 0;
            if (DeviceIoControl(hDrive, IOCTL_DISK_GET_LENGTH_INFO, NULL, 0, &lengthInfo, sizeof(lengthInfo), &bytesReturned, NULL)) {
                info.totalSizeBytes = lengthInfo.Length.QuadPart;
            }
            CloseHandle(hDrive);
            drives.push_back(info);
        }
    }
    return drives;
}

bool DiskAccess::OpenDrive(const std::string& devicePath) {
    CloseDrive();
    m_hDrive = CreateFileA(devicePath.c_str(), 
                           GENERIC_READ, 
                           FILE_SHARE_READ | FILE_SHARE_WRITE, 
                           NULL, 
                           OPEN_EXISTING, 
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_RANDOM_ACCESS | FILE_FLAG_NO_BUFFERING, 
                           NULL);
    if (m_hDrive == INVALID_HANDLE_VALUE) {
        return false;
    }

    // Try to get partition geometry for true size
    GET_LENGTH_INFORMATION lengthInfo;
    DWORD bytesReturned = 0;
    if (DeviceIoControl(m_hDrive, IOCTL_DISK_GET_LENGTH_INFO, NULL, 0, &lengthInfo, sizeof(lengthInfo), &bytesReturned, NULL)) {
        m_driveSize = lengthInfo.Length.QuadPart;
    } else {
        LARGE_INTEGER liSize;
        if (GetFileSizeEx(m_hDrive, &liSize)) {
            m_driveSize = liSize.QuadPart;
        } else {
            m_driveSize = 0;
        }
    }
    
    // Hardcode sector size for now, usually 512 or 4096. No buffering requires aligned access.
    m_sectorSize = 512;

    return true;
}

void DiskAccess::CloseDrive() {
    if (m_hDrive != INVALID_HANDLE_VALUE) {
        CloseHandle(m_hDrive);
        m_hDrive = INVALID_HANDLE_VALUE;
    }
}

bool DiskAccess::ReadSectors(uint64_t byteOffset, void* buffer, uint32_t bytesToRead, uint32_t& bytesReadOut) {
    if (m_hDrive == INVALID_HANDLE_VALUE) return false;

    // Must be sector aligned for NO_BUFFERING
    if (byteOffset % m_sectorSize != 0 || bytesToRead % m_sectorSize != 0) {
        return false; 
    }

    LARGE_INTEGER li;
    li.QuadPart = byteOffset;
    if (!SetFilePointerEx(m_hDrive, li, NULL, FILE_BEGIN)) {
        return false;
    }

    DWORD br = 0;
    if (ReadFile(m_hDrive, buffer, bytesToRead, &br, NULL)) {
        bytesReadOut = br;
        return true;
    }
    return false;
}

int DiskAccess::RepairBootSector(const std::string& devicePath, uint64_t totalSizeBytes) {
    if (totalSizeBytes < 512) return -1;

    HANDLE hVol = CreateFileA(devicePath.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING, NULL);
    if (hVol == INVALID_HANDLE_VALUE) return GetLastError();

    DWORD bytesReturned = 0;
    if (!DeviceIoControl(hVol, FSCTL_LOCK_VOLUME, NULL, 0, NULL, 0, &bytesReturned, NULL)) {
        int err = GetLastError();
        CloseHandle(hVol);
        return err;
    }

    // NTFS Backup Boot Sector lives in the extremely last sector of the actual logical partition
    uint8_t buffer[512] = {0};
    LARGE_INTEGER li;
    li.QuadPart = totalSizeBytes - 512;
    if (!SetFilePointerEx(hVol, li, NULL, FILE_BEGIN)) {
        int err = GetLastError();
        DeviceIoControl(hVol, FSCTL_UNLOCK_VOLUME, NULL, 0, NULL, 0, &bytesReturned, NULL);
        CloseHandle(hVol);
        return err;
    }

    DWORD bytesRead = 0;
    if (!ReadFile(hVol, buffer, 512, &bytesRead, NULL) || bytesRead != 512) {
        int err = GetLastError();
        DeviceIoControl(hVol, FSCTL_UNLOCK_VOLUME, NULL, 0, NULL, 0, &bytesReturned, NULL);
        CloseHandle(hVol);
        return err;
    }

    // Guarantee we don't randomly overwrite the drive without strong forensic confidence
    if (memcmp(buffer + 3, "NTFS    ", 8) != 0) {
        DeviceIoControl(hVol, FSCTL_UNLOCK_VOLUME, NULL, 0, NULL, 0, &bytesReturned, NULL);
        CloseHandle(hVol);
        return 9999; 
    }

    // Apply the backup VBR directly to Sector 0! (Irreversible)
    li.QuadPart = 0;
    if (!SetFilePointerEx(hVol, li, NULL, FILE_BEGIN)) {
        int err = GetLastError();
        DeviceIoControl(hVol, FSCTL_UNLOCK_VOLUME, NULL, 0, NULL, 0, &bytesReturned, NULL);
        CloseHandle(hVol);
        return err;
    }

    DWORD bytesWritten = 0;
    bool success = WriteFile(hVol, buffer, 512, &bytesWritten, NULL) && (bytesWritten == 512);
    int finalErr = success ? 0 : GetLastError();

    // Force windows to dynamically re-evaluate the repaired partition instantly!
    DeviceIoControl(hVol, FSCTL_DISMOUNT_VOLUME, NULL, 0, NULL, 0, &bytesReturned, NULL);
    DeviceIoControl(hVol, FSCTL_UNLOCK_VOLUME, NULL, 0, NULL, 0, &bytesReturned, NULL);
    CloseHandle(hVol);

    return finalErr;
}

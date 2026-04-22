#pragma once
#include "Common.h"
#include <windows.h>

class DiskAccess {
public:
    DiskAccess();
    ~DiskAccess();

    static std::vector<DriveInfo> EnumerateDrives();

    bool OpenDrive(const std::string& devicePath);
    void CloseDrive();

    // Sector-aligned read. Read chunks
    bool ReadSectors(uint64_t byteOffset, void* buffer, uint32_t bytesToRead, uint32_t& bytesRead);

    static int RepairBootSector(const std::string& devicePath, uint64_t totalSizeBytes);

    uint64_t GetDriveSize() const { return m_driveSize; }

private:
    HANDLE m_hDrive;
    uint64_t m_driveSize;
    uint32_t m_sectorSize;
};

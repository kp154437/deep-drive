#pragma once
#include "Common.h"
#include "Disk.h"
#include <string>
#include <memory>

class Recovery {
public:
    Recovery(std::shared_ptr<DiskAccess> disk);
    
    // Recovers a single file by copying from raw sectors to destination path
    bool RecoverFile(const FoundFile& file, const std::string& destinationDirectory);

private:
    std::shared_ptr<DiskAccess> m_disk;
};

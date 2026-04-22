#pragma once
#include <string>
#include <vector>
#include <cstdint>

struct DriveInfo {
    std::string devicePath; // e.g., "\\.\C:"
    std::string driveLetter; // e.g., "C:\"
    std::string fileSystem; // e.g., "NTFS" or "RAW"
    uint64_t totalSizeBytes;
};

struct DataRun {
    uint64_t absoluteOffset; // Exact byte offset on the parent drive
    uint64_t lengthBytes;    // Length of the fragment
};

struct FoundFile {
    std::string signatureType; // "JPG", "PNG", "MFT_FILE", etc.
    uint64_t startOffset;
    uint64_t estimatedSize;
    std::string suggestedName;

    bool isDirectory = false;
    uint32_t recordNumber = 0;
    uint32_t parentRecordNumber = 0;

    bool usesDataRuns = false;
    std::vector<DataRun> dataRuns; 
    bool isChecked = true;
};

#pragma once
#include "Common.h"
#include <cstdint>
#include <vector>

class NTFSParser {
public:
    // Takes a 1024-byte MFT Record buffer and attempts to parse it.
    // Returns true if a valid, undeleted file was parsed perfectly.
    // Populates 'outData' with its original name and internal DataRuns.
    static bool ParseMFTRecord(const uint8_t* recordBuf, uint64_t partitionOffsetBytes, uint32_t clusterSize, FoundFile& outData);
    
private:
    static bool ParseDataRuns(const uint8_t* runlist, uint32_t runlistLength, uint64_t partitionOffset, uint32_t clusterSize, std::vector<DataRun>& outRuns);
};

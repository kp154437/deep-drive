#include "NTFSParser.h"
#include <cstring>
#include <iostream>
#include <cctype>
#include <algorithm>
#include <string>

bool NTFSParser::ParseMFTRecord(const uint8_t* recordBuf, uint64_t partitionOffsetBytes, uint32_t clusterSize, FoundFile& outData) {
    if (memcmp(recordBuf, "FILE", 4) != 0) {
        return false;
    }

    uint16_t inUseFlag = *(uint16_t*)(recordBuf + 0x16);
    if ((inUseFlag & 0x01) == 0 && (inUseFlag & 0x02) == 0) {
        // Technically deleted, but we want it anyway.
    }
    
    outData.isDirectory = ((inUseFlag & 0x02) != 0);
    outData.recordNumber = *(uint32_t*)(recordBuf + 0x2C);

    uint16_t attrOffset = *(uint16_t*)(recordBuf + 0x14);
    uint32_t pos = attrOffset;

    bool hasName = false;
    bool hasData = false;

    while (pos + 8 <= 1024) {
        uint32_t attrType = *(uint32_t*)(recordBuf + pos);
        if (attrType == 0xFFFFFFFF || attrType == 0) {
            break; // End of attributes
        }

        uint32_t attrLen = *(uint32_t*)(recordBuf + pos + 4);
        if (attrLen == 0 || pos + attrLen > 1024) break;

        uint8_t nonResident = recordBuf[pos + 8];

        if (attrType == 0x30) { // $FILE_NAME
            if (!nonResident) {
                uint16_t valOffset = *(uint16_t*)(recordBuf + pos + 0x14);
                uint32_t valLen    = *(uint32_t*)(recordBuf + pos + 0x10);
                
                if (pos + valOffset + valLen <= 1024 && valLen >= 66) {
                    uint8_t nameLen = recordBuf[pos + valOffset + 0x40];
                    uint8_t nameSpace = recordBuf[pos + valOffset + 0x41];
                    
                    // Parent Directory Reference is 8 bytes at 0x00. First 6 bytes are MFT Record No.
                    uint64_t parentDirRef = *(uint64_t*)(recordBuf + pos + valOffset + 0x00);
                    uint32_t parentRec = parentDirRef & 0xFFFFFFFFFFFFULL; 

                    if (nameLen > 0 && pos + valOffset + 0x42 + (nameLen * 2) <= 1024) {
                        std::string name = "";
                        // Basic UTF16 to ASCII 
                        for (int i = 0; i < nameLen; i++) {
                            char c = (char)recordBuf[pos + valOffset + 0x42 + (i * 2)];
                            if (c >= 32 && c <= 126) name += c;
                        }
                        if (name.length() > 0) {
                            // Prioritize Win32 Name (namespaces 0, 1, 3) over DOS Name (namespace 2)
                            if (!hasName || nameSpace != 2) {
                                outData.suggestedName = name;
                                outData.parentRecordNumber = parentRec;
                                hasName = true;
                            }
                        }
                    }
                }
            }
        } else if (attrType == 0x80) { // $DATA
            if (nonResident) {
                uint16_t runOffset = *(uint16_t*)(recordBuf + pos + 0x20);
                uint64_t actualSize = *(uint64_t*)(recordBuf + pos + 0x30);
                
                outData.estimatedSize = actualSize;
                
                if (pos + runOffset < 1024 && ParseDataRuns(recordBuf + pos + runOffset, attrLen - runOffset, partitionOffsetBytes, clusterSize, outData.dataRuns)) {
                    hasData = true;
                }
            } else {
                // Resident data is embedded in the MFT. Too small to matter for photo recovery usually.
            }
        }

        pos += attrLen;
    }

    // For directories to be accepted, they only need a name
    if (outData.isDirectory && hasName) {
        outData.signatureType = "DIR";
        return true;
    }

    if (hasName && hasData && outData.dataRuns.size() > 0) {
        // Extract extension from parsed name to make it look like a regular file
        size_t dotPos = outData.suggestedName.find_last_of(".");
        if (dotPos != std::string::npos && dotPos + 1 < outData.suggestedName.length()) {
            std::string ext = outData.suggestedName.substr(dotPos + 1);
            for (char &c : ext) c = (char)std::toupper((unsigned char)c); // Convert to uppercase safely
            outData.signatureType = ext + " (MFT)";
        } else {
            outData.signatureType = "MFT_FILE";
        }
        
        outData.usesDataRuns = true;
        // The startOffset is mathematically the first byte of the first run
        outData.startOffset = outData.dataRuns[0].absoluteOffset;
        return true;
    }

    return false;
}

bool NTFSParser::ParseDataRuns(const uint8_t* runlist, uint32_t runlistLength, uint64_t partitionOffset, uint32_t clusterSize, std::vector<DataRun>& outRuns) {
    uint32_t pos = 0;
    int64_t previousLCN = 0;

    while (pos < runlistLength) {
        uint8_t header = runlist[pos++];
        if (header == 0x00) break; // End of list

        uint8_t lenLength = header & 0x0F;
        uint8_t lenOffset = (header >> 4) & 0x0F;

        if (pos + lenLength + lenOffset > runlistLength) break;

        // Read Length (unsigned)
        uint64_t lengthClusters = 0;
        for (int i = 0; i < lenLength; i++) {
            lengthClusters |= ((uint64_t)runlist[pos++]) << (i * 8);
        }

        // Read Offset (signed)
        int64_t offsetClusters = 0;
        for (int i = 0; i < lenOffset; i++) {
            offsetClusters |= ((int64_t)runlist[pos++]) << (i * 8);
        }
        
        // Sign extend
        if (lenOffset > 0 && (runlist[pos - 1] & 0x80)) {
            for (int i = lenOffset; i < 8; i++) {
                offsetClusters |= (0xFFULL << (i * 8));
            }
        }

        int64_t currentLCN = previousLCN + offsetClusters;
        
        if (lengthClusters > 0) {
            DataRun run;
            run.absoluteOffset = partitionOffset + (currentLCN * clusterSize);
            run.lengthBytes = lengthClusters * clusterSize;
            outRuns.push_back(run);
        }

        previousLCN = currentLCN;
    }

    return (outRuns.size() > 0);
}

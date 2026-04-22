#include "Recovery.h"
#include <fstream>

Recovery::Recovery(std::shared_ptr<DiskAccess> disk) : m_disk(disk) {
}

bool Recovery::RecoverFile(const FoundFile& file, const std::string& destinationDir) {
    std::string outPath = destinationDir + "\\" + file.suggestedName;
    HANDLE hOut = CreateFileA(outPath.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hOut == INVALID_HANDLE_VALUE) {
        return false;
    }

    const uint32_t BUF_SIZE = 1024 * 1024; // 1MB chunks
    uint8_t* buffer = (uint8_t*)VirtualAlloc(NULL, BUF_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);

    if (!buffer) {
        CloseHandle(hOut);
        return false;
    }

    bool success = true;

    if (file.usesDataRuns) {
        // Advanced mode: Stitch file from fragments using MFT maps
        uint64_t totalBytesWritten = 0;
        uint64_t totalTargetSize = file.estimatedSize;
        
        for (const auto& run : file.dataRuns) {
            uint64_t currentOffset = run.absoluteOffset;
            uint64_t bytesRemainingInRun = run.lengthBytes;
            
            while (bytesRemainingInRun > 0 && totalBytesWritten < totalTargetSize) {
                uint32_t toRead = (bytesRemainingInRun > BUF_SIZE) ? BUF_SIZE : (uint32_t)bytesRemainingInRun;
                
                // MFT absolute offsets are physical byte boundaries, but must be aligned for ReadSectors
                uint32_t alignedToRead = (toRead + 511) & ~511;

                uint32_t bytesRead = 0;
                if (!m_disk->ReadSectors(currentOffset, buffer, alignedToRead, bytesRead)) {
                    success = false;
                    break;
                }

                // Never write more than the file's true actual size
                uint64_t fileBytesLeft = totalTargetSize - totalBytesWritten;
                uint32_t writeSize = bytesRead;
                if (writeSize > bytesRemainingInRun) writeSize = (uint32_t)bytesRemainingInRun;
                if (writeSize > fileBytesLeft) writeSize = (uint32_t)fileBytesLeft;

                DWORD written = 0;
                if (!WriteFile(hOut, buffer, writeSize, &written, NULL) || written != writeSize) {
                    success = false;
                    break;
                }

                currentOffset += bytesRead;
                bytesRemainingInRun -= (bytesRead > bytesRemainingInRun ? bytesRemainingInRun : bytesRead);
                totalBytesWritten += writeSize;
            }
            if (!success || totalBytesWritten >= totalTargetSize) break;
        }
    } else {
        // Raw carving mode: Continuous sector read
        uint64_t currentOffset = file.startOffset;
        uint64_t bytesRemaining = file.estimatedSize;

        while (bytesRemaining > 0) {
            uint32_t toRead = (bytesRemaining > BUF_SIZE) ? BUF_SIZE : (uint32_t)bytesRemaining;
            
            // Align toRead to 512
            toRead = (toRead + 511) & ~511;

            uint32_t bytesRead = 0;
            if (!m_disk->ReadSectors(currentOffset, buffer, toRead, bytesRead)) {
                success = false;
                break;
            }

            // If we are on the last chunk, trim the excess padding
            uint32_t writeSize = bytesRead;
            if (bytesRead > bytesRemaining) {
                writeSize = (uint32_t)bytesRemaining;
            }

            DWORD written = 0;
            if (!WriteFile(hOut, buffer, writeSize, &written, NULL) || written != writeSize) {
                success = false;
                break;
            }

            currentOffset += bytesRead;
            bytesRemaining -= writeSize;
        }
    }

    VirtualFree(buffer, 0, MEM_RELEASE);
    CloseHandle(hOut);

    return success;
}

#include "Scanner.h"
#include "NTFSParser.h"
#include <iostream>

// File signatures (magic numbers)
const uint8_t SIG_JPG[] = { 0xFF, 0xD8, 0xFF };
const uint8_t SIG_PNG[] = { 0x89, 0x50, 0x4E, 0x47 };
const uint8_t SIG_PDF[] = { 0x25, 0x50, 0x44, 0x46, 0x2D }; // %PDF-
const uint8_t SIG_DOCX[] = { 0x50, 0x4B, 0x03, 0x04 };      // PK.. (ZIP based)

Scanner::Scanner(std::shared_ptr<DiskAccess> disk) 
    : m_disk(disk), m_isRunning(false), m_stopRequested(false) {
}

Scanner::~Scanner() {
    StopScan();
}

void Scanner::StartScan(std::function<void(const FoundFile&)> onFileFound, 
                        std::function<void(uint64_t, uint64_t)> onProgress) {
    if (m_isRunning) return;
    
    m_onFileFound = onFileFound;
    m_onProgress = onProgress;
    m_stopRequested = false;
    m_isRunning = true;
    
    m_workerThread = std::thread(&Scanner::ScanWorker, this);
}

void Scanner::StopScan() {
    if (m_isRunning) {
        m_stopRequested = true;
        if (m_workerThread.joinable()) {
            m_workerThread.join();
        }
    }
}

void Scanner::ScanWorker() {
    // Sector-aligned read size (e.g., 16 MB chunks) for speed
    const uint32_t CHUNK_SIZE = 1024 * 1024 * 16; 
    uint8_t* buffer = (uint8_t*)VirtualAlloc(NULL, CHUNK_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);

    if (!buffer) {
        m_isRunning = false;
        return;
    }

    uint64_t totalDriveSize = m_disk->GetDriveSize();
    uint64_t currentOffset = 0;

    int foundCount = 0;

    while (!m_stopRequested) {
        if (currentOffset >= totalDriveSize && totalDriveSize > 0) {
            break; // Scan complete
        }

        uint32_t bytesRead = 0;
        if (m_disk->ReadSectors(currentOffset, buffer, CHUNK_SIZE, bytesRead)) {
            if (bytesRead == 0) break;
            
            ScanBuffer(buffer, bytesRead, currentOffset);
            
            currentOffset += bytesRead;
            if (m_onProgress) {
                m_onProgress(currentOffset, totalDriveSize);
            }
        } else {
            // Read error, skip the entire unreadable CHUNK to maintain blazing fast scan speed (RecoverIt behavior)
            currentOffset += CHUNK_SIZE; 
        }
    }

    VirtualFree(buffer, 0, MEM_RELEASE);
    m_isRunning = false;
}

void Scanner::ScanBuffer(const uint8_t* buffer, uint32_t size, uint64_t bufferOffset) {
    // Sector-aligned search for performance
    for (uint32_t i = 0; i < size; i += 512) {
        if (i + 16 > size) break; 

        FoundFile f;
        bool found = false;
        uint32_t jumpForward = 0; // Prevent duplicate scanning

        // Detect NTFS Boot Sector to calibrate MFT parser
        if (i + 512 <= size && memcmp(buffer + i + 3, "NTFS    ", 8) == 0) {
            m_lastPartitionOffset = bufferOffset + i;
            uint16_t bytesPerSec = *(uint16_t*)(buffer + i + 11);
            uint8_t secPerClus = buffer[i + 13];
            if (bytesPerSec > 0 && secPerClus > 0) {
                m_clusterSize = bytesPerSec * secPerClus;
            }
        }

        // Detect MFT Record
        if (i + 1024 <= size && memcmp(buffer + i, "FILE", 4) == 0) {
            if (NTFSParser::ParseMFTRecord(buffer + i, m_lastPartitionOffset, m_clusterSize, f)) {
                found = true;
                jumpForward = 1024; // Fast forward past this MFT entry
            }
        } else if (memcmp(buffer + i, SIG_JPG, sizeof(SIG_JPG)) == 0) {
            uint32_t end_offset = 0;
            uint32_t pos = i + 2;

            while (pos < size - 1) {
                if (buffer[pos] == 0xFF) {
                    uint8_t marker = buffer[pos + 1];
                    if (marker == 0x00 || marker == 0xFF) {
                        pos++; // Stuffed byte or padding
                    } else if (marker == 0xD9) {
                        end_offset = pos + 2; // Perfect EOF
                        break;
                    } else if (marker >= 0xD0 && marker <= 0xD7) {
                        pos += 2; // Restart markers (no length)
                    } else if (marker == 0xDA) {
                        // Start of Scan
                        if (pos + 3 >= size) break;
                        uint16_t len = (buffer[pos + 2] << 8) | buffer[pos + 3];
                        pos += 2 + len;
                        // Data stream strictly runs until the next valid FF D9
                        while (pos < size - 1) {
                            if (buffer[pos] == 0xFF && buffer[pos+1] == 0xD9) {
                                end_offset = pos + 2;
                                break;
                            }
                            pos++;
                        }
                        break; 
                    } else {
                        // Generic Marker with Length (e.g. APP1 EXIF, DQT, SOF)
                        if (pos + 3 >= size) break;
                        uint16_t len = (buffer[pos + 2] << 8) | buffer[pos + 3];
                        if (len < 2 || pos + 2 + len >= size) break; // Invalid length or out of bounds
                        pos += 2 + len; // Skip entire marker including thumbnails!
                    }
                } else {
                    pos++; // Sync search
                }
            }

            if (end_offset == 0) {
                // Fragmented or huge file. Restrict max file fallback to 5MB to prevent garbage bloating
                end_offset = (i + (1024 * 1024 * 5) < size) ? (i + (1024 * 1024 * 5)) : size;
            }

            f.signatureType = "JPG";
            f.suggestedName = "recovered_" + std::to_string(bufferOffset + i) + ".jpg";
            f.estimatedSize = end_offset - i;
            
            jumpForward = (end_offset - i);
            found = true;

        } else if (memcmp(buffer + i, SIG_PNG, sizeof(SIG_PNG)) == 0) {
            uint32_t end_offset = 0;
            // Search for PNG EOF (IEND)
            for (uint32_t j = i + 8; j < size - 4; ++j) {
                if (memcmp(buffer + j, "IEND", 4) == 0) {
                    end_offset = j + 8; // IEND + 4 byte CRC
                    break;
                }
            }
            if (end_offset == 0) end_offset = size;

            f.signatureType = "PNG";
            f.suggestedName = "recovered_" + std::to_string(bufferOffset + i) + ".png";
            f.estimatedSize = end_offset - i;
            
            jumpForward = (end_offset - i);
            found = true;

        } else if (memcmp(buffer + i, SIG_PDF, sizeof(SIG_PDF)) == 0) {
            uint32_t end_offset = 0;
            for (uint32_t j = i + 8; j < size - 5; ++j) {
                if (memcmp(buffer + j, "%%EOF", 5) == 0) {
                    end_offset = j + 6;
                }
                // Break if we hit another PDF start
                if (j > i + 1024 && memcmp(buffer + j, SIG_PDF, sizeof(SIG_PDF)) == 0) {
                    if (end_offset == 0) end_offset = j;
                    break;
                }
            }
            if (end_offset == 0) end_offset = size;

            f.signatureType = "PDF";
            f.suggestedName = "recovered_" + std::to_string(bufferOffset + i) + ".pdf";
            f.estimatedSize = end_offset - i;
            
            jumpForward = (end_offset - i);
            found = true;
        } else if (i + 12 <= size && memcmp(buffer + i + 4, "ftyp", 4) == 0) {
            // MP4 Video 
            uint32_t end_offset = size; // Default dump max chunk
            f.signatureType = "MP4";
            f.suggestedName = "recovered_" + std::to_string(bufferOffset + i) + ".mp4";
            f.estimatedSize = end_offset - i;
            jumpForward = (end_offset - i);
            found = true;
        } else if (i + 12 <= size && memcmp(buffer + i, "RIFF", 4) == 0 && memcmp(buffer + i + 8, "AVI ", 4) == 0) {
            // AVI Video
            uint32_t end_offset = size;
            f.signatureType = "AVI";
            f.suggestedName = "recovered_" + std::to_string(bufferOffset + i) + ".avi";
            f.estimatedSize = end_offset - i;
            jumpForward = (end_offset - i);
            found = true;
        } else if (i + 4 <= size && memcmp(buffer + i, "\x50\x4B\x03\x04", 4) == 0) {
            // ZIP / DOCX / PPTX
            uint32_t end_offset = size;
            f.signatureType = "ZIP_DOCX";
            f.suggestedName = "recovered_" + std::to_string(bufferOffset + i) + ".zip";
            f.estimatedSize = end_offset - i;
            jumpForward = (end_offset - i);
            found = true;
        }

        if (found) {
            f.startOffset = bufferOffset + i;
            if (m_onFileFound) m_onFileFound(f);

            // Jump parsing head forward to prevent nested thumbnail duplicate recoveries
            // We align it to avoid missing sector boundaries
            if (jumpForward >= 512) {
                i += ((jumpForward / 512) * 512) - 512; 
            }
        }
    }
}

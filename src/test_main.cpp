#include "Disk.h"
#include "Scanner.h"
#include "Recovery.h"
#include <iostream>
#include <fstream>
#include <memory>
#include <string>

int main(int argc, char** argv) {
    std::ofstream log("test_output.log");
    
    if (argc < 3) {
        log << "Usage: test_recovery.exe <source_file> <dest_dir>\n";
        return 1;
    }

    std::string sourceFile = argv[1];
    std::string destDir = argv[2];

    log << "Starting Test Recovery...\n";
    log << "Source: " << sourceFile << "\n";
    log << "Dest: " << destDir << "\n";

    auto disk = std::make_shared<DiskAccess>();
    if (!disk->OpenDrive(sourceFile)) {
        log << "Failed to open source file!\n";
        return 1;
    }
    
    // Override drive size since DeviceIoControl fails on normal files
    std::ifstream in(sourceFile, std::ios::binary | std::ios::ate);
    uint64_t fileSize = in.tellg();
    in.close();
    
    // Hack to set disk size for test
    // We will just let the scanner read until ReadSectors returns 0

    log << "File opened successfully.\n";

    Scanner scanner(disk);
    Recovery recovery(disk);

    int recoveredCount = 0;

    scanner.StartScan(
        [&](const FoundFile& f) {
            log << "Found file: " << f.signatureType << " offset: " << f.startOffset << " -> " << f.suggestedName << "\n";
            log.flush();
            if (recovery.RecoverFile(f, destDir)) {
                log << "  -> Recovered!\n";
                recoveredCount++;
            } else {
                log << "  -> Recovery failed!\n";
            }
        },
        [&](uint64_t a, uint64_t b) {
            // progress
        }
    );

    // Wait until done
    while (scanner.IsRunning()) {
        Sleep(100);
    }

    log << "Scan finished. Total recovered: " << recoveredCount << "\n";
    log.close();
    return 0;
}

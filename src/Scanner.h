#pragma once
#include "Common.h"
#include "Disk.h"
#include <vector>
#include <memory>
#include <atomic>
#include <functional>
#include <thread>

class Scanner {
public:
    Scanner(std::shared_ptr<DiskAccess> disk);
    ~Scanner();

    // The callback is called when a file is found, and periodically for progress updates
    void StartScan(std::function<void(const FoundFile&)> onFileFound, 
                   std::function<void(uint64_t bytesScanned, uint64_t totalBytes)> onProgress);
    void StopScan();
    bool IsRunning() const { return m_isRunning; }

private:
    void ScanWorker();
    void ScanBuffer(const uint8_t* buffer, uint32_t size, uint64_t bufferOffset);

    std::shared_ptr<DiskAccess> m_disk;
    std::atomic<bool> m_isRunning;
    std::atomic<bool> m_stopRequested;
    std::function<void(const FoundFile&)> m_onFileFound;
    std::function<void(uint64_t, uint64_t)> m_onProgress;
    std::thread m_workerThread;

    uint64_t m_lastPartitionOffset = 0;
    uint32_t m_clusterSize = 4096;
};

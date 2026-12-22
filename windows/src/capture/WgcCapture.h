// Windows Graphics Capture (WGC) of one window, through the raw WinRT ABI (MinGW has no C++/WinRT).
//
// Captures only the chosen window: other windows, notifications or the cursor on top of it are not
// part of the frames. Frames arrive on a WinRT thread-pool thread (FrameArrived event).
#pragma once
#include "capture/ICapture.h"
#include "capture/FrameRing.h"
#include <d3d11.h>
#include "common/Common.h"

#include <atomic>
#include <deque>
#include <mutex>
#include <thread>
#include <condition_variable>

struct WgcAbi;  // WinRT objects, defined in WgcCapture.cpp

class WgcCapture final : public ICapture {
public:
    ~WgcCapture() override { Stop(); }
    bool Start(GpuDevice& gpu, const TargetInfo& target, FrameRing& ring, DuplicateFilter& dedup) override;
    void Stop() override;
    const char* Name() const override { return "WGC"; }

    uint64_t ReceivedFrames() const override { return received_.load(); }
    uint64_t SkippedUpdates() const override { return dropped_.load(); }


private:
    GpuDevice* gpu_ = nullptr;
    FrameRing* ring_ = nullptr;
    DuplicateFilter* dedup_ = nullptr;
    POINT clientOffset_{};  // where the client area is inside the captured window
    WgcAbi* abi_ = nullptr;
    void DrainLatest();
    std::thread worker_;
    std::atomic<bool> running_{false};
    std::atomic<uint64_t> received_{0}, dropped_{0};


    // FrameBoost 4.22: frames whose copy is queued but maybe not finished on the GPU yet.
    // A publisher thread hands each one to the render thread only when the GPU is done with it.
    struct Pending {
        int slot = -1;
        FrameMeta meta;
        ComPtr<ID3D11Query> done;
        int64_t queuedQpc = 0;
    };
    void PublisherLoop();
    std::mutex pendMutex_;
    std::condition_variable pendCv_;
    std::deque<Pending> pending_;
    std::deque<ComPtr<ID3D11Query>> freeQueries_;
    std::thread publisher_;
    std::atomic<bool> pubStop_{false};
};

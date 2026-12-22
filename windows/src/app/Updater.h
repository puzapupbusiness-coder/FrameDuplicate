// Updates FrameDuplicate from its GitHub releases: looks for a newer version, downloads it, swaps the exe.
#pragma once

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

enum class UpdateState { Idle, Checking, Current, Available, Downloading, Ready, Failed };

struct UpdateInfo {
    UpdateState state = UpdateState::Idle;
    std::string version;   // of the newer release
    int percent = 0;
    bool manual = false;   // the user asked for this check
};

class Updater {
public:
    // The defaults are for the app; the update test passes its own.
    explicit Updater(std::string api = kApi, std::string current = FB_VERSION);
    ~Updater();

    void Check(bool manual);
    void Download();             // the release found by Check → next to the exe
    UpdateInfo Get();
    // Puts the downloaded exe in the place of the running one. The old file stays as *.old until the next start.
    bool Swap();
    bool Relaunch();             // starts the new exe; it waits until this process has ended
    void SetExe(std::filesystem::path exe) { exe_ = std::move(exe); }

    // At the start: with a process id it waits until that old version has ended, with 0 it deletes what an update
    // left behind (only once no other FrameDuplicate runs: it could be downloading right now)
    static void FinishUpdate(DWORD oldPid);
    static bool Newer(const std::string& a, const std::string& b);  // a > b, "4.36" > "4.9"

    static constexpr const char* kApi = "https://api.github.com/repos/puzapupbusiness-coder/FrameDuplicate/releases/latest";
    static constexpr const wchar_t* kPage = L"https://github.com/puzapupbusiness-coder/FrameDuplicate/releases/latest";

private:
    void Run(void (Updater::*job)());
    void DoCheck();
    void DoDownload();
    void Set(UpdateState s);
    bool Get(const std::string& url, size_t limit, std::string& body, bool progress);

    std::string api_, current_;
    std::filesystem::path exe_;
    std::thread thread_;
    std::mutex mx_;
    UpdateInfo info_;
    std::string url_, sha256_;
    uint64_t size_ = 0;
    std::atomic<bool> quit_{false};
};

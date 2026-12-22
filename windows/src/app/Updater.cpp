#include "app/Updater.h"

#include "common/Common.h"
#include "common/Log.h"

#include <bcrypt.h>
#include <winhttp.h>

#include <nlohmann/json.hpp>

#include <cstdio>
#include <fstream>
#include <vector>

namespace {
constexpr size_t kMaxExe = 200u << 20;

struct Handle {  // WinHTTP handle
    HINTERNET h = nullptr;
    ~Handle() { if (h) WinHttpCloseHandle(h); }
    operator HINTERNET() const { return h; }
};

std::string Sha256(const std::string& data) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) return {};
    BCRYPT_HASH_HANDLE hash = nullptr;
    unsigned char out[32];
    const bool ok = BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) >= 0 &&
                    BCryptHashData(hash, reinterpret_cast<PUCHAR>(const_cast<char*>(data.data())), ULONG(data.size()), 0) >= 0 &&
                    BCryptFinishHash(hash, out, sizeof out, 0) >= 0;
    if (hash) BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(alg, 0);
    if (!ok) return {};
    std::string hex;
    for (unsigned char c : out) {
        char b[3];
        snprintf(b, sizeof b, "%02x", c);
        hex += b;
    }
    return hex;
}

std::filesystem::path OwnPath() {
    wchar_t p[32768];
    const DWORD n = GetModuleFileNameW(nullptr, p, 32768);
    return std::filesystem::path(std::wstring(p, n));
}
std::filesystem::path With(const std::filesystem::path& p, const wchar_t* ending) { return p.wstring() + ending; }
}  // namespace

Updater::Updater(std::string api, std::string current)
    : api_(std::move(api)), current_(std::move(current)), exe_(OwnPath()) {}

Updater::~Updater() {
    quit_ = true;
    if (thread_.joinable()) thread_.join();
}

void Updater::Set(UpdateState s) {
    std::lock_guard<std::mutex> lock(mx_);
    info_.state = s;
}

UpdateInfo Updater::Get() {
    std::lock_guard<std::mutex> lock(mx_);
    return info_;
}

void Updater::Run(void (Updater::*job)()) {
    if (thread_.joinable()) thread_.join();  // only called when no job runs, see Check and Download
    thread_ = std::thread([this, job] {
        try {
            (this->*job)();
        } catch (const std::exception& e) {
            Log::Warn("Update: {}", e.what());
            Set(UpdateState::Failed);
        }
    });
}

void Updater::Check(bool manual) {
    {
        std::lock_guard<std::mutex> lock(mx_);
        if (info_.state == UpdateState::Checking || info_.state == UpdateState::Downloading || info_.state == UpdateState::Ready) return;
        info_ = {};
        info_.state = UpdateState::Checking;
        info_.manual = manual;
    }
    Run(&Updater::DoCheck);
}

void Updater::Download() {
    {
        std::lock_guard<std::mutex> lock(mx_);
        if (info_.state != UpdateState::Available) return;
        info_.state = UpdateState::Downloading;
        info_.percent = 0;
        info_.manual = true;
    }
    Run(&Updater::DoDownload);
}

bool Updater::Newer(const std::string& a, const std::string& b) {
    const char *p = a.c_str(), *q = b.c_str();
    while (*p || *q) {
        char *pe = nullptr, *qe = nullptr;
        const unsigned long x = strtoul(p, &pe, 10), y = strtoul(q, &qe, 10);
        if (x != y) return x > y;
        if (pe == p && qe == q) return false;  // no number: do not guess
        p = *pe == '.' ? pe + 1 : pe;
        q = *qe == '.' ? qe + 1 : qe;
    }
    return false;
}

bool Updater::Get(const std::string& url, size_t limit, std::string& body, bool progress) {
    const std::wstring w = FromUtf8(url);
    wchar_t host[256] = {}, path[4096] = {};
    URL_COMPONENTS u{};
    u.dwStructSize = sizeof u;
    u.lpszHostName = host;
    u.dwHostNameLength = 256;
    u.lpszUrlPath = path;
    u.dwUrlPathLength = 4096;
    if (!WinHttpCrackUrl(w.c_str(), 0, 0, &u)) return false;

    Handle session, connection, request;
    session.h = WinHttpOpen(L"FrameDuplicate", 4 /* automatic proxy, Windows 8.1+ */, nullptr, nullptr, 0);
    if (!session) return false;
    WinHttpSetTimeouts(session, 10000, 10000, 15000, 15000);
    connection.h = WinHttpConnect(session, host, u.nPort, 0);
    if (!connection) return false;
    request.h = WinHttpOpenRequest(connection, L"GET", path, nullptr, nullptr, nullptr,
                                   u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    if (!request) return false;
    DWORD status = 0, len = sizeof status;
    if (!WinHttpSendRequest(request, L"Accept: application/vnd.github+json, application/octet-stream\r\n", DWORD(-1), nullptr, 0, 0, 0) ||
        !WinHttpReceiveResponse(request, nullptr) ||
        !WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &len, nullptr)) {
        Log::Warn("Update: no connection ({})", GetLastError());
        return false;
    }
    if (status != 200) {
        Log::Warn("Update: the server answered {}", status);
        return false;
    }
    std::vector<char> buf(64 << 10);
    for (;;) {
        DWORD got = 0;
        if (quit_ || !WinHttpReadData(request, buf.data(), DWORD(buf.size()), &got)) return false;
        if (got == 0) return true;
        if (body.size() + got > limit) return false;
        body.append(buf.data(), got);
        if (progress && size_ > 0) {
            std::lock_guard<std::mutex> lock(mx_);
            info_.percent = int(100 * body.size() / size_);
        }
    }
}

void Updater::DoCheck() {
    std::string body;
    if (!Get(api_, 4u << 20, body, false)) return Set(UpdateState::Failed);
    const auto j = nlohmann::json::parse(body);
    std::string version = j.at("tag_name").get<std::string>();
    if (!version.empty() && version[0] == 'v') version.erase(0, 1);
    if (!Newer(version, current_)) {
        Log::Info("Update: {} is the newest version", current_);
        return Set(UpdateState::Current);
    }
    for (const auto& a : j.at("assets")) {
        if (a.at("name") != "FrameDuplicate.exe") continue;
        const std::string digest = a.at("digest").get<std::string>();
        if (digest.rfind("sha256:", 0) != 0) break;
        url_ = a.at("browser_download_url").get<std::string>();
        sha256_ = digest.substr(7);
        size_ = a.at("size").get<uint64_t>();
        // only this project's own files
        const std::string own = "https://github.com/puzapupbusiness-coder/FrameDuplicate/releases/download/";
        if (api_ == kApi && _strnicmp(url_.c_str(), own.c_str(), own.size()) != 0) break;
        Log::Info("Update: version {} is available", version);
        std::lock_guard<std::mutex> lock(mx_);
        info_.version = version;
        info_.state = UpdateState::Available;
        return;
    }
    Log::Warn("Update: version {} has no usable FrameDuplicate.exe", version);
    Set(UpdateState::Failed);
}

void Updater::DoDownload() {
    std::string body;
    if (!Get(url_, kMaxExe, body, true)) return Set(UpdateState::Failed);
    if (body.size() != size_ || Sha256(body) != sha256_ || body.compare(0, 2, "MZ") != 0) {
        Log::Warn("Update: the download is damaged ({} of {} bytes)", body.size(), size_);
        return Set(UpdateState::Failed);
    }
    std::ofstream out(With(exe_, L".new"), std::ios::binary | std::ios::trunc);
    out.write(body.data(), std::streamsize(body.size()));
    out.close();
    if (!out) {
        Log::Warn("Update: this folder cannot be written to");
        DeleteFileW(With(exe_, L".new").c_str());
        return Set(UpdateState::Failed);
    }
    Set(UpdateState::Ready);
}

bool Updater::Swap() {
    const auto fresh = With(exe_, L".new"), old = With(exe_, L".old");
    // Windows lets a running exe be renamed, not overwritten
    if (!MoveFileExW(exe_.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        Log::Warn("Update: could not move the old version away ({})", GetLastError());
        DeleteFileW(fresh.c_str());
        Set(UpdateState::Failed);
        return false;
    }
    if (!MoveFileExW(fresh.c_str(), exe_.c_str(), 0)) {
        Log::Warn("Update: could not put the new version in place ({})", GetLastError());
        MoveFileExW(old.c_str(), exe_.c_str(), 0);
        DeleteFileW(fresh.c_str());
        Set(UpdateState::Failed);
        return false;
    }
    return true;
}

bool Updater::Relaunch() {
    std::wstring cmd = L"\"" + exe_.wstring() + L"\" --after-update " + std::to_wstring(GetCurrentProcessId());
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe_.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, exe_.parent_path().c_str(), &si, &pi)) {
        // The new exe does not start (blocked by an antivirus, for example): put the old one back
        Log::Warn("Update: the new version does not start ({})", GetLastError());
        DeleteFileW(exe_.c_str());
        MoveFileExW(With(exe_, L".old").c_str(), exe_.c_str(), MOVEFILE_REPLACE_EXISTING);
        Set(UpdateState::Failed);
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

void Updater::FinishUpdate(DWORD oldPid) {
    if (oldPid) {
        if (HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, oldPid)) {
            WaitForSingleObject(p, 20000);
            CloseHandle(p);
        }
        return;
    }
    const auto exe = OwnPath();
    DeleteFileW(With(exe, L".old").c_str());
    DeleteFileW(With(exe, L".new").c_str());
}

#include <functional>
#include "app/LegacyCleanup.h"

#include "common/Log.h"
#include "common/Common.h"

#include <windows.h>
#include <shlobj.h>
#include <shellapi.h>
#include <algorithm>
#include <sstream>

namespace scan {

static std::wstring Lw(std::wstring s) { for (auto &c : s) c = (wchar_t)towlower(c); return s; }
static bool IsDir(const std::wstring &p) { DWORD a = GetFileAttributesW(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }
static bool IsFile(const std::wstring &p) { DWORD a = GetFileAttributesW(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }

static std::string ReadFileA(const std::wstring &p) {
    std::string out;
    HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return out;
    DWORD sz = GetFileSize(h, nullptr);
    if (sz > 0 && sz < (8u << 20)) {
        out.resize(sz);
        DWORD rd = 0;
        if (!ReadFile(h, &out[0], sz, &rd, nullptr)) rd = 0;
        out.resize(rd);
    }
    CloseHandle(h);
    return out;
}
static std::wstring Utf8(const std::string &s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}
// value of "key" "value" pairs (Valve KeyValues) or "key": "value" (JSON); unescapes \\ and \/
static std::vector<std::string> Values(const std::string &txt, const std::string &key) {
    std::vector<std::string> r;
    std::string k = "\"" + key + "\"";
    size_t p = 0;
    while ((p = txt.find(k, p)) != std::string::npos) {
        p += k.size();
        size_t q = p;
        while (q < txt.size() && (txt[q] == ' ' || txt[q] == '\t' || txt[q] == ':')) q++;
        if (q >= txt.size() || txt[q] != '"') continue;
        std::string v;
        for (q++; q < txt.size() && txt[q] != '"'; q++) {
            if (txt[q] == '\\' && q + 1 < txt.size()) { q++; }
            v += txt[q];
        }
        r.push_back(v);
        p = q;
    }
    return r;
}
static std::wstring RegStr(HKEY root, const std::wstring &key, const wchar_t *val) {
    wchar_t buf[1024]; DWORD sz = sizeof(buf);
    if (RegGetValueW(root, key.c_str(), val, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, nullptr, buf, &sz) == ERROR_SUCCESS) return buf;
    return L"";
}

struct Cand { std::wstring name, dir, exeHint, store; };

static void Steam(std::vector<Cand> &out) {
    std::wstring sp = RegStr(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath");
    if (sp.empty()) sp = RegStr(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Valve\\Steam", L"InstallPath");
    if (sp.empty()) return;
    for (auto &c : sp) if (c == L'/') c = L'\\';
    std::vector<std::wstring> libs = { sp };
    for (auto &p : Values(ReadFileA(sp + L"\\steamapps\\libraryfolders.vdf"), "path")) {
        std::wstring w = Utf8(p);
        for (auto &c : w) if (c == L'/') c = L'\\';
        if (std::none_of(libs.begin(), libs.end(), [&](const std::wstring &l) { return _wcsicmp(l.c_str(), w.c_str()) == 0; })) libs.push_back(w);
    }
    for (auto &lib : libs) {
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW((lib + L"\\steamapps\\appmanifest_*.acf").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            std::string t = ReadFileA(lib + L"\\steamapps\\" + fd.cFileName);
            auto n = Values(t, "name"), d = Values(t, "installdir");
            if (n.empty() || d.empty()) continue;
            std::wstring name = Utf8(n[0]), ln = Lw(name);
            if (ln.find(L"redistributable") != std::wstring::npos || ln.find(L"steamworks") != std::wstring::npos ||
                ln.find(L"proton") != std::wstring::npos || ln.find(L"steamvr") != std::wstring::npos ||
                ln.find(L"runtime") != std::wstring::npos) continue;
            std::wstring dir = lib + L"\\steamapps\\common\\" + Utf8(d[0]);
            if (IsDir(dir)) out.push_back({ name, dir, L"", L"Steam" });
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
}

static void Epic(std::vector<Cand> &out) {
    std::wstring md = L"C:\\ProgramData\\Epic\\EpicGamesLauncher\\Data\\Manifests";
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((md + L"\\*.item").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        std::string t = ReadFileA(md + L"\\" + fd.cFileName);
        auto n = Values(t, "DisplayName"), d = Values(t, "InstallLocation"), e = Values(t, "LaunchExecutable");
        if (n.empty() || d.empty()) continue;
        std::wstring dir = Utf8(d[0]);
        for (auto &c : dir) if (c == L'/') c = L'\\';
        std::wstring exe;
        if (!e.empty() && !e[0].empty()) { exe = dir + L"\\" + Utf8(e[0]); for (auto &c : exe) if (c == L'/') c = L'\\'; }
        if (IsDir(dir)) out.push_back({ Utf8(n[0]), dir, exe, L"Epic" });
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static void Gog(std::vector<Cand> &out) {
    HKEY k;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\GOG.com\\Games", 0, KEY_READ, &k) != ERROR_SUCCESS) return;
    wchar_t sub[256];
    for (DWORD i = 0;; i++) {
        DWORD len = 256;
        if (RegEnumKeyExW(k, i, sub, &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        std::wstring key = std::wstring(L"SOFTWARE\\WOW6432Node\\GOG.com\\Games\\") + sub;
        std::wstring name = RegStr(HKEY_LOCAL_MACHINE, key, L"gameName"), dir = RegStr(HKEY_LOCAL_MACHINE, key, L"path"), exe = RegStr(HKEY_LOCAL_MACHINE, key, L"exe");
        if (!name.empty() && IsDir(dir)) out.push_back({ name, dir, IsFile(exe) ? exe : L"", L"GOG" });
    }
    RegCloseKey(k);
}

static void Xbox(std::vector<Cand> &out) {
    DWORD drives = GetLogicalDrives();
    for (int d = 2; d < 26; d++) {
        if (!(drives & (1u << d))) continue;
        std::wstring root = std::wstring(1, (wchar_t)(L'A' + d)) + L":\\XboxGames";
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW((root + L"\\*").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            std::wstring n = fd.cFileName;
            if (n == L"." || n == L".." || !(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            std::wstring dir = root + L"\\" + n + L"\\Content";
            if (IsDir(dir)) out.push_back({ n, dir, L"", L"Xbox" });
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
}

}  // namespace scan

namespace {
constexpr wchar_t kMarker[] = L"FrameBoost.installed";

void FindMarkers(const std::wstring& dir, int depth, std::vector<std::wstring>& out, int& budget) {
    if (depth > 5 || budget <= 0) return;
    if (scan::IsFile(dir + L"\\" + kMarker)) out.push_back(dir);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    std::vector<std::wstring> subs;
    do {
        if (--budget <= 0) break;
        const std::wstring n = fd.cFileName;
        if (n == L"." || n == L".." || !(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
        subs.push_back(dir + L"\\" + n);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    for (auto& s : subs) FindMarkers(s, depth + 1, out, budget);
}

std::wstring DirOf(const std::wstring& p) {
    const size_t i = p.find_last_of(L"\\/");
    return i == std::wstring::npos ? L"" : p.substr(0, i);
}
std::wstring NameOf(const std::wstring& p) {
    const size_t i = p.find_last_of(L"\\/");
    return i == std::wstring::npos ? p : p.substr(i + 1);
}
}  // namespace

std::vector<LegacyInstall> FindLegacyInstalls() {
    std::vector<std::wstring> roots;
    // 1) games FrameBoost 1.x remembered
    wchar_t buf[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, buf))) {
        const std::wstring cfg = std::wstring(buf) + L"\\FrameBoost\\settings.ini";
        wchar_t v[1024];
        GetPrivateProfileStringW(L"App", L"Game", L"", v, 1024, cfg.c_str());
        if (v[0]) roots.push_back(DirOf(v));
        for (int i = 0; i < 6; i++) {
            const std::wstring k = L"Recent" + std::to_wstring(i);
            GetPrivateProfileStringW(L"App", k.c_str(), L"", v, 1024, cfg.c_str());
            if (v[0]) roots.push_back(DirOf(v));
        }
    }
    // 2) every installed Steam / Epic / GOG / Xbox game
    std::vector<scan::Cand> c;
    scan::Steam(c);
    scan::Epic(c);
    scan::Gog(c);
    scan::Xbox(c);
    for (auto& k : c) roots.push_back(k.dir);

    std::vector<std::wstring> found;
    int budget = 200000;
    for (auto& r : roots)
        if (scan::IsDir(r)) FindMarkers(r, 0, found, budget);
    std::sort(found.begin(), found.end(), [](auto& a, auto& b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
    found.erase(std::unique(found.begin(), found.end(), [](auto& a, auto& b) { return _wcsicmp(a.c_str(), b.c_str()) == 0; }),
                found.end());
    std::vector<LegacyInstall> out;
    for (auto& d : found) {
        // name: the store folder under "common" is nicer than "Win64"
        std::wstring nm = NameOf(d), cur = d;
        for (int i = 0; i < 4; i++) {
            const std::wstring parent = DirOf(cur);
            const std::wstring pn = scan::Lw(NameOf(parent));
            if (pn == L"common" || pn == L"steamapps" || pn == L"epic games" || pn == L"games" || pn.empty()) break;
            const std::wstring ln = scan::Lw(NameOf(cur));
            if (ln == L"win64" || ln == L"binaries" || ln == L"bin" || ln == L"x64" || ln == L"game") {
                cur = parent;
                nm = NameOf(cur);
            } else {
                break;
            }
        }
        out.push_back({d, nm});
    }
    if (!out.empty()) Log::Info("Found {} game folder(s) with files from FrameBoost 1.x", out.size());
    return out;
}

bool RemoveLegacyInstall(const std::wstring& dir) {
    const std::string m = scan::ReadFileA(dir + L"\\" + kMarker);
    std::istringstream is(m);
    std::string line;
    std::vector<std::wstring> dirs, baks;
    std::wstring proxy;
    bool proxyListed = false, ok = true;
    auto del = [&](const std::wstring& p) {
        if (scan::IsFile(p) && !DeleteFileW(p.c_str())) ok = false;
    };
    while (std::getline(is, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("proxy=", 0) == 0) {
            proxy = scan::Utf8(line.substr(6));
        } else if (line.rfind("file=", 0) == 0) {
            const std::wstring rel = scan::Utf8(line.substr(5));
            if (rel.find(L"..") != std::wstring::npos || rel.find(L':') != std::wstring::npos) continue;
            del(dir + L"\\" + rel);
            if (!proxy.empty() && _wcsicmp(rel.c_str(), proxy.c_str()) == 0) proxyListed = true;
            for (std::wstring d = DirOf(rel); !d.empty(); d = DirOf(d)) dirs.push_back(d);
        } else if (line.rfind("bak=", 0) == 0) {
            baks.push_back(scan::Utf8(line.substr(4)));
        } else if (line == "ini=ours") {
            del(dir + L"\\OptiScaler.ini");
        }
    }
    if (!proxyListed && !proxy.empty() && proxy.find(L'\\') == std::wstring::npos) del(dir + L"\\" + proxy);
    del(dir + L"\\OptiScaler.log");
    for (auto& b : baks) {
        if (b.find(L"..") != std::wstring::npos) continue;
        const std::wstring dest = dir + L"\\" + b;
        if (!MoveFileExW((dest + L".frameboost.bak").c_str(), dest.c_str(), MOVEFILE_REPLACE_EXISTING)) ok = false;
    }
    std::sort(dirs.begin(), dirs.end(), [](auto& a, auto& b) { return a.size() > b.size(); });
    for (auto& d : dirs) RemoveDirectoryW((dir + L"\\" + d).c_str());
    if (ok) DeleteFileW((dir + L"\\" + kMarker).c_str());
    Log::Info("FrameBoost 1.x files removed from {}: {}", ToUtf8(dir), ok ? "ok" : "some files are in use");
    return ok;
}

// ---------------------------------------------------------------------------
// Older FrameBoost and FrameDuplicate downloads
// ---------------------------------------------------------------------------
namespace {
std::wstring KnownFolder(int csidl) {
    wchar_t buf[MAX_PATH];
    return SUCCEEDED(SHGetFolderPathW(nullptr, csidl, nullptr, 0, buf)) ? std::wstring(buf) : L"";
}
double SizeOf(const std::wstring& p, int depth = 0) {
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &a)) return 0;
    if (!(a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return double((uint64_t(a.nFileSizeHigh) << 32) | a.nFileSizeLow);
    if (depth > 6) return 0;
    double total = 0;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((p + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        const std::wstring n = fd.cFileName;
        if (n != L"." && n != L"..") total += SizeOf(p + L"\\" + n, depth + 1);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return total;
}
bool IsInside(const std::wstring& child, const std::wstring& parent) {
    const std::wstring c = scan::Lw(child), p = scan::Lw(parent);
    return c == p || (c.size() > p.size() && c.compare(0, p.size(), p) == 0 && c[p.size()] == L'\\');
}
std::wstring NameOf(const std::wstring& p) { return scan::Lw(p.substr(p.find_last_of(L'\\') + 1)); }
bool Starts(const std::wstring& s, const wchar_t* with) { return s.rfind(with, 0) == 0; }
bool Ends(const std::wstring& s, const std::wstring& e) { return s.size() >= e.size() && s.compare(s.size() - e.size(), e.size(), e) == 0; }
bool OurName(const std::wstring& lower) { return Starts(lower, L"frameboost") || Starts(lower, L"frameduplicate"); }
bool HasOurExe(const std::wstring& dir) { return scan::IsFile(dir + L"\\FrameBoost.exe") || scan::IsFile(dir + L"\\FrameDuplicate.exe"); }
// Version number stored in a program, 0 if it has none
uint64_t ExeVersion(const std::wstring& exe) {
    DWORD zero = 0;
    const DWORD n = GetFileVersionInfoSizeW(exe.c_str(), &zero);
    std::vector<char> data(n);
    VS_FIXEDFILEINFO* info = nullptr;
    UINT len = 0;
    if (n == 0 || !GetFileVersionInfoW(exe.c_str(), 0, n, data.data()) || !VerQueryValueW(data.data(), L"\\", (void**)&info, &len) || !info) return 0;
    return (uint64_t(info->dwFileVersionMS) << 32) | info->dwFileVersionLS;
}
}  // namespace

OldCopies FindOldCopies() {
    OldCopies out;
    wchar_t self[MAX_PATH * 2] = {};
    GetModuleFileNameW(nullptr, self, MAX_PATH * 2);
    // FrameBoost 4.17: the running copy is protected by its folder only when that folder is a FrameBoost one.
    // Started as a loose FrameBoost-4.x.exe from Downloads, the folder was all of Downloads, so nothing was found.
    std::wstring selfDir = DirOf(self);
    {
        const std::wstring sd = scan::Lw(selfDir.substr(selfDir.find_last_of(L'\\') + 1));
        if (!OurName(sd)) selfDir = self;  // protect just the exe
    }
    const std::wstring selfExe = scan::Lw(self);

    std::vector<std::wstring> roots = {KnownFolder(CSIDL_PROFILE) + L"\\Downloads", KnownFolder(CSIDL_DESKTOPDIRECTORY),
                                       KnownFolder(CSIDL_PERSONAL)};
    // FrameBoost 4.16: a folder counts if FrameBoost.exe is in it or one level down (FrameBoost-4.8\FrameBoost\),
    // and the whole download folder goes, not only the inner FrameBoost folder (the empty FrameBoost-4.x folders
    // and their logs were left behind)
    auto hasExe = [&](const std::wstring& dir) {
        if (HasOurExe(dir)) return true;
        WIN32_FIND_DATAW f;
        HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &f);
        bool found = false;
        if (h != INVALID_HANDLE_VALUE) {
            do {
                const std::wstring n = f.cFileName;
                if ((f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && n != L"." && n != L".." &&
                    HasOurExe(dir + L"\\" + n))
                    found = true;
            } while (!found && FindNextFileW(h, &f));
            FindClose(h);
        }
        return found;
    };
    // FrameDuplicate 4.38: a copy newer than this one is not an old version
    const uint64_t ownVersion = ExeVersion(self);
    auto newer = [&](const std::wstring& path) {
        if (Ends(scan::Lw(path), L".exe")) return ExeVersion(path) > ownVersion;
        const std::wstring exe = L"\\FrameDuplicate.exe";
        if (ExeVersion(path + exe) > ownVersion) return true;
        return ExeVersion(path + L"\\FrameDuplicate" + exe) > ownVersion;
    };
    // FrameBoost 4.18: a FrameBoost* folder with no program left in it — empty, or only logs and settings
    std::function<bool(const std::wstring&, int)> onlyLeftovers = [&](const std::wstring& dir, int depth) {
        if (depth > 3) return false;
        WIN32_FIND_DATAW f;
        HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &f);
        if (h == INVALID_HANDLE_VALUE) return true;
        bool ok = true;
        do {
            const std::wstring n = f.cFileName, ln = scan::Lw(n);
            if (n == L"." || n == L"..") continue;
            if (f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) { ok = false; break; }
            if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (!onlyLeftovers(dir + L"\\" + n, depth + 1)) { ok = false; break; }
                continue;
            }
            auto ends = [&](const wchar_t* e) { const std::wstring x = e; return ln.size() >= x.size() && ln.compare(ln.size() - x.size(), x.size(), x) == 0; };
            if (!(ends(L".log") || ends(L".csv") || ln == L"settings.json" || ends(L".png") || ends(L".txt"))) { ok = false; break; }
        } while (FindNextFileW(h, &f));
        FindClose(h);
        return ok;
    };
    auto consider = [&](std::wstring path, bool isDir) {
        if (isDir) {
            const std::wstring parent = DirOf(path);
            const std::wstring pn = scan::Lw(parent.substr(parent.find_last_of(L'\\') + 1));
            const bool parentIsRoot = std::any_of(roots.begin(), roots.end(), [&](const std::wstring& r) {
                return scan::Lw(r) == scan::Lw(parent);
            });
            if (!parentIsRoot && OurName(pn)) path = parent;
        }
        if (IsInside(selfDir, path) || IsInside(path, selfDir)) return;  // never the running copy
        if (isDir) {  // only folders with our name, never a root folder itself
            const std::wstring n = scan::Lw(path.substr(path.find_last_of(L'\\') + 1));
            if (!OurName(n)) return;
            if (std::any_of(roots.begin(), roots.end(), [&](const std::wstring& r) { return scan::Lw(r) == scan::Lw(path); }))
                return;
        }
        // A folder called FrameDuplicate without the program may be the source code or something of the user's
        if (isDir && !hasExe(path) && !(Starts(NameOf(path), L"frameboost") && onlyLeftovers(path, 0))) return;
        if (newer(path)) return;
        out.paths.push_back(path);
    };
    for (const std::wstring& root : roots) {
        if (root.empty() || !scan::IsDir(root)) continue;
        // depth 0 and 1: zips, folders and loose exes with our name
        std::vector<std::wstring> dirs = {root};
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW((root + L"\\*").c_str(), &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                const std::wstring n = fd.cFileName;
                if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && n != L"." && n != L".." &&
                    !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
                    dirs.push_back(root + L"\\" + n);
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        for (const std::wstring& d : dirs) {
            HANDLE g = FindFirstFileW((d + L"\\Frame*").c_str(), &fd);
            if (g == INVALID_HANDLE_VALUE) continue;
            do {
                const std::wstring n = fd.cFileName, ln = scan::Lw(n);
                const std::wstring full = d + L"\\" + n;
                if (!OurName(ln)) continue;
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                    consider(full, true);
                else if (Ends(ln, L".zip")) {  // not FrameDuplicate-main.zip, the source code
                    if (Starts(ln, L"frameboost") || Starts(ln, L"frameduplicate-windows")) consider(full, false);
                }
                else if (ln.size() > 4 && ln.substr(ln.size() - 4) == L".exe" && scan::Lw(full) != selfExe) {
                    // FrameBoost.exe inside a FrameBoost* folder → that folder; anywhere else → only the exe
                    const std::wstring dn = scan::Lw(d.substr(d.find_last_of(L'\\') + 1));
                    if ((ln == L"frameboost.exe" || ln == L"frameduplicate.exe") && OurName(dn)) consider(d, true);
                    else consider(full, false);
                }
            } while (FindNextFileW(g, &fd));
            FindClose(g);
        }
    }
    // FrameBoost 1.x cache (downloaded OptiScaler releases)
    const std::wstring cache = KnownFolder(CSIDL_LOCAL_APPDATA) + L"\\FrameBoost";
    if (scan::IsDir(cache) && !IsInside(selfDir, cache)) out.paths.push_back(cache);

    std::sort(out.paths.begin(), out.paths.end());
    out.paths.erase(std::unique(out.paths.begin(), out.paths.end()), out.paths.end());
    // drop entries inside another entry
    std::vector<std::wstring> kept;
    for (auto& p : out.paths)
        if (std::none_of(out.paths.begin(), out.paths.end(), [&](const std::wstring& o) { return o != p && IsInside(p, o); }))
            kept.push_back(p);
    out.paths = kept;
    for (auto& p : out.paths) out.megabytes += SizeOf(p) / (1024.0 * 1024.0);
    if (!out.paths.empty()) Log::Info("Found {} older download(s), {:.0f} MB", out.paths.size(), out.megabytes);
    return out;
}

int RecycleOldCopies(const OldCopies& c) {
    int moved = 0;
    for (const std::wstring& p : c.paths) {
        std::wstring from = p;
        from.push_back(L'\0');  // double-null terminated list
        SHFILEOPSTRUCTW op{};
        op.wFunc = FO_DELETE;
        op.pFrom = from.c_str();
        op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;
        if (SHFileOperationW(&op) == 0 && !op.fAnyOperationsAborted) ++moved;
    }
    Log::Info("Moved {} older download(s) to the Recycle Bin", moved);
    return moved;
}

std::wstring FindOldSettings(const std::wstring& ownDir) {
    std::wstring best;
    FILETIME newest{};
    auto look = [&](const std::wstring& dir) {
        const std::wstring f = dir + L"\\settings.json";
        WIN32_FILE_ATTRIBUTE_DATA a{};
        if (scan::Lw(dir) == scan::Lw(ownDir) || !GetFileAttributesExW(f.c_str(), GetFileExInfoStandard, &a)) return;
        if (!best.empty() && CompareFileTime(&a.ftLastWriteTime, &newest) <= 0) return;
        if (scan::ReadFileA(f).find("\"frameboostSettings\"") == std::string::npos) return;  // not ours
        best = f;
        newest = a.ftLastWriteTime;
    };
    auto children = [](const std::wstring& dir) {
        std::vector<std::wstring> out;
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW((dir + L"\\Frame*").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) return out;
        do {
            const std::wstring n = scan::Lw(fd.cFileName);
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
                (n.rfind(L"frameboost", 0) == 0 || n.rfind(L"frameduplicate", 0) == 0))
                out.push_back(dir + L"\\" + fd.cFileName);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        return out;
    };
    // A zip unpacks to FrameDuplicate-Windows\FrameDuplicate\, so look two levels up and two levels down
    std::vector<std::wstring> roots = {DirOf(ownDir), DirOf(DirOf(ownDir)), KnownFolder(CSIDL_PROFILE) + L"\\Downloads",
                                       KnownFolder(CSIDL_DESKTOPDIRECTORY), KnownFolder(CSIDL_PERSONAL)};
    for (const std::wstring& r : roots) {
        if (r.empty()) continue;
        for (const std::wstring& d : children(r)) {
            look(d);
            for (const std::wstring& e : children(d)) look(e);
        }
    }
    return best;
}

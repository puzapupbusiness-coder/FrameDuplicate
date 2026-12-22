// FrameBoost 1.x installed OptiScaler (dxgi.dll etc.) into game folders. Those files stay active
// even when FrameBoost is closed and can make games glitch. This finds and removes them.
#pragma once
#include <string>
#include <vector>

struct LegacyInstall {
    std::wstring dir;   // game folder holding FrameBoost.installed
    std::wstring name;  // folder name, for the panel
};

std::vector<LegacyInstall> FindLegacyInstalls();
// Removes the files FrameBoost 1.x copied and restores the backups. Returns false if something stayed.
bool RemoveLegacyInstall(const std::wstring& dir);

// The newest settings.json of an older FrameBoost or FrameDuplicate folder: next to this one, in Downloads,
// on the Desktop or in Documents. Empty when there is none.
std::wstring FindOldSettings(const std::wstring& ownDir);

// Older FrameBoost and FrameDuplicate downloads (zips, extracted folders, the 1.x cache) found in Downloads / Desktop /
// Documents and %LOCALAPPDATA%\FrameBoost. The running copy and newer copies are never included.
struct OldCopies {
    std::vector<std::wstring> paths;
    double megabytes = 0;
};
OldCopies FindOldCopies();
// Moves them to the Recycle Bin (can be restored). Returns how many were moved.
int RecycleOldCopies(const OldCopies& c);

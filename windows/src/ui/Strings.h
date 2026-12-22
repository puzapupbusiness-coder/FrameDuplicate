// FrameBoost UI text in 10 languages. English is the default.
#pragma once

enum Str : int {
    S_TITLE, S_SUBTITLE, S_READY, S_RUNNING, S_STANDBY,
    S_LEGACY_TITLE, S_LEGACY_BODY, S_CLEAN, S_CLEANED, S_LEGACY_OK, S_LEGACY_PARTIAL,
    S_BYPASS, S_LBL_WINDOW, S_LBL_SCREEN, S_FALLBACK,
    S_PICK, S_OPEN_COUNT, S_NO_WINDOWS, S_MINIMIZED,
    S_MULT, S_AUTO, S_HINT_RUNNING, S_HINT_AUTO, S_HINT_X2, S_HINT_X3, S_HINT_XN,
    S_STOP, S_START, S_PICK_FIRST, S_ADVANCED,
    S_SMART, S_SMART_SUB, S_LOWLAT, S_LOWLAT_SUB, S_HALF, S_HALF_SUB, S_PROTECT, S_PROTECT_SUB, S_STATS, S_VRR, S_VRR_SUB, S_SAMPLES, S_SAMPLES_SUB,
    S_SCENE_OPEN, S_SCENE_CLOSE, S_FOOTER, S_LANGUAGE,
    S_MSG_RUNNING, S_MSG_CLOSED, S_MSG_FAILED,
    S_TRAY_OPEN, S_TRAY_STOP, S_TRAY_LOGS, S_TRAY_EXIT, S_TRAY_IDLE, S_TRAY_RUNNING,
    S_OLD_TITLE, S_OLD_BODY, S_OLD_DELETE, S_OLD_DONE,
    S_OV_BEFORE, S_OV_WARN, S_OV_MEASURING,
    S_N_STOPPED, S_N_WINCLOSED, S_N_ERROR, S_N_CANT, S_N_FAILED, S_N_HOTKEYS,
    S_GPU_BUSY,
    S_FORCE, S_FORCE_SUB,
    S_UPD_TITLE, S_UPD_BODY, S_UPD_BUTTON, S_UPD_LOADING, S_UPD_CHECK, S_UPD_CHECKING, S_UPD_CURRENT, S_UPD_FAILED, S_UPD_PAGE, S_UPD_DONE,
    S_COUNT
};

constexpr int kLanguageCount = 10;
const char* T(Str s);                // text in the current language (UTF-8)
void SetLanguage(int index);         // 0 = English
int Language();
const char* LanguageName(int index); // native name, e.g. "Türkçe"
const char* LanguageCode(int index); // "en", "tr", …
int LanguageFromCode(const char* code);

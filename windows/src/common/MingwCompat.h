// Windows APIs missing from MinGW-w64 headers, loaded at runtime.
#pragma once
#ifdef __MINGW32__
#include <windows.h>
inline HRESULT SetThreadDescription(HANDLE thread, PCWSTR desc) {
    using Fn = HRESULT(WINAPI*)(HANDLE, PCWSTR);
    static Fn fn = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetThreadDescription")));
    return fn ? fn(thread, desc) : E_NOTIMPL;
}
#endif

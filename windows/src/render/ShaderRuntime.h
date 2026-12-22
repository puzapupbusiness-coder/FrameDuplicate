// Shaders are compiled once at startup with d3dcompiler_47 (ships with Windows 10/11).
#pragma once
#include <cstddef>
namespace fgsh {
struct Desc { const char* src; const char* entry; const char* profile; const char* name; };
const void* Bytes(const Desc& d);
size_t Size(const Desc& d);
}
#define FG_SHADER(n) fgsh::Bytes(n##_desc), fgsh::Size(n##_desc)

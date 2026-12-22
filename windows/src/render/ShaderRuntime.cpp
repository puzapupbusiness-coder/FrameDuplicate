#include "render/ShaderRuntime.h"
#include "common/Log.h"
#include <windows.h>
#include <d3dcompiler.h>
#include <cstring>
#include <map>
#include <mutex>
#include <string>

namespace fgsh {
namespace {
std::mutex g_mx;
std::map<const Desc*, ID3DBlob*> g_cache;
ID3DBlob* Get(const Desc& d) {
    std::lock_guard<std::mutex> lock(g_mx);
    auto it = g_cache.find(&d);
    if (it != g_cache.end()) return it->second;
    ID3DBlob* code = nullptr;
    ID3DBlob* err = nullptr;
    HRESULT hr = D3DCompile(d.src, std::strlen(d.src), d.name, nullptr, nullptr, d.entry, d.profile,
                            D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &err);
    if (FAILED(hr)) {
        Log::Error("Shader {} ({}) failed to compile: {}", d.name, d.entry,
                   err ? std::string((const char*)err->GetBufferPointer(), err->GetBufferSize()) : std::string("?"));
        code = nullptr;
    }
    if (err) err->Release();
    g_cache[&d] = code;
    return code;
}
}  // namespace
const void* Bytes(const Desc& d) { ID3DBlob* b = Get(d); return b ? b->GetBufferPointer() : nullptr; }
size_t Size(const Desc& d) { ID3DBlob* b = Get(d); return b ? b->GetBufferSize() : 0; }
}  // namespace fgsh

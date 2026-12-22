// Each thread (control panel, overlay render thread) has its own current ImGui context.
#pragma once
struct ImGuiContext;
extern thread_local ImGuiContext* FbImGuiTls;
#define GImGui FbImGuiTls

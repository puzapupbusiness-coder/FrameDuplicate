// FrameBoost: compile every shader in the background when the app starts, so pressing Start
// does not stall on D3DCompile (that was a hitch at the start of each session).
#include "render/ShaderRuntime.h"
#include "shaders/Blend_PSMain.h"
#include "shaders/Blend_VSMain.h"
#include "shaders/DuplicateCheck_CSMain.h"
#include "shaders/Enhance_PSMain.h"
#include "shaders/FlowMedian_CSMain.h"
#include "shaders/FlowSearch_CSMain.h"
#include "shaders/FlowUpsample_CSMain.h"
#include "shaders/GlobalMotion_CSMain.h"
#include "shaders/HudMask_CSMain.h"
#include "shaders/HudMask_CSPin.h"
#include "shaders/Interpolate_PSMain.h"
#include "shaders/Interpolate_SelectCS.h"
#include "shaders/Interpolate_MedianCS.h"
#include "shaders/Pyramid_DownCS.h"
#include "shaders/Pyramid_LumaCS.h"
#include "shaders/SceneCut_CountCS.h"
#include "shaders/SceneCut_DecideCS.h"
#include <thread>

void WarmUpShaders() {
    std::thread([] {
        const fgsh::Desc* all[] = {
        &g_Blend_PSMain_desc,
        &g_Blend_VSMain_desc,
        &g_DuplicateCheck_CSMain_desc,
        &g_Enhance_PSMain_desc,
        &g_FlowMedian_CSMain_desc,
        &g_FlowSearch_CSMain_desc,
        &g_FlowUpsample_CSMain_desc,
        &g_GlobalMotion_CSMain_desc,
        &g_HudMask_CSMain_desc,
        &g_HudMask_CSPin_desc,
        &g_Interpolate_PSMain_desc,
        &g_Interpolate_SelectCS_desc,
        &g_Interpolate_MedianCS_desc,
        &g_Pyramid_DownCS_desc,
        &g_Pyramid_LumaCS_desc,
        &g_SceneCut_CountCS_desc,
        &g_SceneCut_DecideCS_desc
        };
        for (const fgsh::Desc* d : all) fgsh::Bytes(*d);
    }).detach();
}

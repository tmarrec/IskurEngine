// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/passes/FrameGenerationPass.h"

#include "common/Asserts.h"
#include "common/Log.h"
#include "common/MathUtils.h"
#include "renderer/core/Streamline.h"
#include "renderer/core/Texture.h"
#include "renderer/passes/GBuffer.h"

u32 FrameGenerationPass::GetPresentedFrames(const bool enabled, const u32 streamlineFrameIndex) const
{
    if (!Streamline::IsDLSSGAvailable() || !enabled || streamlineFrameIndex == 0)
    {
        return 1;
    }

    DLSS::FrameGenerationState fgState;
    DLSS::GetFrameGenerationState(fgState);
    return IE_Max(fgState.numFramesActuallyPresented, 1u);
}

void FrameGenerationPass::SubmitFrame(const ComPtr<ID3D12GraphicsCommandList7>& cmd, const FrameInput& input) const
{
    if (!Streamline::IsDLSSGAvailable())
    {
        return;
    }

    const bool enabled = input.enabled && input.streamlineFrameIndex > 0;

    DLSS::FrameGenerationTagDesc tagDesc;
    tagDesc.cmd = cmd.Get();
    tagDesc.streamlineFrameIndex = input.streamlineFrameIndex;
    tagDesc.valid = enabled;
    tagDesc.depth = input.depth.Get();
    tagDesc.motionVectors = input.gbuffer.motionVector.Get();
    tagDesc.hudlessColor = input.hudlessColor.Get();
    tagDesc.uiColorAndAlpha = input.uiColor.Get();
    tagDesc.depthFormat = input.depth.GetDesc().Format;
    tagDesc.motionVectorsFormat = input.gbuffer.motionVector.GetDesc().Format;
    tagDesc.hudlessFormat = input.hudlessColor.GetDesc().Format;
    tagDesc.uiFormat = input.uiColor.GetDesc().Format;
    tagDesc.depthState = input.depth.state;
    tagDesc.motionVectorsState = input.gbuffer.motionVector.state;
    tagDesc.hudlessState = input.hudlessColor.state;
    tagDesc.uiState = input.uiColor.state;
    tagDesc.renderWidth = input.renderSize.x;
    tagDesc.renderHeight = input.renderSize.y;
    tagDesc.outputWidth = input.presentSize.x;
    tagDesc.outputHeight = input.presentSize.y;
    DLSS::TagFrameGenerationInputs(tagDesc);

    DLSS::FrameGenerationOptionsDesc optionsDesc;
    optionsDesc.enabled = enabled;
    optionsDesc.renderWidth = input.renderSize.x;
    optionsDesc.renderHeight = input.renderSize.y;
    optionsDesc.outputWidth = input.presentSize.x;
    optionsDesc.outputHeight = input.presentSize.y;
    optionsDesc.backBufferFormat = input.backBuffer.GetDesc().Format;
    optionsDesc.depthFormat = input.depth.GetDesc().Format;
    optionsDesc.motionVectorsFormat = input.gbuffer.motionVector.GetDesc().Format;
    optionsDesc.hudlessFormat = input.hudlessColor.GetDesc().Format;
    optionsDesc.uiFormat = input.uiColor.GetDesc().Format;
    DLSS::SetFrameGenerationOptions(optionsDesc);

    ValidateRuntimeState(enabled, input.streamlineFrameIndex);
}

void FrameGenerationPass::ValidateRuntimeState(const bool enabled, const u32 streamlineFrameIndex)
{
    if (!enabled || streamlineFrameIndex == 0)
    {
        return;
    }

    DLSS::FrameGenerationState fgState;
    DLSS::GetFrameGenerationState(fgState);
    if (fgState.status != 0u)
    {
        IE_LogError("DLSS Frame Generation entered an invalid runtime state: {}", fgState.status);
        IE_Assert(false);
    }
}

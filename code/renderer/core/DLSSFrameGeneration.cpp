// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/core/DLSS.h"

#include "renderer/core/Constants.h"
#include "renderer/core/DLSSInternal.h"
#include "renderer/core/Streamline.h"

#include <sl_dlss_g.h>

namespace
{
void OnApiError(const sl::APIError& error)
{
    IE_LogError("DLSS Frame Generation present-thread API error: HRESULT 0x{:08X}", static_cast<u32>(error.hres));
    IE_Check(error.hres);
}
} // namespace

void DLSS::SetFrameGenerationFeatureLoaded(const bool loaded)
{
    Streamline::CheckResult(slSetFeatureLoaded(sl::kFeatureDLSS_G, loaded));
}

void DLSS::SetFrameGenerationOptions(const FrameGenerationOptionsDesc& desc)
{
    sl::DLSSGOptions options{};
    options.mode = desc.enabled ? sl::DLSSGMode::eOn : sl::DLSSGMode::eOff;
    options.numFramesToGenerate = 1;
    options.numBackBuffers = IE_Constants::frameInFlightCount;
    options.mvecDepthWidth = desc.renderWidth;
    options.mvecDepthHeight = desc.renderHeight;
    options.colorWidth = desc.outputWidth;
    options.colorHeight = desc.outputHeight;
    options.colorBufferFormat = static_cast<u32>(desc.backBufferFormat);
    options.mvecBufferFormat = static_cast<u32>(desc.motionVectorsFormat);
    options.depthBufferFormat = static_cast<u32>(desc.depthFormat);
    options.hudLessBufferFormat = static_cast<u32>(desc.hudlessFormat);
    options.uiBufferFormat = static_cast<u32>(desc.uiFormat);
    options.onErrorCallback = &OnApiError;
    Streamline::CheckResult(slDLSSGSetOptions(DLSSInternal::GetViewport(), options));
}

void DLSS::TagFrameGenerationInputs(const FrameGenerationTagDesc& desc)
{
    IE_Assert(desc.cmd != nullptr);
    sl::FrameToken& frame = DLSSInternal::GetFrameToken(desc.streamlineFrameIndex);
    const sl::ViewportHandle viewport = DLSSInternal::GetViewport();

    if (!desc.valid)
    {
        sl::ResourceTag nullTags[] = {
            sl::ResourceTag(nullptr, sl::kBufferTypeDepth, sl::ResourceLifecycle::eOnlyValidNow),
            sl::ResourceTag(nullptr, sl::kBufferTypeMotionVectors, sl::ResourceLifecycle::eOnlyValidNow),
            sl::ResourceTag(nullptr, sl::kBufferTypeHUDLessColor, sl::ResourceLifecycle::eOnlyValidNow),
            sl::ResourceTag(nullptr, sl::kBufferTypeUIColorAndAlpha, sl::ResourceLifecycle::eOnlyValidNow),
        };
        Streamline::CheckResult(slSetTagForFrame(frame, viewport, nullTags, std::size(nullTags), desc.cmd));
        return;
    }

    IE_Assert(desc.depth != nullptr);
    IE_Assert(desc.motionVectors != nullptr);
    IE_Assert(desc.hudlessColor != nullptr);
    IE_Assert(desc.uiColorAndAlpha != nullptr);

    const sl::Extent renderExtent = DLSSInternal::MakeExtent(desc.renderWidth, desc.renderHeight);
    const sl::Extent outputExtent = DLSSInternal::MakeExtent(desc.outputWidth, desc.outputHeight);
    sl::Resource depth = DLSSInternal::MakeTextureResource(desc.depth, desc.depthState, desc.depthFormat, desc.renderWidth, desc.renderHeight);
    sl::Resource motionVectors = DLSSInternal::MakeTextureResource(desc.motionVectors, desc.motionVectorsState, desc.motionVectorsFormat, desc.renderWidth, desc.renderHeight);
    sl::Resource hudlessColor = DLSSInternal::MakeTextureResource(desc.hudlessColor, desc.hudlessState, desc.hudlessFormat, desc.outputWidth, desc.outputHeight);
    sl::Resource uiColorAndAlpha = DLSSInternal::MakeTextureResource(desc.uiColorAndAlpha, desc.uiState, desc.uiFormat, desc.outputWidth, desc.outputHeight);

    sl::ResourceTag tags[] = {
        sl::ResourceTag(&depth, sl::kBufferTypeDepth, sl::ResourceLifecycle::eValidUntilPresent, &renderExtent),
        sl::ResourceTag(&motionVectors, sl::kBufferTypeMotionVectors, sl::ResourceLifecycle::eValidUntilPresent, &renderExtent),
        sl::ResourceTag(&hudlessColor, sl::kBufferTypeHUDLessColor, sl::ResourceLifecycle::eValidUntilPresent, &outputExtent),
        sl::ResourceTag(&uiColorAndAlpha, sl::kBufferTypeUIColorAndAlpha, sl::ResourceLifecycle::eValidUntilPresent, &outputExtent),
    };
    Streamline::CheckResult(slSetTagForFrame(frame, viewport, tags, std::size(tags), desc.cmd));
}

void DLSS::GetFrameGenerationState(FrameGenerationState& outState)
{
    sl::DLSSGState state;
    Streamline::CheckResult(slDLSSGGetState(DLSSInternal::GetViewport(), state, nullptr));
    outState.status = static_cast<u32>(state.status);
    outState.numFramesActuallyPresented = state.numFramesActuallyPresented;
}

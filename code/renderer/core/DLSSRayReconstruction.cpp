// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/core/DLSS.h"

#include "renderer/core/DLSSInternal.h"
#include "renderer/core/Streamline.h"

#include <sl_core_api.h>
#include <sl_dlss_d.h>
#include <sl_matrix_helpers.h>

namespace
{
sl::DLSSMode ToSlMode(const DLSS::Mode mode)
{
    switch (mode)
    {
    case DLSS::Mode::Balanced:
        return sl::DLSSMode::eBalanced;
    case DLSS::Mode::Performance:
        return sl::DLSSMode::eMaxPerformance;
    case DLSS::Mode::UltraPerformance:
        return sl::DLSSMode::eUltraPerformance;
    case DLSS::Mode::DLAA:
        return sl::DLSSMode::eDLAA;
    case DLSS::Mode::Quality:
    default:
        return sl::DLSSMode::eMaxQuality;
    }
}

void ApplyRecommendedPresets(sl::DLSSDOptions& options)
{
    options.dlaaPreset = sl::DLSSDPreset::ePresetD;
    options.qualityPreset = sl::DLSSDPreset::ePresetD;
    options.balancedPreset = sl::DLSSDPreset::ePresetD;
    options.performancePreset = sl::DLSSDPreset::ePresetD;
    options.ultraPerformancePreset = sl::DLSSDPreset::ePresetD;
    options.ultraQualityPreset = sl::DLSSDPreset::ePresetD;
}
} // namespace

void DLSS::VerifyLoaded()
{
    bool dlssLoaded = false;
    bool dlssRRLoaded = false;
    Streamline::CheckResult(slIsFeatureLoaded(sl::kFeatureDLSS, dlssLoaded));
    Streamline::CheckResult(slIsFeatureLoaded(sl::kFeatureDLSS_RR, dlssRRLoaded));
    IE_Assert(dlssLoaded && dlssRRLoaded);
}

void DLSS::GetOptimalSettings(const u32 outputWidth, const u32 outputHeight, const Mode mode, OptimalSettings& outSettings)
{
    sl::DLSSDOptions options{};
    ApplyRecommendedPresets(options);
    options.mode = ToSlMode(mode);
    options.outputWidth = outputWidth;
    options.outputHeight = outputHeight;
    options.colorBuffersHDR = sl::Boolean::eTrue;

    sl::DLSSDOptimalSettings settings;
    Streamline::CheckResult(slDLSSDGetOptimalSettings(options, settings));
    outSettings.renderWidth = settings.optimalRenderWidth;
    outSettings.renderHeight = settings.optimalRenderHeight;
}

void DLSS::Evaluate(const EvaluateDesc& desc)
{
    IE_Assert(desc.exposure != nullptr);
    IE_Assert(desc.diffuseAlbedo != nullptr);
    IE_Assert(desc.specularAlbedo != nullptr);
    IE_Assert(desc.normalRoughness != nullptr);
    IE_Assert(desc.specularHitDistance != nullptr);

    sl::FrameToken& frame = DLSSInternal::GetFrameToken(desc.streamlineFrameIndex);
    const sl::ViewportHandle viewport = DLSSInternal::GetViewport();

    sl::Resource colorIn = DLSSInternal::MakeTextureResource(desc.colorIn, desc.colorInState, desc.colorInFormat, desc.renderWidth, desc.renderHeight);
    sl::Resource colorOut = DLSSInternal::MakeTextureResource(desc.colorOut, desc.colorOutState, desc.colorOutFormat, desc.outputWidth, desc.outputHeight);
    sl::Resource depth = DLSSInternal::MakeTextureResource(desc.depth, desc.depthState, desc.depthFormat, desc.renderWidth, desc.renderHeight);
    sl::Resource motionVectors = DLSSInternal::MakeTextureResource(desc.motionVectors, desc.motionVectorsState, desc.motionVectorsFormat, desc.renderWidth, desc.renderHeight);
    sl::Resource exposure = DLSSInternal::MakeTextureResource(desc.exposure, desc.exposureState, desc.exposureFormat);
    sl::Resource diffuseAlbedo = DLSSInternal::MakeTextureResource(desc.diffuseAlbedo, desc.diffuseAlbedoState, desc.diffuseAlbedoFormat, desc.renderWidth, desc.renderHeight);
    sl::Resource specularAlbedo = DLSSInternal::MakeTextureResource(desc.specularAlbedo, desc.specularAlbedoState, desc.specularAlbedoFormat, desc.renderWidth, desc.renderHeight);
    sl::Resource normalRoughness = DLSSInternal::MakeTextureResource(desc.normalRoughness, desc.normalRoughnessState, desc.normalRoughnessFormat, desc.renderWidth, desc.renderHeight);
    sl::Resource specularHitDistance = DLSSInternal::MakeTextureResource(desc.specularHitDistance, desc.specularHitDistanceState, desc.specularHitDistanceFormat, desc.renderWidth, desc.renderHeight);

    const sl::Extent renderExtent = DLSSInternal::MakeExtent(desc.renderWidth, desc.renderHeight);
    const sl::Extent outputExtent = DLSSInternal::MakeExtent(desc.outputWidth, desc.outputHeight);
    const sl::Extent exposureExtent = DLSSInternal::MakeExtent(exposure.width, exposure.height);

    sl::ResourceTag persistentTags[] = {
        sl::ResourceTag(&depth, sl::kBufferTypeDepth, sl::ResourceLifecycle::eValidUntilPresent, &renderExtent),
    };
    Streamline::CheckResult(slSetTagForFrame(frame, viewport, persistentTags, std::size(persistentTags), desc.cmd));

    sl::ResourceTag colorInTag(&colorIn, sl::kBufferTypeScalingInputColor, sl::ResourceLifecycle::eOnlyValidNow, &renderExtent);
    sl::ResourceTag colorOutTag(&colorOut, sl::kBufferTypeScalingOutputColor, sl::ResourceLifecycle::eOnlyValidNow, &outputExtent);
    sl::ResourceTag motionVectorsTag(&motionVectors, sl::kBufferTypeMotionVectors, sl::ResourceLifecycle::eOnlyValidNow, &renderExtent);
    sl::ResourceTag exposureTag(&exposure, sl::kBufferTypeExposure, sl::ResourceLifecycle::eOnlyValidNow, &exposureExtent);
    sl::ResourceTag diffuseAlbedoTag(&diffuseAlbedo, sl::kBufferTypeAlbedo, sl::ResourceLifecycle::eOnlyValidNow, &renderExtent);
    sl::ResourceTag specularAlbedoTag(&specularAlbedo, sl::kBufferTypeSpecularAlbedo, sl::ResourceLifecycle::eOnlyValidNow, &renderExtent);
    sl::ResourceTag normalRoughnessTag(&normalRoughness, sl::kBufferTypeNormalRoughness, sl::ResourceLifecycle::eOnlyValidNow, &renderExtent);
    sl::ResourceTag specularHitDistanceTag(&specularHitDistance, sl::kBufferTypeSpecularHitDistance, sl::ResourceLifecycle::eOnlyValidNow, &renderExtent);

    sl::DLSSDOptions options{};
    ApplyRecommendedPresets(options);
    options.mode = ToSlMode(desc.mode);
    options.outputWidth = desc.outputWidth;
    options.outputHeight = desc.outputHeight;
    options.colorBuffersHDR = sl::Boolean::eTrue;
    options.normalRoughnessMode = sl::DLSSDNormalRoughnessMode::ePacked;
    options.alphaUpscalingEnabled = sl::Boolean::eFalse;
    options.cameraViewToWorld = DLSSInternal::ToSl(desc.invView);
    sl::matrixFullInvert(options.worldToCameraView, options.cameraViewToWorld);
    Streamline::CheckResult(slDLSSDSetOptions(viewport, options));

    const sl::BaseStructure* inputs[] = {
        &viewport, &colorInTag, &colorOutTag, &motionVectorsTag, &exposureTag, &diffuseAlbedoTag, &specularAlbedoTag, &normalRoughnessTag, &specularHitDistanceTag,
    };
    Streamline::CheckResult(slEvaluateFeature(sl::kFeatureDLSS_RR, frame, inputs, std::size(inputs), desc.cmd));
}

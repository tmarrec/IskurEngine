// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/core/DLSS.h"

#include <sl.h>
#include <sl_matrix_helpers.h>

#include "renderer/core/DLSSInternal.h"
#include "renderer/core/Streamline.h"

namespace
{
constexpr f32 kFiniteStreamlineCameraFar = 1000000.0f;

f32 SanitizeCameraFar(const f32 cameraFar)
{
    if (!IE_IsFinite(cameraFar) || cameraFar >= (sl::INVALID_FLOAT * 0.5f))
    {
        return kFiniteStreamlineCameraFar;
    }
    return cameraFar;
}

} // namespace

void DLSS::SubmitCommonConstants(const CommonConstantsInput& input)
{
    const Camera::FrameData& cameraFrameData = input.cameraFrameData;

    CommonConstantsDesc desc;
    desc.streamlineFrameIndex = input.streamlineFrameIndex;
    desc.projectionNoJitter = cameraFrameData.projectionNoJitter;
    desc.prevProjectionNoJitter = cameraFrameData.prevProjectionNoJitter;
    desc.invView = cameraFrameData.invView;
    desc.prevView = cameraFrameData.prevView;
    desc.cameraPos = cameraFrameData.position;
    desc.cameraFov = input.cameraFov;
    desc.cameraAspect = input.cameraAspect;
    desc.cameraNear = cameraFrameData.znearfar.x;
    desc.cameraFar = cameraFrameData.znearfar.y;
    desc.jitterOffsetX = input.jitterOffsetX;
    desc.jitterOffsetY = input.jitterOffsetY;
    desc.reset = input.reset;
    SetCommonConstants(desc);
}

void DLSS::SetCommonConstants(const CommonConstantsDesc& desc)
{
    sl::Constants constants{};
    // cameraViewToClip must be projection-only (view-space -> clip-space), without jitter.
    constants.cameraViewToClip = DLSSInternal::ToSl(desc.projectionNoJitter);
    sl::matrixFullInvert(constants.clipToCameraView, constants.cameraViewToClip);

    // Avoid deriving current->previous clip transforms from a full VP inverse.
    // Streamline provides a precision-safe helper for camera motion.
    sl::float4x4 prevCameraToWorld;
    sl::matrixFullInvert(prevCameraToWorld, DLSSInternal::ToSl(desc.prevView));
    sl::float4x4 cameraToPrevCamera;
    sl::calcCameraToPrevCamera(cameraToPrevCamera, DLSSInternal::ToSl(desc.invView), prevCameraToWorld);
    sl::float4x4 clipToPrevCameraView;
    sl::matrixMul(clipToPrevCameraView, constants.clipToCameraView, cameraToPrevCamera);
    sl::matrixMul(constants.clipToPrevClip, clipToPrevCameraView, DLSSInternal::ToSl(desc.prevProjectionNoJitter));
    sl::matrixFullInvert(constants.prevClipToClip, constants.clipToPrevClip);

    constants.clipToLensClip = sl::float4x4{
        sl::float4(1, 0, 0, 0),
        sl::float4(0, 1, 0, 0),
        sl::float4(0, 0, 1, 0),
        sl::float4(0, 0, 0, 1),
    };
    constants.jitterOffset = sl::float2(desc.jitterOffsetX, desc.jitterOffsetY);
    constants.mvecScale = sl::float2(1.0f, 1.0f);
    constants.cameraPinholeOffset = sl::float2(0.0f, 0.0f);
    constants.cameraPos = sl::float3(desc.cameraPos.x, desc.cameraPos.y, desc.cameraPos.z);
    constants.cameraRight = sl::float3(desc.invView._11, desc.invView._12, desc.invView._13);
    constants.cameraUp = sl::float3(desc.invView._21, desc.invView._22, desc.invView._23);
    constants.cameraFwd = sl::float3(desc.invView._31, desc.invView._32, desc.invView._33);

    IE_Assert(IE_IsFinite(desc.cameraNear));
    IE_Assert(desc.cameraNear < SanitizeCameraFar(desc.cameraFar));

    constants.cameraNear = desc.cameraNear;
    constants.cameraFar = SanitizeCameraFar(desc.cameraFar);
    constants.cameraFOV = desc.cameraFov;
    constants.cameraAspectRatio = desc.cameraAspect;
    constants.depthInverted = sl::Boolean::eTrue;
    constants.cameraMotionIncluded = sl::Boolean::eTrue;
    constants.motionVectors3D = sl::Boolean::eFalse;
    constants.motionVectorsDilated = sl::Boolean::eFalse;
    constants.motionVectorsJittered = sl::Boolean::eFalse;
    constants.orthographicProjection = sl::Boolean::eFalse;
    constants.reset = desc.reset ? sl::Boolean::eTrue : sl::Boolean::eFalse;
    Streamline::CheckResult(slSetConstants(constants, DLSSInternal::GetFrameToken(desc.streamlineFrameIndex), DLSSInternal::GetViewport()));
}

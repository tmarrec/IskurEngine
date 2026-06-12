// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include <dxgi1_6.h>

#include "renderer/core/Buffer.h"
#include "renderer/core/Constants.h"
#include "renderer/core/Timings.h"

class BindlessHeaps;
struct RenderTarget;
struct Texture;
class Window;

class RenderDevice
{
  public:
    struct PerFrameData
    {
        ComPtr<ID3D12CommandAllocator> commandAllocator;
        ComPtr<ID3D12GraphicsCommandList7> cmd;

        ComPtr<ID3D12Fence> frameFence;
        u64 frameFenceValue = 0;
        HANDLE fenceEvent = nullptr;

        GpuTimers gpuTimers;
    };

    struct UploadTemp
    {
        ComPtr<ID3D12Resource> resource;
        ComPtr<D3D12MA::Allocation> allocation;
    };

    struct Texture2DCreateDesc
    {
        XMUINT2 size = {1, 1};
        DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
        D3D12_RESOURCE_FLAGS resourceFlags = D3D12_RESOURCE_FLAG_NONE;
        D3D12_RESOURCE_STATES initialState = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
        bool createSRV = true;
        bool createUAV = false;
        std::wstring name = L"Texture2D";
        const D3D12_CLEAR_VALUE* clearValue = nullptr;

        template <typename... Args> void SetNamef(const wchar_t* format, Args... args)
        {
            name = FormatGpuResourceName(format, args...);
        }
    };

    struct RenderTarget2DCreateDesc
    {
        XMUINT2 size = {1, 1};
        DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
        D3D12_CPU_DESCRIPTOR_HANDLE rtv = {};
        D3D12_RESOURCE_STATES initialState = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
        bool createSRV = true;
        std::wstring name = L"RenderTarget2D";
        const FLOAT* clearColor = nullptr;

        template <typename... Args> void SetNamef(const wchar_t* format, Args... args)
        {
            name = FormatGpuResourceName(format, args...);
        }
    };

    void Init(const Window& window, const XMUINT2& presentSize);
    void Terminate();

    SharedPtr<Buffer> CreateBuffer(BindlessHeaps& bindlessHeaps, ID3D12GraphicsCommandList7* cmd, const BufferCreateDesc& createDesc);
    void SetBufferData(const ComPtr<ID3D12GraphicsCommandList7>& cmd, const SharedPtr<Buffer>& dst, const void* data, u32 sizeInBytes, u32 offsetInBytes = 0);
    void CreateTexture2D(BindlessHeaps& bindlessHeaps, Texture& outTexture, const Texture2DCreateDesc& createDesc);
    void CreateRenderTarget2D(BindlessHeaps& bindlessHeaps, RenderTarget& outTarget, const RenderTarget2DCreateDesc& createDesc);

    void CreateGPUTimers(TimingState& timingState);
    void WaitForGpuIdle();
    void WaitForFrame(PerFrameData& frameData);
    void ExecuteCommandList(const ComPtr<ID3D12GraphicsCommandList7>& cmd);
    void ExecuteAndSignal(PerFrameData& frameData, const ComPtr<ID3D12GraphicsCommandList7>& cmd);
    void ExecuteFrame(const PerFrameData& frameData, const ComPtr<ID3D12GraphicsCommandList7>& cmd, u32 streamlineFrameIndex);
    void TrackUpload(UploadTemp&& upload);
    void ClearTrackedUploads(u32 frameInFlightIdx);
    void ClearAllTrackedUploads();

    u32 GetCurrentBackBufferIndex() const;
    PerFrameData& GetCurrentFrameData();
    Array<PerFrameData, IE_Constants::frameInFlightCount>& GetAllFrameData();

    const ComPtr<ID3D12Device14>& GetDevice() const;
    const ComPtr<D3D12MA::Allocator>& GetAllocator() const;
    const ComPtr<ID3D12CommandQueue>& GetCommandQueue() const;
    const ComPtr<IDXGISwapChain4>& GetSwapchain() const;

  private:
    static void WaitOnFence(const ComPtr<ID3D12Fence>& fence, u64& fenceValue, HANDLE fenceEvent);

    void CreateDevice();
    void CreateAllocator();
    void CreateCommandQueue();
    void CreateSwapchain(const Window& window, const XMUINT2& presentSize);
    void CreateFrameSynchronizationFences();
    void CreateCommands();

    ComPtr<ID3D12Device14> m_Device;
    ComPtr<ID3D12Device14> m_DeviceProxy;
    ComPtr<ID3D12Debug> m_Debug;
    ComPtr<IDXGIFactory6> m_DxgiFactory;
    ComPtr<IDXGIFactory6> m_DxgiFactoryProxy;
    ComPtr<D3D12MA::Allocator> m_Allocator;
    ComPtr<IDXGIAdapter1> m_Adapter;
    ComPtr<ID3D12CommandQueue> m_CommandQueue;
    ComPtr<IDXGISwapChain4> m_Swapchain;

    Array<PerFrameData, IE_Constants::frameInFlightCount> m_AllFrameData{};
    Array<Vector<UploadTemp>, IE_Constants::frameInFlightCount> m_InFlightUploads{};
};

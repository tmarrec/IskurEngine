// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/ui/ImGuiBackend.h"

#include <imgui.h>
#include <imgui_impl_dx12.h>
#include <imgui_impl_win32.h>
#include <unordered_map>

namespace
{
constexpr u32 kTotalSrvDescriptors = 512;
constexpr u32 kDebugSrvReserve = 128;

struct DescriptorAllocator
{
    D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
    D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
    u32 next = 0;
    u32 capacity = 0;
    u32 increment = 0;
};

ID3D12DescriptorHeap* gSrvHeap = nullptr;
DescriptorAllocator gAllocator;
u32 gDebugSrvCount = 0;
Vector<u32> gFreeSrvIndices;
std::unordered_map<ID3D12Resource*, D3D12_GPU_DESCRIPTOR_HANDLE> gDebugSrvCache;

D3D12_CPU_DESCRIPTOR_HANDLE GetCpuHandle(const u32 index)
{
    D3D12_CPU_DESCRIPTOR_HANDLE handle;
    handle.ptr = gAllocator.cpu.ptr + static_cast<size_t>(index) * gAllocator.increment;
    return handle;
}

D3D12_GPU_DESCRIPTOR_HANDLE GetGpuHandle(const u32 index)
{
    D3D12_GPU_DESCRIPTOR_HANDLE handle;
    handle.ptr = gAllocator.gpu.ptr + static_cast<size_t>(index) * gAllocator.increment;
    return handle;
}

u32 GetHandleIndex(const D3D12_CPU_DESCRIPTOR_HANDLE handle)
{
    IM_ASSERT(gAllocator.increment > 0 && handle.ptr >= gAllocator.cpu.ptr);
    const size_t byteOffset = handle.ptr - gAllocator.cpu.ptr;
    IM_ASSERT((byteOffset % gAllocator.increment) == 0);
    return static_cast<u32>(byteOffset / gAllocator.increment);
}
} // namespace

void ImGuiBackend::Initialize(const ImGui_InitParams& params)
{
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.Colors[ImGuiCol_WindowBg].w = 1.0f;
    style.Colors[ImGuiCol_ChildBg].w = 1.0f;
    style.Colors[ImGuiCol_PopupBg].w = 1.0f;
    style.Colors[ImGuiCol_TitleBg].w = 1.0f;
    style.Colors[ImGuiCol_TitleBgActive].w = 1.0f;
    style.Colors[ImGuiCol_MenuBarBg].w = 1.0f;

    if (params.fontPath && params.fontPath[0])
    {
        ImGuiIO& io = ImGui::GetIO();
        io.Fonts->Clear();
        ImFont* font = io.Fonts->AddFontFromFileTTF(params.fontPath, params.fontSize);
        IM_ASSERT(font);
        io.FontDefault = font;
    }

    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGui_ImplWin32_Init(params.hwnd);

    D3D12_DESCRIPTOR_HEAP_DESC descriptorHeapDesc{};
    descriptorHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    descriptorHeapDesc.NumDescriptors = kTotalSrvDescriptors;
    descriptorHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    IE_Check(params.device->CreateDescriptorHeap(&descriptorHeapDesc, IID_PPV_ARGS(&gSrvHeap)));

    IM_ASSERT(descriptorHeapDesc.NumDescriptors > kDebugSrvReserve);
    gAllocator.cpu = gSrvHeap->GetCPUDescriptorHandleForHeapStart();
    gAllocator.gpu = gSrvHeap->GetGPUDescriptorHandleForHeapStart();
    gAllocator.capacity = descriptorHeapDesc.NumDescriptors - kDebugSrvReserve;
    gAllocator.increment = params.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    gFreeSrvIndices.clear();

    ImGui_ImplDX12_InitInfo initInfo{};
    initInfo.Device = params.device;
    initInfo.CommandQueue = params.queue;
    initInfo.NumFramesInFlight = IE_Constants::frameInFlightCount;
    initInfo.RTVFormat = params.rtvFormat;
    initInfo.DSVFormat = DXGI_FORMAT_UNKNOWN;
    initInfo.SrvDescriptorHeap = gSrvHeap;
    initInfo.SrvDescriptorAllocFn = [](ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE* outCpu, D3D12_GPU_DESCRIPTOR_HANDLE* outGpu) {
        u32 index = 0;
        if (!gFreeSrvIndices.empty())
        {
            index = gFreeSrvIndices.back();
            gFreeSrvIndices.pop_back();
        }
        else
        {
            IM_ASSERT(gAllocator.next < gAllocator.capacity);
            index = gAllocator.next;
            gAllocator.next++;
        }

        *outCpu = GetCpuHandle(index);
        *outGpu = GetGpuHandle(index);
    };
    initInfo.SrvDescriptorFreeFn = [](ImGui_ImplDX12_InitInfo*, const D3D12_CPU_DESCRIPTOR_HANDLE cpu, D3D12_GPU_DESCRIPTOR_HANDLE) {
        if (cpu.ptr == 0)
        {
            return;
        }

        const u32 index = GetHandleIndex(cpu);
        IM_ASSERT(index < gAllocator.capacity);
        gFreeSrvIndices.push_back(index);
    };
    ImGui_ImplDX12_Init(&initInfo);
    ImGui_ImplDX12_CreateDeviceObjects();
}

void ImGuiBackend::Shutdown()
{
    ImGui_ImplDX12_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    if (gSrvHeap)
    {
        gSrvHeap->Release();
        gSrvHeap = nullptr;
    }
    gAllocator = {};
    gDebugSrvCount = 0;
    gFreeSrvIndices.clear();
    gDebugSrvCache.clear();
}

void ImGuiBackend::NewFrame()
{
    ImGui_ImplDX12_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
}

void ImGuiBackend::ResetDebugTextureCache()
{
    gDebugSrvCache.clear();
    gDebugSrvCount = 0;
}

D3D12_GPU_DESCRIPTOR_HANDLE ImGuiBackend::GetDebugTextureSrv(ID3D12GraphicsCommandList* commandList, ID3D12Resource* resource)
{
    const auto cached = gDebugSrvCache.find(resource);
    if (cached != gDebugSrvCache.end())
    {
        return cached->second;
    }

    if (gDebugSrvCount >= kDebugSrvReserve)
    {
        return D3D12_GPU_DESCRIPTOR_HANDLE{};
    }

    const u32 debugIndex = kTotalSrvDescriptors - 1 - gDebugSrvCount;
    const D3D12_CPU_DESCRIPTOR_HANDLE cpu = GetCpuHandle(debugIndex);
    const D3D12_GPU_DESCRIPTOR_HANDLE gpu = GetGpuHandle(debugIndex);
    gDebugSrvCount++;

    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    DXGI_FORMAT viewFormat = resource->GetDesc().Format;
    if (viewFormat == DXGI_FORMAT_R32_TYPELESS)
    {
        viewFormat = DXGI_FORMAT_R32_FLOAT;
    }
    if (viewFormat == DXGI_FORMAT_R16_TYPELESS)
    {
        viewFormat = DXGI_FORMAT_R16_UNORM;
    }
    srv.Format = viewFormat;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2D.MipLevels = 1;

    ID3D12Device* device = nullptr;
    IE_Check(commandList->GetDevice(IID_PPV_ARGS(&device)));
    device->CreateShaderResourceView(resource, &srv, cpu);
    device->Release();

    gDebugSrvCache.emplace(resource, gpu);
    return gpu;
}

void ImGuiBackend::Render(ID3D12GraphicsCommandList* commandList, const D3D12_CPU_DESCRIPTOR_HANDLE renderTarget)
{
    ImGui::Render();
    commandList->OMSetRenderTargets(1, &renderTarget, FALSE, nullptr);

    ID3D12DescriptorHeap* heaps[] = {gSrvHeap};
    commandList->SetDescriptorHeaps(1, heaps);
    ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), commandList);
}

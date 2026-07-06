# Iskur Engine
# Copyright (c) 2025-2026 Tristan Marrec
# SPDX-License-Identifier: MIT

# Third-party root
set(THIRD_PARTY_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party")
set(AGILITY_INCLUDE_DIR "${THIRD_PARTY_ROOT}/Agility-1.619.4/build/native/include")

function(require_third_party_file path)
  if (NOT EXISTS "${path}")
    message(FATAL_ERROR "Third-party dependencies are missing. Run scripts/setup.bat first.")
  endif()
endfunction()

# DXC (DirectX Shader Compiler)
set(DXC_SDK_ROOT "${THIRD_PARTY_ROOT}/dxc_2026_05_27")
set(DXC_BIN_DIR "${DXC_SDK_ROOT}/bin/x64")
require_third_party_file("${DXC_SDK_ROOT}/lib/x64/dxcompiler.lib")
require_third_party_file("${AGILITY_INCLUDE_DIR}/d3d12.h")

add_library(dxcompiler STATIC IMPORTED)
set_target_properties(dxcompiler PROPERTIES
  IMPORTED_LOCATION "${DXC_SDK_ROOT}/lib/x64/dxcompiler.lib"
  INTERFACE_INCLUDE_DIRECTORIES "${DXC_SDK_ROOT}/inc"
)
set(DIRECTX_DXC_PATH "${DXC_BIN_DIR}")

# Open-source dependencies used by the engine target.
set(ENGINE_OPEN_SOURCE_DEPENDENCIES
  D3D12MemoryAllocator-3.2.0
  DirectXTex-may2026
)
foreach(dep IN LISTS ENGINE_OPEN_SOURCE_DEPENDENCIES)
  require_third_party_file("${THIRD_PARTY_ROOT}/${dep}/CMakeLists.txt")
  add_subdirectory("${THIRD_PARTY_ROOT}/${dep}" EXCLUDE_FROM_ALL)
endforeach()

# Open-source dependencies used by the scene packer target.
set(PACKER_OPEN_SOURCE_DEPENDENCIES
  meshoptimizer-1.2
  fastgltf-0.9.0
)
foreach(dep IN LISTS PACKER_OPEN_SOURCE_DEPENDENCIES)
  require_third_party_file("${THIRD_PARTY_ROOT}/${dep}/CMakeLists.txt")
  add_subdirectory("${THIRD_PARTY_ROOT}/${dep}" EXCLUDE_FROM_ALL)
endforeach()

# ImGui
set(IMGUI_DIR "${THIRD_PARTY_ROOT}/imgui-1.92.8")
require_third_party_file("${IMGUI_DIR}/imgui.cpp")
add_library(imgui STATIC
  ${IMGUI_DIR}/imgui.cpp
  ${IMGUI_DIR}/imgui_draw.cpp
  ${IMGUI_DIR}/imgui_tables.cpp
  ${IMGUI_DIR}/imgui_widgets.cpp
  ${IMGUI_DIR}/backends/imgui_impl_dx12.cpp
  ${IMGUI_DIR}/backends/imgui_impl_win32.cpp
)
target_include_directories(imgui PUBLIC "${IMGUI_DIR}" "${IMGUI_DIR}/backends")

require_third_party_file("${THIRD_PARTY_ROOT}/MikkTSpace/mikktspace.c")
require_third_party_file("${THIRD_PARTY_ROOT}/MikkTSpace/mikktspace.h")
add_library(mikktspace STATIC "${THIRD_PARTY_ROOT}/MikkTSpace/mikktspace.c")
target_include_directories(mikktspace PUBLIC "${THIRD_PARTY_ROOT}/MikkTSpace")

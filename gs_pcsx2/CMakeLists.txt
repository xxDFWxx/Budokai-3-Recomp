# pcsx2gs: PCSX2's GS (hardware renderer, OpenGL only) built as a static library for the Budokai 3 recomp.
# PCSX2 sources come from a checkout made at setup time (PCSX2_SRC, default ../work/pcsx2-gs); only our shim
# and bridge live in this folder. GPL-3.0+ (PCSX2) inside a GPL-3.0 program (PS2Recomp).
cmake_minimum_required(VERSION 3.20)
project(pcsx2gs CXX C)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT PCSX2_SRC)
  set(PCSX2_SRC ${CMAKE_CURRENT_LIST_DIR}/../work/pcsx2-gs)
endif()
set(P ${PCSX2_SRC})

find_package(PkgConfig REQUIRED)
pkg_check_modules(PNG REQUIRED IMPORTED_TARGET libpng)
pkg_check_modules(ZSTD REQUIRED IMPORTED_TARGET libzstd)
pkg_check_modules(EGL REQUIRED IMPORTED_TARGET egl)
pkg_check_modules(XXHASH REQUIRED IMPORTED_TARGET libxxhash)
pkg_check_modules(WEBP REQUIRED IMPORTED_TARGET libwebp)
find_package(JPEG REQUIRED)

add_library(pcsx2gs_fmt STATIC ${P}/3rdparty/fmt/src/format.cc ${P}/3rdparty/fmt/src/os.cc)
target_include_directories(pcsx2gs_fmt PUBLIC ${P}/3rdparty/fmt/include)

add_library(pcsx2gs_glad STATIC ${P}/3rdparty/glad/src/gl.c ${P}/3rdparty/glad/src/egl.c)
target_include_directories(pcsx2gs_glad PUBLIC ${P}/3rdparty/glad/include)

file(GLOB IMGUI_SRC ${P}/3rdparty/imgui/src/*.cpp)
add_library(pcsx2gs_imgui STATIC ${IMGUI_SRC})
target_include_directories(pcsx2gs_imgui PUBLIC ${P}/3rdparty/imgui/include)
pkg_check_modules(FREETYPE REQUIRED IMPORTED_TARGET freetype2)
target_link_libraries(pcsx2gs_imgui PUBLIC PkgConfig::FREETYPE)

set(GS ${P}/pcsx2/GS)
set(COMMON_SRC
  Assertions.cpp AlignedMalloc.cpp Console.cpp Error.cpp FileSystem.cpp ProgressCallback.cpp
  SmallString.cpp StringUtil.cpp Timer.cpp DynamicLibrary.cpp MemorySettingsInterface.cpp
  Perf.cpp SettingsWrapper.cpp Semaphore.cpp WindowInfo.cpp TextureDecompress.cpp ReadbackSpinManager.cpp
  MD5Digest.cpp Image.cpp FastJmp.cpp)
list(TRANSFORM COMMON_SRC PREPEND ${P}/common/)
set(LNX_SRC ${P}/common/Linux/LnxHostSys.cpp ${P}/common/Linux/LnxThreads.cpp)
list(APPEND COMMON_SRC ${LNX_SRC})

set(GS_SRC
  GS.cpp GSClut.cpp GSDrawingContext.cpp GSDrawingEnvironment.cpp GSLocalMemory.cpp GSPerfMon.cpp GSPng.cpp
  GSRingHeap.cpp GSState.cpp GSTables.cpp GSUtil.cpp GSVector.cpp
  GSBlock.cpp GSLocalMemoryMultiISA.cpp GSXXH.cpp
  Renderers/Common/GSDevice.cpp Renderers/Common/GSDirtyRect.cpp Renderers/Common/GSFunctionMap.cpp
  Renderers/Common/GSRenderer.cpp Renderers/Common/GSTexture.cpp Renderers/Common/GSVertexTrace.cpp
  Renderers/Common/GSVertexTraceFMM.cpp
  Renderers/Null/GSRendererNull.cpp
  Renderers/HW/GSHwHack.cpp Renderers/HW/GSRendererHW.cpp Renderers/HW/GSTextureCache.cpp
  Renderers/HW/GSRendererHWMultiISA.cpp
  Renderers/HW/GSTextureReplacements.cpp Renderers/HW/GSTextureReplacementLoaders.cpp
  Renderers/SW/GSDrawScanline.cpp Renderers/SW/GSRasterizer.cpp Renderers/SW/GSRendererSW.cpp Renderers/SW/GSTextureCacheSW.cpp
  Renderers/SW/GSDrawScanlineCodeGenerator.all.cpp Renderers/SW/GSSetupPrimCodeGenerator.all.cpp
  Renderers/OpenGL/GLContextEGL.cpp Renderers/OpenGL/GLProgram.cpp
  Renderers/OpenGL/GLShaderCache.cpp Renderers/OpenGL/GLState.cpp Renderers/OpenGL/GLStreamBuffer.cpp
  Renderers/OpenGL/GSDeviceOGL.cpp Renderers/OpenGL/GSTextureOGL.cpp)
list(TRANSFORM GS_SRC PREPEND ${GS}/)
file(GLOB SHIM_SRC ${CMAKE_CURRENT_LIST_DIR}/shim/*.cpp)

add_library(pcsx2gs STATIC ${COMMON_SRC} ${GS_SRC} ${P}/pcsx2/Pcsx2Config.cpp ${P}/pcsx2/SourceLog.cpp ${SHIM_SRC})
target_include_directories(pcsx2gs PRIVATE ${P} ${P}/pcsx2 ${P}/3rdparty/simpleini/include ${P}/3rdparty/fast_float/include ${P}/3rdparty/include ${P}/3rdparty/xbyak
  ${CMAKE_CURRENT_LIST_DIR}/shim/include)
target_compile_definitions(pcsx2gs PRIVATE _M_X86=1 ENABLE_OPENGL PCSX2_CORE)
# The Deck's CPU (Zen 2) has AVX2; PCSX2 builds GS per ISA, we build it once for AVX2.
target_compile_options(pcsx2gs PRIVATE -O2 -mavx2 -mfma -mbmi2 -mf16c -include ${P}/pcsx2/PrecompiledHeader.h
  -Wno-deprecated-declarations -fno-strict-aliasing)
target_link_libraries(pcsx2gs PRIVATE pcsx2gs_fmt pcsx2gs_glad pcsx2gs_imgui PkgConfig::PNG PkgConfig::ZSTD PkgConfig::EGL
  PkgConfig::XXHASH PkgConfig::WEBP JPEG::JPEG dl pthread)

target_sources(pcsx2gs PRIVATE ${CMAKE_CURRENT_LIST_DIR}/bridge/pcsx2gs_bridge.cpp
    ${CMAKE_CURRENT_LIST_DIR}/bridge/gs_options.cpp ${CMAKE_CURRENT_LIST_DIR}/bridge/gs_options_pcsx2.cpp)
# raylib has its own glad with the same symbol names: rename ours (see rename_glad.sh).
add_custom_command(TARGET pcsx2gs POST_BUILD
  COMMAND ${CMAKE_CURRENT_LIST_DIR}/rename_glad.sh $<TARGET_FILE:pcsx2gs_glad> $<TARGET_FILE:pcsx2gs>
  VERBATIM)
target_include_directories(pcsx2gs PUBLIC ${CMAKE_CURRENT_LIST_DIR}/bridge)
add_executable(gs_selftest EXCLUDE_FROM_ALL test/gs_selftest.cpp)
target_link_libraries(gs_selftest PRIVATE pcsx2gs)
add_executable(gs_splittest EXCLUDE_FROM_ALL test/gs_splittest.cpp)
target_link_libraries(gs_splittest PRIVATE pcsx2gs)
add_executable(gs_texpacktest EXCLUDE_FROM_ALL test/gs_texpacktest.cpp)
target_link_libraries(gs_texpacktest PRIVATE pcsx2gs)

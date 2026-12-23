// Budokai 3 recomp: stand-ins for the parts of PCSX2 that its GS calls but that this program does not have
// (VM manager, OSD/ImGui front end, capture, dumps, pads, memory cards, USB, texture replacements, page faults).
// Our own code; the declarations come from the PCSX2 headers so the signatures match exactly.
#include "common/Console.h"
#include "common/HostSys.h"
#include "common/Threading.h"
#include "common/Image.h"
#include "Config.h"
#include "Host.h"
#include "Host/AudioStream.h"
#include "VMManager.h"
#include "MTGS.h"
#include "PerformanceMetrics.h"
#include "GSDumpReplayer.h"
#include "Counters.h"
#include "DebugTools/Debug.h"
#include "ImGui/ImGuiManager.h"
#include "ImGui/FullscreenUI.h"
#include "SIO/Memcard/MemoryCardFile.h"
#include "SIO/Pad/Pad.h"
#include "USB/USB.h"
#include "GS/GSCapture.h"
#include "GS/GSDump.h"
#include "GS/MultiISA.h"
#include "GS/GSXXH.h"
#include "common/CrashHandler.h"
#include <csignal>
#include "GS/Renderers/HW/GSTextureReplacements.h"
#include <cstdarg>
#include <sys/mman.h>
#include "Memory.h"
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <thread>

// ---- CPU features and the XXH3 dispatch (MultiISA.cpp needs cpuinfo; we build once for AVX2) ----
const ProcessorFeatures g_cpu = {ProcessorFeatures::VectorISA::AVX2, true, true, false};
u64 (&MultiISAFunctions::GSXXH3_64_Long)(const void* data, size_t len) = isa_native::GSXXH3_64_Long;
u32 (&MultiISAFunctions::GSXXH3_64_Update)(void* state, const void* data, size_t len) = isa_native::GSXXH3_64_Update;
u64 (&MultiISAFunctions::GSXXH3_64_Digest)(void* state) = isa_native::GSXXH3_64_Digest;

// ---- timing (LnxMisc.cpp needs dbus) ----
u64 GetTickFrequency() { return 1000000000ull; }
u64 GetCPUTicks()
{
	timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return static_cast<u64>(ts.tv_sec) * 1000000000ull + static_cast<u64>(ts.tv_nsec);
}
const u32 SPIN_TIME_NS = 1;
u32 ShortSpin() { return 1; }
void Threading::SleepUntil(u64 ticks)
{
	const u64 now = GetCPUTicks();
	if (ticks > now)
	{
		timespec ts{static_cast<time_t>((ticks - now) / 1000000000ull), static_cast<long>((ticks - now) % 1000000000ull)};
		nanosleep(&ts, nullptr);
	}
}

[[noreturn]] void AbortWithMessage(const char* msg)
{
	std::fprintf(stderr, "[pcsx2gs] abort: %s\n", msg ? msg : "");
	std::abort();
}

// ---- crash/page-fault handlers (no recompilers here) ----
void CrashHandler::CrashSignalHandler(int, siginfo_t*, void*) {}
PageFaultHandler::HandlerResult PageFaultHandler::HandlePageFault(void*, void*, bool) { return HandlerResult::ExecuteNextHandler; }
// Code memory for the software renderer's JIT (GSCodeReserve asks for HostMemoryMap::SWrec*). Only that part of
// PCSX2's code area is provided. Placed within +-2 GB of this binary, as PCSX2 does, so generated code can reach
// globals and functions with 32-bit relative addresses.
static u8* SwRecArea()
{
	static u8* base = [] {
		const uintptr_t here = reinterpret_cast<uintptr_t>(&SwRecArea) & ~static_cast<uintptr_t>(0xFFFFF);
		const size_t size = HostMemoryMap::SWrecSize;
		for (uintptr_t step = 0x10000000; step < 0x70000000; step += 0x4000000)
		{
			for (int dir = 0; dir < 2; dir++)
			{
				const uintptr_t at = dir == 0 ? here - step : here + step;
				void* p = mmap(reinterpret_cast<void*>(at), size, PROT_READ | PROT_WRITE | PROT_EXEC,
					MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
				if (p != MAP_FAILED && p == reinterpret_cast<void*>(at))
					return static_cast<u8*>(p);
				if (p != MAP_FAILED)
					munmap(p, size);
			}
		}
		std::fprintf(stderr, "[pcsx2gs] could not reserve JIT memory near the binary\n");
		return static_cast<u8*>(nullptr);
	}();
	return base;
}
u8* SysMemory::GetCodePtr(size_t offset)
{
	u8* base = SwRecArea();
	if (!base || offset < HostMemoryMap::SWrecOffset)
		return nullptr;
	return base + (offset - HostMemoryMap::SWrecOffset);
}

// ---- emulator front end ----
bool FMVstarted = false;
double GetVerticalFrequency() { return 59.94; }
const char* ReportInterlaceMode() { return "Interlaced"; }
const char* ReportVideoMode() { return "NTSC"; }

bool VMManager::HasValidVM() { return true; }
u32 VMManager::GetDiscCRC() { return 0; }
std::string VMManager::GetDiscSerial() { return "SLUS-20998"; }
std::string VMManager::GetTitle(bool) { return "Budokai 3 recomp"; }
const std::vector<u32>& VMManager::Internal::GetSoftwareRendererProcessorList() { static std::vector<u32> v; return v; }

void MTGS::ApplySettings() {}
void MTGS::RunOnGSThread(std::function<void()> func) { if (func) func(); }
void MTGS::ToggleSoftwareRendering() {}
void MTGS::WaitGS(bool, bool, bool) {}

void PerformanceMetrics::DumpSavedMetrics() {}
PerformanceMetrics::InternalFPSMethod PerformanceMetrics::GetInternalFPSMethod() { return InternalFPSMethod::None; }
bool PerformanceMetrics::IsSavingMetrics() { return false; }
void PerformanceMetrics::OnGPUPresent(float, u64, u64) {}
void PerformanceMetrics::SetGSSWThreadCount(u32) {}
void PerformanceMetrics::SetGSSWThread(u32, Threading::ThreadHandle) {}
void PerformanceMetrics::StartSavingMetrics(u32) {}
void PerformanceMetrics::Update(bool, bool, bool) {}

bool GSDumpReplayer::IsReplayingDump() { return false; }
bool GSDumpReplayer::IsRunner() { return false; }
void GSDumpReplayer::RenderUI() {}
void GSDumpReplayer::UpdateGSStats() {}

// ---- OSD / ImGui: no on-screen display in this program ----
bool ImGuiManager::Initialize() { return true; }
void ImGuiManager::NewFrame() {}
void ImGuiManager::ReloadFonts() {}
void ImGuiManager::RenderOSD() {}
void ImGuiManager::RequestScaleUpdate() {}
void ImGuiManager::Shutdown(bool) {}
void ImGuiManager::SkipFrame() {}
void ImGuiManager::WindowResized() {}
float FullscreenUI::GetBackgroundBlurScale() { return 1.0f; }
void FullscreenUI::Render() {}

// ---- host ----
std::optional<WindowInfo> Host::AcquireRenderWindow(bool)
{
	WindowInfo wi;
	wi.type = WindowInfo::Type::Surfaceless;
	wi.surface_width = 640;
	wi.surface_height = 448;
	return wi;
}
void Host::ReleaseRenderWindow() {}
void Host::BeginPresentFrame() {}
void Host::AddOSDMessage(std::string message, float) { std::fprintf(stderr, "[pcsx2gs] osd: %s\n", message.c_str()); }
void Host::AddKeyedOSDMessage(std::string, std::string message, float) { std::fprintf(stderr, "[pcsx2gs] osd: %s\n", message.c_str()); }
void Host::AddIconOSDMessage(std::string, const char*, std::string_view message, float)
{
	std::fprintf(stderr, "[pcsx2gs] osd: %.*s\n", static_cast<int>(message.size()), message.data());
}
void Host::ReportErrorAsync(std::string_view title, std::string_view message)
{
	std::fprintf(stderr, "[pcsx2gs] error: %.*s: %.*s\n", static_cast<int>(title.size()), title.data(), static_cast<int>(message.size()), message.data());
}
void Host::ReportFormattedErrorAsync(std::string_view title, const char* format, ...)
{
	char buf[1024];
	va_list ap;
	va_start(ap, format);
	std::vsnprintf(buf, sizeof(buf), format, ap);
	va_end(ap);
	ReportErrorAsync(title, buf);
}
const char* Host::TranslateToCString(std::string_view, std::string_view msg)
{
	static thread_local std::string s;
	s.assign(msg);
	return s.c_str();
}
std::string Host::TranslateToString(std::string_view, std::string_view msg) { return std::string(msg); }
std::string_view Host::TranslateToStringView(std::string_view, std::string_view msg) { return msg; }

// Settings: PCSX2's GS reads a few options through these; the bridge sets EmuConfig.GS directly instead.
bool Host::GetBaseBoolSettingValue(const char*, const char*, bool default_value) { return default_value; }
bool Host::GetBoolSettingValue(const char*, const char*, bool default_value) { return default_value; }
std::string Host::GetStringSettingValue(const char*, const char*, const char* default_value) { return default_value ? default_value : ""; }

// ---- capture, dumps, texture replacements: not used ----
bool GSCapture::BeginCapture(float, GSVector2i, float, std::string) { return false; }
bool GSCapture::DeliverVideoFrame(GSTexture*) { return false; }
void GSCapture::EndCapture() {}
void GSCapture::Flush() {}
std::string GSCapture::GetNextCaptureFileName() { return {}; }
GSVector2i GSCapture::GetSize() { return GSVector2i(0, 0); }
bool GSCapture::IsCapturing() { return false; }
bool GSCapture::IsCapturingVideo() { return false; }

std::unique_ptr<GSDumpBase> GSDumpBase::CreateUncompressedDump(const std::string&, const std::string&, u32, u32, u32, const u32*, const freezeData&, const GSPrivRegSet*) { return {}; }
std::unique_ptr<GSDumpBase> GSDumpBase::CreateXzDump(const std::string&, const std::string&, u32, u32, u32, const u32*, const freezeData&, const GSPrivRegSet*) { return {}; }
std::unique_ptr<GSDumpBase> GSDumpBase::CreateZstDump(const std::string&, const std::string&, u32, u32, u32, const u32*, const freezeData&, const GSPrivRegSet*) { return {}; }
void GSDumpBase::ReadFIFO(u32) {}
void GSDumpBase::Transfer(int, const u8*, size_t) {}
bool GSDumpBase::VSync(int, bool, const GSPrivRegSet*) { return false; }

void GSTextureReplacements::Initialize() {}
void GSTextureReplacements::GameChanged() {}
void GSTextureReplacements::ReloadReplacementMap() {}
void GSTextureReplacements::UpdateConfig(Pcsx2Config::GSOptions&) {}
void GSTextureReplacements::Shutdown() {}
bool GSTextureReplacements::HasAnyReplacementTextures() { return false; }
bool GSTextureReplacements::HasReplacementTextureWithOtherPalette(const GSTextureCache::HashCacheKey&) { return false; }
GSTexture* GSTextureReplacements::LookupReplacementTexture(const GSTextureCache::HashCacheKey&, bool, bool* pending, std::pair<u8, u8>*)
{
	if (pending)
		*pending = false;
	return nullptr;
}
void GSTextureReplacements::ProcessAsyncLoadedTextures() {}
void GSTextureReplacements::DumpTexture(const GSTextureCache::HashCacheKey&, const GIFRegTEX0&, const GIFRegTEXA&, GSTextureCache::SourceRegion, GSLocalMemory&, u32) {}

// ---- settings of other PCSX2 parts that Pcsx2Config.cpp loads/saves ----
const char* AudioStream::GetBackendName(AudioBackend) { return "Null"; }
std::optional<AudioBackend> AudioStream::ParseBackendName(const char*) { return std::nullopt; }
void AudioStreamParameters::LoadSave(SettingsWrapper&, const char*) {}
std::string FileMcd_GetDefaultName(uint slot) { return "Mcd00" + std::to_string(slot + 1) + ".ps2"; }
uint FileMcd_GetMtapPort(uint slot) { return slot & 1; }
uint FileMcd_GetMtapSlot(uint slot) { return slot / 2; }
bool FileMcd_IsMultitapSlot(uint slot) { return slot > 1; }
std::string Pad::GetConfigSection(u32 pad) { return "Pad" + std::to_string(pad + 1); }
const Pad::ControllerInfo* Pad::GetControllerInfoByName(const std::string_view) { return nullptr; }
const Pad::ControllerInfo* Pad::GetControllerInfo(Pad::ControllerType) { return nullptr; }
Pad::ControllerType Pad::GetDefaultPadType(u32) { return Pad::ControllerType::NotConnected; }
const char* USB::DeviceTypeIndexToName(s32) { return "None"; }
s32 USB::DeviceTypeNameToIndex(const std::string_view) { return 0; }
std::string USB::GetConfigSection(int port) { return "USB" + std::to_string(port + 1); }

// Budokai 3 recomp: replaces PCSX2's GLContext.cpp. PCSX2 creates a GL context only for an X11 or Wayland window on
// Linux; we draw off-screen (no window of our own: raylib owns the window), so a Surfaceless WindowInfo gets a plain
// EGL context on the Mesa surfaceless platform (GLContextEGL supports it). Window types still go to PCSX2's classes.
#include "GS/Renderers/OpenGL/GLContext.h"
#include "GS/Renderers/OpenGL/GLContextEGL.h"
#include "common/Error.h"
#include "glad/gl.h"

GLContext::GLContext(const WindowInfo& wi)
	: m_wi(wi)
{
}

GLContext::~GLContext() = default;

std::unique_ptr<GLContext> GLContext::Create(const WindowInfo& wi, Error* error)
{
	static constexpr Version vlist[] = {{4, 6}, {4, 5}, {4, 4}, {4, 3}, {4, 2}, {4, 1}, {4, 0}, {3, 3}};
	std::unique_ptr<GLContext> context = GLContextEGL::Create(wi, vlist, error);
	if (!context)
		return nullptr;

	static GLContext* context_being_created;
	context_being_created = context.get();
	if (!gladLoadGL([](const char* name) { return reinterpret_cast<GLADapiproc>(context_being_created->GetProcAddress(name)); }))
	{
		Error::SetStringView(error, "Failed to load GL functions for GLAD");
		return nullptr;
	}
	context_being_created = nullptr;
	return context;
}

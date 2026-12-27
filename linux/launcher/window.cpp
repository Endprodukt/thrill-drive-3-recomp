#include "launcher/window.h"
#include "win32/mmsystem.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <SDL3/SDL.h>

#include "imgui.h"
#include "imgui_impl_glfw.h"

#include <atomic>
#include <fcntl.h>
#include <sys/wait.h>
#include <fstream>
#include <iterator>
#include <mutex>
#include <unistd.h>
#include <vector>

bool td3KeyHeld(int vk, bool (*down)(int key));   // keys.cpp

namespace {
GLFWwindow *g_window;
GLFWwindow *glfw(HWND w) { return reinterpret_cast<GLFWwindow *>(w); }

const std::vector<std::wstring> &words()
{
	static const std::vector<std::wstring> all = [] {
		std::vector<std::wstring> w;
		std::ifstream f("/proc/self/cmdline", std::ios::binary);
		for (std::string s; std::getline(f, s, '\0');) w.push_back(std::filesystem::path(s).wstring());
		return w;
	}();
	return all;
}
}

BOOL GetClientRect(HWND window, RECT *r)
{
	*r = {};
	glfwGetFramebufferSize(glfw(window), &r->right, &r->bottom);
	return TRUE;
}

LPCWSTR GetCommandLineW()
{
	static const std::wstring line = [] { std::wstring l; for (const std::wstring &w : words()) l += (l.empty() ? L"" : L" ") + w; return l; }();
	return line.c_str();
}
wchar_t **CommandLineToArgvW(LPCWSTR, int *count)
{
	static std::vector<wchar_t *> argv = [] { std::vector<wchar_t *> v; for (const std::wstring &w : words()) v.push_back(const_cast<wchar_t *>(w.c_str())); return v; }();
	*count = int(argv.size());
	return argv.data();
}
const wchar_t *_wgetenv(const wchar_t *name)
{
	static std::wstring value;   // (asked for one at a time)
	const char *v = std::getenv(std::filesystem::path(name).c_str());
	if (!v) return nullptr;
	value = std::filesystem::path(v).wstring();
	return value.c_str();
}

// ---- keys and the menu's sounds (the game's are in ../host.cpp)
SHORT GetAsyncKeyState(int vk)
{
	return SHORT(g_window && td3KeyHeld(vk, [](int key) { return glfwGetKey(g_window, key) == GLFW_PRESS; }) ? 0x8000 : 0);
}

BOOL PlaySoundA(LPCSTR wav, HMODULE, DWORD)
{
	static SDL_AudioStream *stream = nullptr;
	static const bool audio = SDL_InitSubSystem(SDL_INIT_AUDIO);
	if (!audio) return TRUE;
	if (stream) { SDL_DestroyAudioStream(stream); stream = nullptr; }
	if (!wav) return TRUE;
	uint32_t size, length = 0;
	std::memcpy(&size, wav + 4, 4);   // (of the RIFF chunk, without its own eight bytes)
	SDL_AudioSpec spec{};
	Uint8 *samples = nullptr;
	if (!SDL_LoadWAV_IO(SDL_IOFromConstMem(wav, size + 8), true, &spec, &samples, &length)) return FALSE;
	stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
	if (stream) { SDL_PutAudioStreamData(stream, samples, int(length)); SDL_FlushAudioStream(stream); SDL_ResumeAudioStreamDevice(stream); }
	SDL_free(samples);
	return TRUE;
}

namespace launcher {
float startWindows()
{
	float x = 1, y = 1;
	if (!glfwInit())
	{
		SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Thrill Drive 3 Launcher", "The launcher needs X11 (or XWayland) to open its window.", nullptr);
		return 1;
	}
	if (GLFWmonitor *m = glfwGetPrimaryMonitor()) glfwGetMonitorContentScale(m, &x, &y);
	return x > 0 ? x : 1;
}

HWND openWindow(const char *title, int width, int height, bool visible)
{
	glfwWindowHint(GLFW_VISIBLE, visible);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
	glfwWindowHintString(GLFW_X11_CLASS_NAME, "ThrillDrive3Launcher");
	g_window = glfwCreateWindow(width, height, title, nullptr, nullptr);
	if (!g_window) return nullptr;
	glfwMakeContextCurrent(g_window);
	glfwSwapInterval(1);
	return reinterpret_cast<HWND>(g_window);
}

void startMenu(HWND window)
{
	ImGui_ImplGlfw_InitForOpenGL(glfw(window), true);
}

bool newFrame(HWND window)
{
	glfwPollEvents();
	// (the pads come to the menu through the game's own controls, td3::feed_nav, and not a second time through GLFW)
	int &flags = ImGui::GetIO().ConfigFlags;
	const int all = flags;
	flags &= ~ImGuiConfigFlags_NavEnableGamepad;
	ImGui_ImplGlfw_NewFrame();
	flags = all;
	return !glfwWindowShouldClose(glfw(window));
}

bool foreground(HWND window) { return glfwGetWindowAttrib(glfw(window), GLFW_FOCUSED) != 0; }
void show(HWND window) { glfwSwapBuffers(glfw(window)); }

void closeWindow(HWND window)
{
	ImGui_ImplGlfw_Shutdown();
	ImGui::DestroyContext();
	g_window = nullptr;
	glfwDestroyWindow(glfw(window));
	glfwTerminate();
}

std::filesystem::path chooseFile(const char *name, const char *ending)
{
	struct Answer { std::string path; std::atomic<bool> done{false}; } answer;
	const SDL_DialogFileFilter filter{name, ending};
	SDL_ShowOpenFileDialog([](void *to, const char *const *files, int) {
		Answer &a = *static_cast<Answer *>(to);
		if (!files) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Thrill Drive 3 Launcher", "This desktop offers no file dialog. Put the files into the folder \"roms\" instead.", nullptr);
		else if (*files) a.path = *files;
		a.done = true;
	}, &answer, nullptr, &filter, 1, nullptr, false);
	while (!answer.done) { glfwPollEvents(); SDL_PumpEvents(); Sleep(10); }
	return std::filesystem::path(answer.path);
}

namespace { pid_t g_game = 0; }

void waitForGame()
{
	int status = 0;
	if (g_game > 0) ::waitpid(g_game, &status, 0);
	g_game = 0;
}

bool start(const std::filesystem::path &program, const char *argument, const std::filesystem::path &folder, const std::filesystem::path &log, bool stay)
{
	if (stay)
	{
		const pid_t child = ::fork();
		if (child < 0) return false;
		if (child > 0) { g_game = child; return true; }
		if (::chdir(folder.c_str()) == 0)
		{
			if (const int out = ::open(log.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644); out >= 0) { ::dup2(out, 1); ::dup2(out, 2); }
			::execl(program.c_str(), program.c_str(), argument, nullptr);
		}
		::_exit(127);
	}
	// The game takes the launcher's place: whoever started the launcher (Steam, RecompLauncher) still has it in hand.
	if (::chdir(folder.c_str()) != 0) return false;
	if (const int out = ::open(log.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644); out >= 0) { ::dup2(out, 1); ::dup2(out, 2); }
	::execl(program.c_str(), program.c_str(), argument, nullptr);
	return false;
}
}

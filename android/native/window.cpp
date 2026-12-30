// The window on Android: always the whole screen (ps2_host_video.h).
#include "runtime/ps2_host_video.h"

#include <SDL3/SDL.h>

std::vector<PS2Monitor> ps2ListMonitors()
{
	PS2Monitor screen;
	screen.name = "Screen";
	screen.primary = true;
	if (const SDL_DisplayMode *mode = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay()))
		screen.width = mode->w, screen.height = mode->h, screen.hz = static_cast<int>(mode->refresh_rate + 0.5f);
	return {screen};
}

void ps2ApplyWindowMode(void *nativeWindow, const PS2HostVideo &, PS2WindowMode)
{
	// raylib asked for a small window and believes it got one: it is told the real size the way it hears of every other change
	SDL_Window *window = static_cast<SDL_Window *>(nativeWindow);
	SDL_SetWindowFullscreen(window, true);   // without the bars of the system
	SDL_SyncWindow(window);
	SDL_Event event{};
	event.type = SDL_EVENT_WINDOW_RESIZED;
	event.window.windowID = SDL_GetWindowID(window);
	if (SDL_GetWindowSizeInPixels(window, &event.window.data1, &event.window.data2)) SDL_PushEvent(&event);
}

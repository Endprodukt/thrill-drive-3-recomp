// What the Linux build answers with raylib: the keys of the game's window and the menu's sounds (win32/windows.h,
// win32/mmsystem.h; those headers clash with raylib's names, so the functions are declared here as they are there).
#include "raylib.h"

#include <cstdint>
#include <cstring>

struct HINSTANCE__;
bool td3KeyHeld(int vk, bool (*down)(int key));   // keys.cpp

int16_t GetAsyncKeyState(int vk)
{
	return int16_t(td3KeyHeld(vk, [](int key) { return IsKeyDown(key); }) ? 0x8000 : 0);
}

int PlaySoundA(const char *wav, HINSTANCE__ *, uint32_t)
{
	static Sound playing{};
	if (IsSoundValid(playing)) { StopSound(playing); UnloadSound(playing); playing = {}; }
	if (!wav || !IsAudioDeviceReady()) return 1;
	uint32_t size;
	std::memcpy(&size, wav + 4, 4);   // (of the RIFF chunk, without its own eight bytes)
	const Wave wave = LoadWaveFromMemory(".wav", reinterpret_cast<const unsigned char *>(wav), int(size + 8));
	playing = LoadSoundFromWave(wave);
	UnloadWave(wave);
	PlaySound(playing);
	return 1;
}

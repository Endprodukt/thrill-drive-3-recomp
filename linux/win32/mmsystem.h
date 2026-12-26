#pragma once
#include "windows.h"
#define SND_ASYNC 1
#define SND_NODEFAULT 2
#define SND_MEMORY 4
BOOL PlaySoundA(LPCSTR wav, HMODULE, DWORD flags);   // (host.cpp: a wave file in memory, or nullptr to stop)

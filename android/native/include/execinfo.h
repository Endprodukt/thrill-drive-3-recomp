// backtrace() for src/td3_crash.cpp: Android's C library has it only from version 13 on.
#pragma once
#include <cstdint>
#include <unwind.h>

inline int backtrace(void **frames, int size)
{
	struct Walk { void **at, **end; } walk{frames, frames + size};
	_Unwind_Backtrace([](_Unwind_Context *context, void *to) {
		Walk &w = *static_cast<Walk *>(to);
		if (w.at == w.end) return _URC_END_OF_STACK;
		if (const uintptr_t pc = _Unwind_GetIP(context)) *w.at++ = reinterpret_cast<void *>(pc);
		return _URC_NO_REASON;
	}, &walk);
	return static_cast<int>(walk.at - frames);
}

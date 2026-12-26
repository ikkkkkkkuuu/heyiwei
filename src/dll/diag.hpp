#pragma once

#include <Windows.h>
#include <cstdarg>
#include <cstdio>

// Diagnostics. Keep 0 for release: no file I/O, no %TEMP% artifacts.
#ifndef SKIN_HELPER_DIAG
#define SKIN_HELPER_DIAG 1
#endif

namespace diag {
#if SKIN_HELPER_DIAG
	inline void log(const char* fmt, ...) noexcept
	{
		wchar_t dir[MAX_PATH]{};
		if (!::GetTempPathW(MAX_PATH, dir))
			return;

		wchar_t path[MAX_PATH]{};
		::lstrcpynW(path, dir, MAX_PATH);
		::lstrcatW(path, L"sh_diag.txt");

		const auto h{ ::CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
			nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr) };
		if (h == INVALID_HANDLE_VALUE)
			return;

		char buf[512]{};
		va_list ap;
		va_start(ap, fmt);
		const auto n{ ::_vsnprintf_s(buf, sizeof(buf), _TRUNCATE, fmt, ap) };
		va_end(ap);
		if (n > 0) {
			DWORD written{};
			::WriteFile(h, buf, static_cast<DWORD>(n), &written, nullptr);
		}
		::CloseHandle(h);
	}
#else
	inline void log(const char*, ...) noexcept {}
#endif
}

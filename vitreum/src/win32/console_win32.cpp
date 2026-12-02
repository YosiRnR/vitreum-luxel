#include "console.h"

#if defined(_WIN32)

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

namespace vitreum
{
	void enable_utf8_console()
	{
		SetConsoleOutputCP(CP_UTF8);
	}
}

#else

namespace vitreum
{
	void enable_utf8_console()
	{
		// Linux y macOS: la terminal ya es UTF-8.
	}
}

#endif

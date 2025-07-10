#pragma once

#ifdef SL_PLATFORM_WINDOWS

extern Slate::Application* Slate::CreateApplication(int argc, char** argv);
bool g_ApplicationRunning = true;

namespace Slate {

	int Main(int argc, char** argv)
	{
		while (g_ApplicationRunning)
		{
			Slate::Application* app = Slate::CreateApplication(argc, argv);
			app->Run();
			delete app;
		}

		return 0;
	}

}

#ifdef SL_DIST

#include <Windows.h>

int APIENTRY WinMain(HINSTANCE hInst, HINSTANCE hInstPrev, PSTR cmdline, int cmdshow)
{
	return Slate::Main(__argc, __argv);
}

#else

int main(int argc, char** argv)
{
	return Slate::Main(argc, argv);
}

#endif // SL_DIST

#endif // SL_PLATFORM_WINDOWS

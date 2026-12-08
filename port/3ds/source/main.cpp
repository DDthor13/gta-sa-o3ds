#include <3ds.h>
#include <new>
#include <stdio.h>

namespace {

class StaticConstructorProbe
{
public:
	StaticConstructorProbe() : value(0x3d5) {}

	int value;
};

StaticConstructorProbe staticConstructorProbe;

__attribute__((noinline)) int* AllocateProbe(int value)
{
	return new (std::nothrow) int(value);
}

__attribute__((noinline)) void FreeProbe(int* value)
{
	delete value;
}

}

int main()
{
	gfxInitDefault();
	consoleInit(GFX_TOP, NULL);

	int* allocationProbe = AllocateProbe(staticConstructorProbe.value);
	if (allocationProbe == NULL)
	{
		printf("C++ allocation probe failed.\n");
		gfxExit();
		return 1;
	}

	printf("C++ static init and allocation: 0x%x\n", *allocationProbe);
	FreeProbe(allocationProbe);

	printf("Press Start to exit.\n");
	printf("Home also returns to the launcher.\n");

	while (aptMainLoop())
	{
		gspWaitForVBlank();
		gfxSwapBuffers();
		hidScanInput();

		if (hidKeysDown() & KEY_START)
			break;
	}

	gfxExit();
	return 0;
}

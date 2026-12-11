#pragma once

#include "common.h"
#include "Texture.h"

namespace Gyros {

	Texture GenerateIrradianceMap(Texture& environment, DWORD size = 32);
	Texture GeneratePrefilteredMap(Texture& environment, DWORD size = 128, DWORD mipLevels = 5, int samples = 1024);
	Texture GenerateBRDFLUT(DWORD size = 512, int samples = 1024);
}

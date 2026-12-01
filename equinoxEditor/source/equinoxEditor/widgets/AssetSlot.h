#pragma once

#include "equinox/core/UUID.h"
#include "equinox/resources/Asset.h"

namespace Equinox::UI
{
	bool PropertyAsset(const char* label, UUID& assetHandle, AssetType type);
}

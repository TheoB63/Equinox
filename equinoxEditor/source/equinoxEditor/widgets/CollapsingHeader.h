#pragma once

#include <functional>

namespace Equinox::UI
{
	bool BeginCollapsingHeader(const char* label, bool defaultOpen = false, const std::function<void()>& contextMenu = nullptr);
	void EndCollapsingHeader();
}

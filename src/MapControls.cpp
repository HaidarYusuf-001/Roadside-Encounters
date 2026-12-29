#include "MapControls.h"

#include <RE/B/ButtonEvent.h>
#include <RE/M/MapZoomHandler.h>
#include <RE/U/UserEvents.h>

namespace MapControls
{
	namespace
	{
		constexpr std::uint32_t kWheelUp = 8;
		constexpr std::uint32_t kWheelDown = 9;
	}

	void Zoom(RE::MapMenu* a_map, bool a_in, float a_amount)
	{
		auto*       runtime = a_map ? a_map->GetRuntimeData() : nullptr;
		const auto* names = RE::UserEvents::GetSingleton();
		if (!runtime || !runtime->zoomHandler || !names) return;
		auto* event = RE::ButtonEvent::Create(RE::INPUT_DEVICE::kMouse, a_in ? names->zoomIn : names->zoomOut, a_in ? kWheelUp : kWheelDown, a_amount, 0.0f);
		if (!event) return;
		static_cast<RE::MenuEventHandler*>(runtime->zoomHandler.get())->ProcessButton(event);
		event->SetUserEvent(RE::BSFixedString{});  // release the name before the memory goes back
		RE::free(event);
	}
}

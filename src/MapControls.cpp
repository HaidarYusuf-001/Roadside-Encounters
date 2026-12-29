#include "MapControls.h"

#include <RE/B/ButtonEvent.h>
#include <RE/M/MapMoveHandler.h>
#include <RE/M/MapZoomHandler.h>
#include <RE/T/ThumbstickEvent.h>
#include <RE/U/UserEvents.h>

namespace MapControls
{
	namespace
	{
		constexpr std::uint32_t kWheelUp = 8;
		constexpr std::uint32_t kWheelDown = 9;
	}

	void Zoom(RE::MapMenu* a_map, bool a_in)
	{
		auto*       runtime = a_map ? a_map->GetRuntimeData() : nullptr;
		const auto* names = RE::UserEvents::GetSingleton();
		if (!runtime || !runtime->zoomHandler || !names) return;
		auto* event = RE::ButtonEvent::Create(RE::INPUT_DEVICE::kMouse, a_in ? names->zoomIn : names->zoomOut, a_in ? kWheelUp : kWheelDown, 1.0f, 0.0f);
		if (!event) return;
		static_cast<RE::MenuEventHandler*>(runtime->zoomHandler.get())->ProcessButton(event);
		event->SetUserEvent(RE::BSFixedString{});  // release the name before the memory goes back
		RE::free(event);
	}

	void Pan(RE::MapMenu* a_map, float a_x, float a_y)
	{
		auto*       runtime = a_map ? a_map->GetRuntimeData() : nullptr;
		const auto* names = RE::UserEvents::GetSingleton();
		if (!runtime || !runtime->moveHandler || !names) return;

		// The handler reads the event while the call runs only, so one is enough.
		static RE::ThumbstickEvent* event = [] {
			auto* created = static_cast<RE::ThumbstickEvent*>(RE::malloc(sizeof(RE::ThumbstickEvent)));
			if (created) {
				std::memset(static_cast<void*>(created), 0, sizeof(RE::ThumbstickEvent));
				RE::stl::emplace_vtable<RE::ThumbstickEvent>(created);
			}
			return created;
		}();
		if (!event) return;
		event->device = RE::INPUT_DEVICE::kGamepad;
		event->eventType = RE::INPUT_EVENT_TYPE::kThumbstick;
		event->next = nullptr;
		event->userEvent = names->leftStick;
		event->idCode = RE::ThumbstickEvent::InputType::kLeftThumbstick;
		event->xValue = std::clamp(a_x, -1.0f, 1.0f);
		event->yValue = std::clamp(a_y, -1.0f, 1.0f);
		static_cast<RE::MenuEventHandler*>(runtime->moveHandler.get())->ProcessThumbstick(event);
	}
}

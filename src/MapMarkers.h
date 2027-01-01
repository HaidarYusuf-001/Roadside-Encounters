#pragma once

// Keeps the map's own marker icons where they belong while the map camera is moved by the journey.
//
// The game only recomputes the icon positions for camera movement it made itself. So before anything moves,
// the positions the game has just put on screen are compared with our own projection of the same references.
// When the two agree, the icons can be placed for every later camera position; when they do not (some map
// mod draws them differently), the icons are switched off for the journey instead of being left wrong.
// Main thread only.

namespace MapMarkers
{
	// The height of the flat map's paper in a worldspace, 0 for a 3D map: the fMapSheetHeight setting, else
	// measured from the icons the game drew, else a flat-marker mod's own file, else the worldspace's data.
	[[nodiscard]] float SheetHeight(const RE::TESWorldSpace* a_world);
	// Call for a map the player is looking at (not during a journey). Measures the height while the camera
	// rests, when the icons on screen are exactly those of this camera.
	void Observe(RE::MapMenu::RUNTIME_DATA2& a_data, RE::NiCamera& a_lens);

	// A reference that is somewhere else for the moment: its icon goes where it belongs.
	struct Moved
	{
		RE::FormID   ref{ 0 };
		RE::NiPoint3 pos{};
		RE::FormID   world{ 0 };
	};

	class Sync
	{
	public:
		// Call once, before the camera or the zoom has been touched.
		void Calibrate(RE::MapMenu::RUNTIME_DATA2& a_data, RE::NiCamera& a_lens, float a_sheetHeight, const Moved& a_moved = {});
		// Every frame afterwards: places the icons for the camera as it is now.
		void Update(RE::MapMenu::RUNTIME_DATA2& a_data, RE::NiCamera& a_lens);

		static void Hide(RE::MapMenu::RUNTIME_DATA2& a_data);

	private:
		struct Anchor
		{
			RE::RefHandle ref{ 0 };
			RE::NiPoint3  pos{};
			bool          show{ false };
		};
		std::vector<Anchor> anchors;
		bool                fitted{ false };
		bool                missing{ false };
		float               scale{ 0.0f };      // the game's icon size in percent, 0: unknown
		std::uint32_t       repaired{ 0 };
		bool                ownHeight{ true };  // every icon at the height of its reference, or all on one plane
		float               height{ 0.0f };
		float               ax{ 1.0f }, bx{ 0.0f }, ay{ 1.0f }, by{ 0.0f };  // screen = a * projected + b
	};
}

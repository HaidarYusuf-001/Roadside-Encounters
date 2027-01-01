#pragma once

// A carriage that is ambushed stays at the scene. The carriage the player hired never moves (it belongs to
// its town), so a copy of what stood there - cart, horse, driver and guards - is placed on the road a little
// short of the ambush. Guards join the fight. The copies are removed once the player has left the area.

namespace Convoy
{
	struct Item
	{
		enum class Kind
		{
			kCart,
			kHorse,
			kDriver,
			kGuard
		};
		Kind         kind{ Kind::kCart };
		RE::FormID   base{ 0 };
		RE::NiPoint3 offset{};  // from the main cart, in its own frame
		float        yaw{ 0.0f };  // relative to the main cart
	};

	struct Crew
	{
		std::vector<Item> items;
		float             height{ 0.0f };  // of the main cart above the ground
		std::vector<RE::ObjectRefHandle> originals;  // the hired carriage's own people and horse
	};

	// What stands around the player when the carriage is hired. Empty if no cart is found.
	[[nodiscard]] Crew Capture(RE::PlayerCharacter* a_player);

	struct Spot
	{
		RE::NiPoint3 pos{};
		float        heading{ 0.0f };
	};

	// Puts the copies on the road, at the first of a_spots (best first) where nothing is in the way; the
	// guards among them attack a_enemies.
	void Place(const Crew& a_crew, const std::vector<Spot>& a_spots, const std::vector<RE::ObjectRefHandle>& a_enemies,
		RE::FormID a_destination);

	// The crew of the last Place, for carrying on from there; empty after loading a save.
	[[nodiscard]] Crew Remembered();

	// Activating one of the copies after the fight offers to carry on to the destination; a_continue does it.
	void Install(void (*a_continue)(RE::FormID a_destination));

	// After a trip without a loading screen: the carriage that was hired never got the reset a loading
	// screen gives it, and its driver can be left unable to talk or to take the reins again.
	void Refresh(const Crew& a_crew);

	// Every frame on the main thread.
	void Tick(RE::PlayerCharacter* a_player);
	void Revert();
	void Save(SKSE::SerializationInterface* a_intfc);
	bool Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_length);
}

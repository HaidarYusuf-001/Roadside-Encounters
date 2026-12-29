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
	};

	// What stands around the player when the carriage is hired. Empty if no cart is found.
	[[nodiscard]] Crew Capture(RE::PlayerCharacter* a_player);

	// Puts the copies on the road; the guards among them attack a_enemies.
	void Place(const Crew& a_crew, const RE::NiPoint3& a_position, float a_heading, const std::vector<RE::ObjectRefHandle>& a_enemies);

	// Every frame on the main thread.
	void Tick(RE::PlayerCharacter* a_player);
	void Revert();
	void Save(SKSE::SerializationInterface* a_intfc);
	bool Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_length);
}

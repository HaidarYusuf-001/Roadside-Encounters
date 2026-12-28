#pragma once

// Game-side owner of the road database: collects the active plugins, builds or loads the database on a
// background thread and translates between runtime forms and the database's load-order independent keys.

#include "RoadDatabase.h"

namespace Roads
{
	// Call once on the main thread after all data is loaded. Does nothing when already running.
	void Start(bool a_ignoreCache = false);

	// Null until the database is ready. Safe from any thread.
	[[nodiscard]] std::shared_ptr<const fta::Database> Get();

	struct Status
	{
		fta::BuildStage stage{ fta::BuildStage::Idle };
		std::uint32_t   pluginsDone{ 0 }, pluginsTotal{ 0 };
		std::uint64_t   records{ 0 }, decodeDone{ 0 }, decodeTotal{ 0 };
		std::uint64_t   cells{ 0 }, roadSamples{ 0 };
		std::string     message;
	};
	[[nodiscard]] Status GetStatus();

	[[nodiscard]] fta::FormKey KeyFor(const fta::Database& a_db, const RE::TESForm* a_form);
	[[nodiscard]] RE::TESForm* Resolve(const fta::Database& a_db, fta::FormKey a_key);
}

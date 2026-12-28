#pragma once

// The global road / walkable-surface database. Pure C++ (no game types).
//
// Every exterior cell is stored as a 32 x 32 grid of samples (128 game units apart). Roads come from two
// independent sources: road LAND textures, and navmesh triangles that the level designers marked
// "Preferred" (which is how roads, streets and bridges are flagged for NPC pathing). A sample is only
// usable for a landing when it also lies on a non-water navmesh triangle, which keeps arrivals out of
// rocks and off cliff faces.

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <stop_token>
#include <string>
#include <unordered_map>
#include <vector>

#include "PluginIndex.h"

namespace fta
{
	inline constexpr float kCellSize = 4096.0f;
	inline constexpr int   kSamples = 32;
	inline constexpr float kSampleSize = kCellSize / kSamples;  // 128
	inline constexpr float kZScale = 4.0f;

	enum SampleFlag : std::uint8_t
	{
		kWalk = 1 << 0,         // covered by a dry navmesh triangle
		kRoadTexture = 1 << 1,  // painted with a road texture
		kRoadNav = 1 << 2,      // "Preferred" navmesh triangle
		kWater = 1 << 3,
		kSteep = 1 << 4,
		kAssumed = 1 << 5,      // the cell has no navmesh at all: walkability guessed from terrain
		kHasData = 1 << 6
	};

	inline bool IsRoadSample(std::uint8_t f)
	{
		if (f & kWater) return false;
		if (f & kWalk) return (f & (kRoadTexture | kRoadNav)) != 0;
		return (f & kAssumed) && (f & kRoadTexture);
	}
	inline bool IsWalkSample(std::uint8_t f) { return (f & (kWalk | kAssumed)) && !(f & kWater); }

	struct Cell
	{
		std::int32_t                                    x{ 0 }, y{ 0 };
		std::array<std::uint8_t, kSamples * kSamples>   flags{};
		std::array<std::int16_t, kSamples * kSamples>   z{};
	};

	struct PlacedActor
	{
		FormKey base{ 0 };
		float   x{ 0 }, y{ 0 }, z{ 0 };
	};

	inline std::uint64_t CellKey(std::int32_t x, std::int32_t y)
	{
		return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32) | static_cast<std::uint32_t>(y);
	}

	struct World
	{
		FormKey                                                     key{ 0 };
		std::string                                                 editorID;
		std::unordered_map<std::uint64_t, Cell>                     cells;
		std::unordered_map<std::uint64_t, std::vector<PlacedActor>> actors;  // by cell
		std::uint64_t                                               roadSamples{ 0 };
		std::uint64_t                                               textureRoadSamples{ 0 };
		std::uint64_t                                               navRoadSamples{ 0 };
		std::uint64_t                                               walkSamples{ 0 };

		[[nodiscard]] const Cell* Find(std::int32_t x, std::int32_t y) const
		{
			const auto it = cells.find(CellKey(x, y));
			return it == cells.end() ? nullptr : &it->second;
		}
	};

	struct TextureInfo
	{
		std::string name;
		bool        road{ false };
	};

	struct Database
	{
		std::vector<std::string>           plugins;  // load order, indices used by FormKey
		std::unordered_map<FormKey, World> worlds;
		std::vector<TextureInfo>           textures;
		std::uint64_t                      landDecoded{ 0 };
		std::uint64_t                      navmeshDecoded{ 0 };
		std::uint64_t                      decodeFailures{ 0 };
		std::uint32_t                      pluginFailures{ 0 };

		[[nodiscard]] const World* FindWorld(FormKey a_key) const
		{
			const auto it = worlds.find(a_key);
			return it == worlds.end() ? nullptr : &it->second;
		}
		[[nodiscard]] std::uint64_t CellCount() const;
		[[nodiscard]] std::uint64_t RoadSampleCount() const;
	};

	struct BuildConfig
	{
		std::string roadKeywords{ "road,path,cobble,trail,wheelrut" };
		int         textureMinWeight{ 35 };  // percent
		unsigned    threads{ 2 };
	};

	enum class BuildStage : int
	{
		Idle,
		CheckingCache,
		Indexing,
		Decoding,
		Saving,
		Ready,
		Failed
	};

	struct BuildProgress
	{
		std::atomic<int>           stage{ 0 };
		std::atomic<std::uint32_t> pluginsDone{ 0 };
		std::atomic<std::uint32_t> pluginsTotal{ 0 };
		std::atomic<std::uint64_t> records{ 0 };
		std::atomic<std::uint64_t> decodeDone{ 0 };
		std::atomic<std::uint64_t> decodeTotal{ 0 };
	};

	using LogFn = std::function<void(bool a_warning, const std::string&)>;

	// Parses all plugins and builds the database. Returns nullptr only if cancelled or nothing usable.
	[[nodiscard]] std::shared_ptr<Database> BuildDatabase(const std::vector<PluginSource>& a_plugins, const BuildConfig& a_config,
		BuildProgress& a_progress, const LogFn& a_log, std::stop_token a_stop = {});

	[[nodiscard]] std::uint64_t Fingerprint(const std::vector<PluginSource>& a_plugins, const BuildConfig& a_config);
	bool                        SaveDatabase(const Database& a_db, const std::filesystem::path& a_path, std::uint64_t a_fingerprint);
	[[nodiscard]] std::shared_ptr<Database> LoadDatabase(const std::filesystem::path& a_path, std::uint64_t a_fingerprint);

	// Human-readable diagnostics: a text report and a top-down bitmap of one worldspace.
	void WriteReport(const Database& a_db, const std::filesystem::path& a_path);
	bool WriteMapImage(const World& a_world, const std::filesystem::path& a_path);

	[[nodiscard]] bool IsRoadTextureName(const std::string& a_text, const std::string& a_keywords);
}

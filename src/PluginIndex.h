#pragma once

// Offline reader for ESM/ESP/ESL files. Pure C++ (no game types), so it runs on worker threads and
// can be unit tested outside Skyrim. It never asks the game for CELL forms: exterior cells that have
// not been visited do not exist in memory, so everything needed (grid coordinates, worldspace,
// landscape, navmesh, placed actors) is read from the plugin bytes themselves.

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace fta
{
	// One active plugin, in load order.
	struct PluginSource
	{
		std::string           name;
		std::filesystem::path path;
		bool                  light{ false };
	};

	// Load-order independent identity of a form: (owning plugin, local id). 0 is the null form.
	using FormKey = std::uint64_t;
	inline FormKey          MakeKey(std::uint32_t a_plugin, std::uint32_t a_local) { return (static_cast<std::uint64_t>(a_plugin + 1) << 32) | a_local; }
	inline std::uint32_t    KeyPlugin(FormKey a_key) { return static_cast<std::uint32_t>(a_key >> 32) - 1; }
	inline std::uint32_t    KeyLocal(FormKey a_key) { return static_cast<std::uint32_t>(a_key); }

	struct RecordLocation
	{
		std::uint32_t plugin{ 0 };
		std::uint32_t size{ 0 };
		std::uint32_t flags{ 0 };
		std::uint64_t offset{ 0 };  // of the record body
	};

	struct IndexedWorld
	{
		FormKey       key{ 0 };
		FormKey       parent{ 0 };
		std::uint16_t parentFlags{ 0 };  // 0x01 = uses the parent's landscape (walled cities)
		std::string   editorID;
	};

	struct IndexedCell
	{
		FormKey      key{ 0 };
		FormKey      world{ 0 };
		std::int32_t x{ 0 };
		std::int32_t y{ 0 };
	};

	struct IndexedLand
	{
		FormKey        cell{ 0 };
		RecordLocation at;
	};

	struct IndexedNavmesh
	{
		FormKey        key{ 0 };
		FormKey        world{ 0 };
		bool           deleted{ false };
		RecordLocation at;
	};

	struct IndexedActor
	{
		FormKey key{ 0 };
		FormKey base{ 0 };
		FormKey world{ 0 };
		bool    removed{ false };  // deleted, initially disabled or starting dead in this override
		float   x{ 0 }, y{ 0 }, z{ 0 };
	};

	struct IndexedTexture
	{
		FormKey     key{ 0 };
		FormKey     textureSet{ 0 };  // LTEX -> TXST
		std::string text;             // LTEX: editor id. TXST: editor id + diffuse path
	};

	struct PluginIndex
	{
		std::vector<IndexedWorld>   worlds;
		std::vector<IndexedCell>    cells;
		std::vector<IndexedLand>    lands;
		std::vector<IndexedNavmesh> navmeshes;
		std::vector<IndexedActor>   actors;
		std::vector<IndexedTexture> landTextures;
		std::vector<IndexedTexture> textureSets;
		std::uint64_t               records{ 0 };
		std::uint32_t               badRecords{ 0 };
		bool                        ok{ false };
		std::string                 error;
	};

	// Buffered random access file reader (plugins are mostly read forwards with many small skips).
	class FileReader
	{
	public:
		bool          Open(const std::filesystem::path& a_path);
		bool          Read(std::uint64_t a_offset, void* a_out, std::size_t a_size);
		std::uint64_t Size() const { return _size; }

	private:
		std::ifstream             _in;
		std::uint64_t             _size{ 0 };
		std::uint64_t             _bufferStart{ 0 };
		std::size_t               _bufferLength{ 0 };
		std::vector<std::uint8_t> _buffer;
	};

	// Lower-case plugin file name -> load order index.
	using PluginLookup = std::unordered_map<std::string, std::uint32_t>;
	PluginLookup MakeLookup(const std::vector<PluginSource>& a_plugins);
	std::string  LowerAscii(std::string a_text);

	[[nodiscard]] PluginIndex IndexPlugin(const std::vector<PluginSource>& a_plugins, const PluginLookup& a_lookup, std::uint32_t a_index);

	// Reads and (when needed) decompresses a record body previously found by IndexPlugin.
	[[nodiscard]] bool ReadPayload(FileReader& a_file, const RecordLocation& a_at, std::vector<std::uint8_t>& a_out);

	// ---- decoded records -------------------------------------------------------------------------
	struct LandTextureLayer
	{
		std::uint32_t                                        textureRawID{ 0 };
		std::uint8_t                                         quadrant{ 0 };
		std::int16_t                                         layer{ 0 };
		std::vector<std::pair<std::uint16_t, float>>         opacity;  // (vertex 0..288, 0..1)
	};

	struct DecodedLand
	{
		bool                             hasHeights{ false };
		std::array<float, 33 * 33>       heights{};  // world units, row = south -> north
		std::array<std::uint32_t, 4>     baseTextureRawIDs{};
		std::vector<LandTextureLayer>    layers;
	};

	struct NavVertex
	{
		float x, y, z;
	};

	struct NavTriangle
	{
		std::uint16_t v0, v1, v2, flags;
	};
	inline constexpr std::uint16_t kNavTriangleDeleted = 1u << 3;
	inline constexpr std::uint16_t kNavTrianglePreferred = 1u << 6;
	inline constexpr std::uint16_t kNavTriangleWater = 1u << 9;

	struct DecodedNavmesh
	{
		std::uint32_t            worldRawID{ 0 };  // 0 = interior
		std::vector<NavVertex>   vertices;
		std::vector<NavTriangle> triangles;
	};

	[[nodiscard]] bool DecodeLand(const std::vector<std::uint8_t>& a_payload, DecodedLand& a_out);
	[[nodiscard]] bool DecodeNavmesh(const std::vector<std::uint8_t>& a_payload, DecodedNavmesh& a_out);

	// Translates a file-local FormID using the file's master list.
	class FormResolver
	{
	public:
		FormResolver(const std::vector<PluginSource>& a_plugins, const PluginLookup& a_lookup, std::uint32_t a_self, const std::vector<std::string>& a_masters);
		[[nodiscard]] FormKey operator()(std::uint32_t a_raw) const;

	private:
		const std::vector<PluginSource>& _plugins;
		std::uint32_t                    _self;
		std::vector<std::int64_t>        _masters;  // -1 = master is not active
	};

	[[nodiscard]] std::vector<std::string> ReadMasters(FileReader& a_file);
}

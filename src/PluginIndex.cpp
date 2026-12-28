#include "PluginIndex.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string_view>

#include <zlib.h>

namespace fta
{
	namespace
	{
		constexpr std::uint32_t kFlagDeleted = 0x00000020u;
		constexpr std::uint32_t kFlagStartsDead = 0x00000200u;  // ACHR: a corpse, not an inhabitant
		constexpr std::uint32_t kFlagInitiallyDisabled = 0x00000800u;
		constexpr std::uint32_t kFlagCompressed = 0x00040000u;
		constexpr std::uint32_t kMaxRecordBytes = 64u * 1024u * 1024u;
		constexpr std::size_t   kHeader = 24;
		constexpr std::size_t   kBufferSize = 256u * 1024u;

		// Group types of the Creation Engine plugin format.
		enum GroupType : std::uint32_t
		{
			kTop = 0,
			kWorldChildren = 1,
			kInteriorBlock = 2,
			kInteriorSubBlock = 3,
			kExteriorBlock = 4,
			kExteriorSubBlock = 5,
			kCellChildren = 6,
			kTopicChildren = 7,
			kCellPersistent = 8,
			kCellTemporary = 9,
			kCellDistant = 10
		};

		std::uint16_t U16(const std::uint8_t* p)
		{
			return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
		}
		std::uint32_t U32(const std::uint8_t* p)
		{
			return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
			       (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
		}
		float F32(const std::uint8_t* p)
		{
			float v;
			std::memcpy(&v, p, sizeof(v));
			return v;
		}
		std::string ZString(const std::uint8_t* p, std::size_t n)
		{
			std::size_t len = 0;
			while (len < n && p[len] != 0) ++len;
			return std::string(reinterpret_cast<const char*>(p), len);
		}

		// Calls a_fn(tag, data, size) for every subrecord. Handles the XXXX large-size prefix.
		template <class F>
		bool ForEachSubrecord(const std::vector<std::uint8_t>& a_payload, F&& a_fn)
		{
			std::size_t   cursor = 0;
			std::uint32_t extended = 0;
			while (cursor + 6 <= a_payload.size()) {
				const auto*            header = a_payload.data() + cursor;
				const std::string_view tag(reinterpret_cast<const char*>(header), 4);
				std::size_t            size = U16(header + 4);
				cursor += 6;
				if (tag == "XXXX") {
					if (size != 4 || cursor + 4 > a_payload.size()) return false;
					extended = U32(a_payload.data() + cursor);
					cursor += 4;
					continue;
				}
				if (extended != 0) {
					size = extended;
					extended = 0;
				}
				if (size > a_payload.size() - cursor) return false;
				a_fn(tag, a_payload.data() + cursor, size);
				cursor += size;
			}
			return true;
		}

		struct Header
		{
			char          signature[4];
			std::uint32_t size;  // GRUP: total group size. Record: body size.
			std::uint32_t flagsOrLabel;
			std::uint32_t idOrType;
			bool          Is(const char* a_sig) const { return std::memcmp(signature, a_sig, 4) == 0; }
		};

		bool ReadHeader(FileReader& a_file, std::uint64_t a_offset, Header& a_out)
		{
			std::uint8_t raw[kHeader];
			if (!a_file.Read(a_offset, raw, kHeader)) return false;
			std::memcpy(a_out.signature, raw, 4);
			a_out.size = U32(raw + 4);
			a_out.flagsOrLabel = U32(raw + 8);
			a_out.idOrType = U32(raw + 12);
			return true;
		}

		struct Context
		{
			FormKey world{ 0 };
			FormKey cell{ 0 };
			bool    exteriorBlock{ false };  // CELL records below an exterior block have grid coordinates
		};

		struct Walker
		{
			FileReader&               file;
			const FormResolver&       resolve;
			PluginIndex&              out;
			std::uint32_t             plugin;
			std::vector<std::uint8_t> payload;

			bool Payload(const Header& h, std::uint64_t body)
			{
				const RecordLocation at{ plugin, h.size, h.flagsOrLabel, body };
				if (ReadPayload(file, at, payload)) return true;
				++out.badRecords;
				return false;
			}

			void World(const Header& h, std::uint64_t body)
			{
				if (!Payload(h, body)) return;
				IndexedWorld w;
				w.key = resolve(h.idOrType);
				ForEachSubrecord(payload, [&](std::string_view tag, const std::uint8_t* d, std::size_t n) {
					if (tag == "EDID") w.editorID = ZString(d, n);
					else if (tag == "WNAM" && n >= 4) w.parent = resolve(U32(d));
					else if (tag == "PNAM" && n >= 2) w.parentFlags = U16(d);
				});
				if (w.key) out.worlds.push_back(std::move(w));
			}

			void Cell(const Header& h, std::uint64_t body, const Context& ctx)
			{
				if (!ctx.exteriorBlock || !ctx.world || (h.flagsOrLabel & kFlagDeleted)) return;
				if (!Payload(h, body)) return;
				IndexedCell c;
				c.key = resolve(h.idOrType);
				c.world = ctx.world;
				bool hasGrid = false;
				ForEachSubrecord(payload, [&](std::string_view tag, const std::uint8_t* d, std::size_t n) {
					if (tag == "XCLC" && n >= 8) {
						c.x = static_cast<std::int32_t>(U32(d));
						c.y = static_cast<std::int32_t>(U32(d + 4));
						hasGrid = true;
					}
				});
				if (c.key && hasGrid && std::abs(c.x) < 2048 && std::abs(c.y) < 2048) out.cells.push_back(c);
			}

			void Actor(const Header& h, std::uint64_t body, const Context& ctx)
			{
				if (!ctx.world) return;
				IndexedActor a;
				a.key = resolve(h.idOrType);
				a.world = ctx.world;
				a.removed = (h.flagsOrLabel & (kFlagDeleted | kFlagInitiallyDisabled | kFlagStartsDead)) != 0;
				if (!a.key) return;
				if (!a.removed) {
					if (!Payload(h, body)) return;
					bool hasPos = false;
					ForEachSubrecord(payload, [&](std::string_view tag, const std::uint8_t* d, std::size_t n) {
						if (tag == "NAME" && n >= 4) a.base = resolve(U32(d));
						else if (tag == "DATA" && n >= 12) {
							a.x = F32(d);
							a.y = F32(d + 4);
							a.z = F32(d + 8);
							hasPos = std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z);
						}
					});
					if (!a.base || !hasPos) return;
				}
				out.actors.push_back(a);
			}

			void TextureRecord(const Header& h, std::uint64_t body, bool a_isSet)
			{
				if ((h.flagsOrLabel & kFlagDeleted) || !Payload(h, body)) return;
				IndexedTexture t;
				t.key = resolve(h.idOrType);
				ForEachSubrecord(payload, [&](std::string_view tag, const std::uint8_t* d, std::size_t n) {
					if (tag == "EDID" || (a_isSet && tag == "TX00")) {
						if (!t.text.empty()) t.text += ' ';
						t.text += ZString(d, n);
					} else if (!a_isSet && tag == "TNAM" && n >= 4) {
						t.textureSet = resolve(U32(d));
					}
				});
				if (t.key) (a_isSet ? out.textureSets : out.landTextures).push_back(std::move(t));
			}

			bool Walk(std::uint64_t begin, std::uint64_t end, const Context& ctx, unsigned depth)
			{
				if (depth > 12) return false;
				std::uint64_t cursor = begin;
				while (cursor + kHeader <= end) {
					Header h;
					if (!ReadHeader(file, cursor, h)) return false;
					if (h.Is("GRUP")) {
						if (h.size < kHeader || h.size > end - cursor) return false;
						Context    child = ctx;
						const auto type = h.idOrType;
						bool       enter = true;
						switch (type) {
						case kWorldChildren:
							child.world = resolve(h.flagsOrLabel);
							break;
						case kExteriorBlock:
						case kExteriorSubBlock:
							child.exteriorBlock = true;
							break;
						case kCellChildren:
						case kCellPersistent:
						case kCellTemporary:
							child.cell = resolve(h.flagsOrLabel);
							break;
						default:
							enter = false;
							break;
						}
						if (enter && !Walk(cursor + kHeader, cursor + h.size, child, depth + 1)) return false;
						cursor += h.size;
						continue;
					}

					if (h.size > end - cursor - kHeader) return false;
					const auto body = cursor + kHeader;
					++out.records;
					if (h.Is("LAND")) {
						if (ctx.cell && ctx.exteriorBlock && !(h.flagsOrLabel & kFlagDeleted)) {
							out.lands.push_back({ ctx.cell, { plugin, h.size, h.flagsOrLabel, body } });
						}
					} else if (h.Is("NAVM")) {
						if (ctx.world) {
							out.navmeshes.push_back({ resolve(h.idOrType), ctx.world, (h.flagsOrLabel & kFlagDeleted) != 0, { plugin, h.size, h.flagsOrLabel, body } });
						}
					} else if (h.Is("ACHR")) {
						Actor(h, body, ctx);
					} else if (h.Is("CELL")) {
						Cell(h, body, ctx);
					} else if (h.Is("WRLD")) {
						World(h, body);
					}
					cursor = body + h.size;
				}
				return true;
			}

			bool WalkTextures(std::uint64_t begin, std::uint64_t end, bool a_isSet)
			{
				std::uint64_t cursor = begin;
				while (cursor + kHeader <= end) {
					Header h;
					if (!ReadHeader(file, cursor, h) || h.Is("GRUP") || h.size > end - cursor - kHeader) return false;
					++out.records;
					TextureRecord(h, cursor + kHeader, a_isSet);
					cursor += kHeader + h.size;
				}
				return true;
			}
		};
	}

	bool FileReader::Open(const std::filesystem::path& a_path)
	{
		_in.close();
		_in.clear();
		_bufferLength = 0;
		std::error_code ec;
		const auto      size = std::filesystem::file_size(a_path, ec);
		_in.open(a_path, std::ios::binary);
		if (!_in.is_open()) return false;
		if (ec) {
			_in.seekg(0, std::ios::end);
			_size = static_cast<std::uint64_t>(_in.tellg());
		} else {
			_size = size;
		}
		return true;
	}

	bool FileReader::Read(std::uint64_t a_offset, void* a_out, std::size_t a_size)
	{
		if (a_offset > _size || a_size > _size - a_offset) return false;
		if (a_size == 0) return true;
		if (a_offset >= _bufferStart && a_offset + a_size <= _bufferStart + _bufferLength) {
			std::memcpy(a_out, _buffer.data() + (a_offset - _bufferStart), a_size);
			return true;
		}
		_in.clear();
		_in.seekg(static_cast<std::streamoff>(a_offset), std::ios::beg);
		if (!_in) return false;
		if (a_size >= kBufferSize / 2) {
			_in.read(static_cast<char*>(a_out), static_cast<std::streamsize>(a_size));
			return static_cast<std::size_t>(_in.gcount()) == a_size;
		}
		_buffer.resize(kBufferSize);
		const auto want = static_cast<std::size_t>(std::min<std::uint64_t>(kBufferSize, _size - a_offset));
		_in.read(reinterpret_cast<char*>(_buffer.data()), static_cast<std::streamsize>(want));
		_bufferStart = a_offset;
		_bufferLength = static_cast<std::size_t>(_in.gcount());
		if (_bufferLength < a_size) return false;
		std::memcpy(a_out, _buffer.data(), a_size);
		return true;
	}

	std::string LowerAscii(std::string a_text)
	{
		for (auto& c : a_text) {
			if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
		}
		return a_text;
	}

	PluginLookup MakeLookup(const std::vector<PluginSource>& a_plugins)
	{
		PluginLookup out;
		for (std::uint32_t i = 0; i < a_plugins.size(); ++i) out.emplace(LowerAscii(a_plugins[i].name), i);
		return out;
	}

	FormResolver::FormResolver(const std::vector<PluginSource>& a_plugins, const PluginLookup& a_lookup, std::uint32_t a_self, const std::vector<std::string>& a_masters) :
		_plugins(a_plugins), _self(a_self)
	{
		_masters.reserve(a_masters.size());
		for (const auto& name : a_masters) {
			const auto it = a_lookup.find(LowerAscii(name));
			_masters.push_back(it == a_lookup.end() ? -1 : static_cast<std::int64_t>(it->second));
		}
	}

	FormKey FormResolver::operator()(std::uint32_t a_raw) const
	{
		if (a_raw == 0) return 0;
		const std::uint32_t mod = a_raw >> 24;
		std::uint32_t       owner = _self;
		if (mod < _masters.size()) {
			if (_masters[mod] < 0) return 0;
			owner = static_cast<std::uint32_t>(_masters[mod]);
		}
		const std::uint32_t local = a_raw & (_plugins[owner].light ? 0x00000FFFu : 0x00FFFFFFu);
		return MakeKey(owner, local);
	}

	bool ReadPayload(FileReader& a_file, const RecordLocation& a_at, std::vector<std::uint8_t>& a_out)
	{
		if (a_at.size > kMaxRecordBytes) return false;
		if ((a_at.flags & kFlagCompressed) == 0) {
			a_out.resize(a_at.size);
			return a_file.Read(a_at.offset, a_out.data(), a_at.size);
		}
		if (a_at.size < 4) return false;
		std::vector<std::uint8_t> stored(a_at.size);
		if (!a_file.Read(a_at.offset, stored.data(), stored.size())) return false;
		const auto expected = U32(stored.data());
		if (expected == 0 || expected > kMaxRecordBytes) return false;
		a_out.resize(expected);
		uLongf     length = static_cast<uLongf>(expected);
		const auto result = uncompress(a_out.data(), &length, stored.data() + 4, static_cast<uLong>(stored.size() - 4));
		return result == Z_OK && length == expected;
	}

	std::vector<std::string> ReadMasters(FileReader& a_file)
	{
		std::vector<std::string> masters;
		Header                   h;
		if (!ReadHeader(a_file, 0, h) || !h.Is("TES4")) return masters;
		std::vector<std::uint8_t> payload;
		if (!ReadPayload(a_file, { 0, h.size, h.flagsOrLabel, kHeader }, payload)) return masters;
		ForEachSubrecord(payload, [&](std::string_view tag, const std::uint8_t* d, std::size_t n) {
			if (tag == "MAST") masters.push_back(ZString(d, n));
		});
		return masters;
	}

	PluginIndex IndexPlugin(const std::vector<PluginSource>& a_plugins, const PluginLookup& a_lookup, std::uint32_t a_index)
	{
		PluginIndex out;
		FileReader  file;
		if (!file.Open(a_plugins[a_index].path)) {
			out.error = "could not open file";
			return out;
		}
		Header tes4;
		if (!ReadHeader(file, 0, tes4) || !tes4.Is("TES4")) {
			out.error = "not a plugin file (no TES4 header)";
			return out;
		}
		const auto         masters = ReadMasters(file);
		const FormResolver resolve(a_plugins, a_lookup, a_index, masters);
		Walker             walker{ file, resolve, out, a_index, {} };

		std::uint64_t cursor = kHeader + static_cast<std::uint64_t>(tes4.size);
		while (cursor + kHeader <= file.Size()) {
			Header h;
			if (!ReadHeader(file, cursor, h) || !h.Is("GRUP") || h.size < kHeader || h.size > file.Size() - cursor) {
				out.error = "corrupt top-level group";
				return out;
			}
			// Only three top groups matter; every other one (items, NPCs, interiors ...) is skipped unread.
			const auto             label = h.flagsOrLabel;
			const std::string_view type(reinterpret_cast<const char*>(&label), 4);
			bool                   good = true;
			if (type == "TXST") good = walker.WalkTextures(cursor + kHeader, cursor + h.size, true);
			else if (type == "LTEX") good = walker.WalkTextures(cursor + kHeader, cursor + h.size, false);
			else if (type == "WRLD") good = walker.Walk(cursor + kHeader, cursor + h.size, {}, 1);
			if (!good) {
				out.error = "corrupt " + std::string(type) + " group";
				return out;
			}
			cursor += h.size;
		}
		out.ok = true;
		return out;
	}

	bool DecodeLand(const std::vector<std::uint8_t>& a_payload, DecodedLand& a_out)
	{
		a_out = DecodedLand{};
		int        current = -1;
		const bool ok = ForEachSubrecord(a_payload, [&](std::string_view tag, const std::uint8_t* d, std::size_t n) {
			if (tag == "VHGT" && n >= 4 + 33 * 33) {
				// Heights are deltas: the first column accumulates from the offset, each row accumulates
				// from its first column. One unit of the format is 8 game units.
				float rowStart = F32(d);
				for (int y = 0; y < 33; ++y) {
					const auto* row = reinterpret_cast<const std::int8_t*>(d + 4 + y * 33);
					rowStart += static_cast<float>(row[0]);
					float value = rowStart;
					a_out.heights[static_cast<std::size_t>(y * 33)] = value * 8.0f;
					for (int x = 1; x < 33; ++x) {
						value += static_cast<float>(row[x]);
						a_out.heights[static_cast<std::size_t>(y * 33 + x)] = value * 8.0f;
					}
				}
				a_out.hasHeights = std::isfinite(F32(d));
				current = -1;
			} else if (tag == "BTXT" && n >= 8) {
				if (d[4] < 4) a_out.baseTextureRawIDs[d[4]] = U32(d);
				current = -1;
			} else if (tag == "ATXT" && n >= 8) {
				current = -1;
				if (d[4] < 4) {
					LandTextureLayer layer;
					layer.textureRawID = U32(d);
					layer.quadrant = d[4];
					layer.layer = static_cast<std::int16_t>(U16(d + 6));
					a_out.layers.push_back(std::move(layer));
					current = static_cast<int>(a_out.layers.size()) - 1;
				}
			} else if (tag == "VTXT" && current >= 0) {
				auto& layer = a_out.layers[static_cast<std::size_t>(current)];
				for (std::size_t i = 0; i + 8 <= n; i += 8) {
					const auto  vertex = U16(d + i);
					const float opacity = F32(d + i + 4);
					if (vertex < 17 * 17 && std::isfinite(opacity)) layer.opacity.emplace_back(vertex, std::clamp(opacity, 0.0f, 1.0f));
				}
				current = -1;
			} else {
				current = -1;
			}
		});
		return ok;
	}

	bool DecodeNavmesh(const std::vector<std::uint8_t>& a_payload, DecodedNavmesh& a_out)
	{
		a_out = DecodedNavmesh{};
		bool found = false;
		bool good = true;
		ForEachSubrecord(a_payload, [&](std::string_view tag, const std::uint8_t* d, std::size_t n) {
			if (tag != "NVNM" || found) return;
			found = true;
			// u32 version, u32 pathing-cell CRC, u32 parent world, 4 bytes (grid y/x or cell), u32 count ...
			if (n < 20 || U32(d) != 12) {
				good = false;
				return;
			}
			a_out.worldRawID = U32(d + 8);
			std::size_t cursor = 16;
			const auto  vertexCount = U32(d + cursor);
			cursor += 4;
			if (vertexCount > 0xFFFF || cursor + static_cast<std::size_t>(vertexCount) * 12 + 4 > n) {
				good = false;
				return;
			}
			a_out.vertices.reserve(vertexCount);
			for (std::uint32_t i = 0; i < vertexCount; ++i, cursor += 12) {
				a_out.vertices.push_back({ F32(d + cursor), F32(d + cursor + 4), F32(d + cursor + 8) });
			}
			const auto triangleCount = U32(d + cursor);
			cursor += 4;
			if (triangleCount > 0xFFFF || cursor + static_cast<std::size_t>(triangleCount) * 16 > n) {
				good = false;
				return;
			}
			a_out.triangles.reserve(triangleCount);
			for (std::uint32_t i = 0; i < triangleCount; ++i, cursor += 16) {
				const NavTriangle t{ U16(d + cursor), U16(d + cursor + 2), U16(d + cursor + 4), U16(d + cursor + 12) };
				if (t.v0 < vertexCount && t.v1 < vertexCount && t.v2 < vertexCount) a_out.triangles.push_back(t);
			}
		});
		return found && good;
	}
}

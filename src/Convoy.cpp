#include "Convoy.h"
#include "Settings.h"

namespace Convoy
{
	namespace
	{
		using Clock = std::chrono::steady_clock;

		constexpr std::uint32_t kRecord = 'CRWD';
		constexpr std::uint32_t kDestinationRecord = 'CRWE';
		constexpr RE::FormID    kHorseRace = 0x000131FD;  // Skyrim.esm
		constexpr float         kCartSearch = 2500.0f;    // from the player
		constexpr float         kRemoveDistance = 15000.0f;

		struct Made
		{
			RE::FormID   ref{ 0 };
			RE::NiPoint3 pos{};
		};
		std::vector<Made> g_made;

		struct Waiting
		{
			RE::ObjectRefHandle handle;
			Item::Kind          kind{};
			Clock::time_point   after;
			Clock::time_point   expires;
		};
		std::vector<Waiting>             g_waiting;
		std::vector<RE::ObjectRefHandle> g_enemies;
		RE::FormID                       g_destination{ 0 };  // where the ambushed carriage was going
		Crew                             g_crew;              // what was left there
		bool                             g_asking{ false };
		void (*g_continue)(RE::FormID){ nullptr };

		class ContinueAnswer : public RE::IMessageBoxCallback
		{
		public:
			explicit ContinueAnswer(RE::FormID a_destination) :
				destination(a_destination) {}

			void operator()(std::uint8_t a_button) override
			{
				g_asking = false;
				// Only if this is still the same trip (nothing was loaded in between).
				if (a_button != 0 || !g_continue || destination != g_destination) return;
				SKSE::GetTaskInterface()->AddTask([to = destination] { g_continue(to); });
			}

			RE::FormID destination;
		};

		void AskToContinue()
		{
			if (g_asking || !g_destination) return;
			const auto* player = RE::PlayerCharacter::GetSingleton();
			auto*       target = RE::TESForm::LookupByID<RE::TESObjectREFR>(g_destination);
			if (!player || !target) return;
			if (player->IsInCombat()) {
				RE::SendHUDMessage::ShowHUDMessage("Not now: finish the fight first.");
				return;
			}
			const char* name = nullptr;
			if (auto* extra = target->extraList.GetByType<RE::ExtraMapMarker>(); extra && extra->mapData) name = extra->mapData->locationName.GetFullName();
			if (!name || !*name) name = target->GetDisplayFullName();
			auto* box = RE::UIMessageDataFactory::Create<RE::MessageBoxData>();
			if (!box) return;
			const auto text = name && *name ? std::format("Carry on to {}?", name) : std::string("Carry on to your destination?");
			box->bodyText = text.c_str();
			box->buttonText.push_back(RE::BSString("Yes"));
			box->buttonText.push_back(RE::BSString("Not yet"));
			box->cancelButtonIndex = 1;
			box->callback = RE::make_smart<ContinueAnswer>(g_destination);
			g_asking = true;
			RE::MessageBoxMenu::QueueMessage(box);
		}

		class ActivateSink : public RE::BSTEventSink<RE::TESActivateEvent>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(const RE::TESActivateEvent* a_event, RE::BSTEventSource<RE::TESActivateEvent>*) override
			{
				if (a_event && a_event->objectActivated && a_event->actionRef && a_event->actionRef->IsPlayerRef()) {
					const auto id = a_event->objectActivated->GetFormID();
					if (std::ranges::any_of(g_made, [id](const Made& m) { return m.ref == id; })) {
						logger::info("Carriage: a copy at the ambush was activated.");
						SKSE::GetTaskInterface()->AddTask([] { AskToContinue(); });
					}
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		std::string Lower(const char* a_text)
		{
			std::string out = a_text ? a_text : "";
			for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			return out;
		}

		bool LooksLikeCart(const RE::TESBoundObject& a_base)
		{
			if (a_base.Is(RE::FormType::NPC)) return false;
			const auto* model = a_base.As<RE::TESModel>();
			if (!model) return false;
			const auto path = Lower(model->GetModel());
			for (const char* word : { "carriage", "wagon", "\\cart", "farmcart", "handcart", "cart0" }) {
				if (path.find(word) != std::string::npos) return true;
			}
			return false;
		}

		bool IsHorse(const RE::Actor& a_actor)
		{
			const auto* race = a_actor.GetRace();
			return race && (race->GetFormID() == kHorseRace || Lower(race->GetName()).find("horse") != std::string::npos);
		}

		bool FromCarriageMod(const RE::TESForm* a_form)
		{
			const auto* file = a_form ? a_form->GetFile(0) : nullptr;
			return file && Lower(file->fileName).find("carriage") != std::string::npos;
		}

		// A levelled actor's base is a temporary form; go back to the one it was made from.
		RE::TESBoundObject* LastingBase(RE::TESObjectREFR& a_ref)
		{
			auto* base = a_ref.GetBaseObject();
			if (base && base->GetFormID() >= 0xFF000000) {
				const auto* levelled = a_ref.extraList.GetByType<RE::ExtraLeveledCreature>();
				base = levelled ? levelled->originalBase : nullptr;
			}
			return base;
		}

		Item Describe(Item::Kind a_kind, RE::TESObjectREFR& a_ref, const RE::TESBoundObject& a_base, const RE::TESObjectREFR& a_cart)
		{
			const float yaw = a_cart.GetAngleZ();
			const auto  d = a_ref.GetPosition() - a_cart.GetPosition();
			Item        item;
			item.kind = a_kind;
			item.base = a_base.GetFormID();
			// Into the cart's frame: x to its right, y ahead of it.
			item.offset = { d.x * std::cos(yaw) - d.y * std::sin(yaw), d.x * std::sin(yaw) + d.y * std::cos(yaw), d.z };
			item.yaw = a_ref.GetAngleZ() - yaw;
			return item;
		}
	}

	namespace
	{
		// The number of things that would be in the way of a cart standing at a_spot: solid-looking objects
		// whose bounds reach its footprint between knee height and head height, and ground that is not level.
		int Blockers(RE::TES& a_tes, const Spot& a_spot, const std::vector<RE::TESObjectREFR*>& a_objects)
		{
			float centre = 0.0f;
			if (!a_tes.GetLandHeight(a_spot.pos, centre)) return 1000;
			const auto* cell = a_tes.GetCell(a_spot.pos);
			if (!cell || !cell->IsAttached()) return 1000;
			int         count = 0;
			const float s = std::sin(a_spot.heading), c = std::cos(a_spot.heading);
			for (const auto& [side, ahead] : { std::pair{ 180.0f, 0.0f }, std::pair{ -180.0f, 0.0f }, std::pair{ 0.0f, 320.0f }, std::pair{ 0.0f, -320.0f } }) {
				const RE::NiPoint3 at{ a_spot.pos.x + side * c + ahead * s, a_spot.pos.y - side * s + ahead * c, a_spot.pos.z };
				float              land = 0.0f;
				if (!a_tes.GetLandHeight(at, land) || std::fabs(land - centre) > 80.0f) ++count;
			}
			for (auto* object : a_objects) {
				const auto* base = object->GetBaseObject();
				const auto& bounds = base->boundData;
				const float scale = object->GetScale();
				const float reach = scale * static_cast<float>(std::max({ std::abs(bounds.boundMin.x), std::abs(bounds.boundMin.y),
															 std::abs(bounds.boundMax.x), std::abs(bounds.boundMax.y) }));
				const auto  pos = object->GetPosition();
				const float top = pos.z + scale * static_cast<float>(bounds.boundMax.z);
				const float bottom = pos.z + scale * static_cast<float>(bounds.boundMin.z);
				if (std::hypot(pos.x - a_spot.pos.x, pos.y - a_spot.pos.y) < reach * 0.8f + 260.0f && top > centre + 50.0f && bottom < centre + 250.0f) ++count;
			}
			return count;
		}
	}

	Crew Capture(RE::PlayerCharacter* a_player)
	{
		Crew  crew;
		auto* tes = RE::TES::GetSingleton();
		if (!tes || !a_player) return crew;

		std::vector<RE::TESObjectREFR*> carts;
		std::vector<RE::Actor*>         actors;
		tes->ForEachReferenceInRange(a_player, kCartSearch + 1500.0f, [&](RE::TESObjectREFR* a_ref) {
			if (a_ref && !a_ref->IsDisabled() && !a_ref->IsDeleted() && a_ref->GetBaseObject()) {
				if (auto* actor = a_ref->As<RE::Actor>()) {
					if (actor != a_player && !actor->IsDead() && !actor->IsPlayerTeammate()) actors.push_back(actor);
				} else if (LooksLikeCart(*a_ref->GetBaseObject())) {
					carts.push_back(a_ref);
				}
			}
			return RE::BSContainer::ForEachResult::kContinue;
		});

		auto gap = [](const RE::TESObjectREFR* a, const RE::TESObjectREFR* b) { return a->GetPosition().GetDistance(b->GetPosition()); };
		RE::TESObjectREFR* main = nullptr;
		for (auto* cart : carts) {
			if (gap(cart, a_player) <= kCartSearch && (!main || gap(cart, a_player) < gap(main, a_player))) main = cart;
		}
		if (!main) {
			logger::info("Carriage: no cart was found around the player.");
			return crew;
		}
		float land = 0.0f;
		if (tes->GetLandHeight(main->GetPosition(), land)) crew.height = std::clamp(main->GetPosition().z - land, 0.0f, 150.0f);

		for (auto* cart : carts) {
			if (gap(cart, main) <= 250.0f && crew.items.size() < 8) crew.items.push_back(Describe(Item::Kind::kCart, *cart, *cart->GetBaseObject(), *main));
		}
		std::ranges::sort(actors, [&](const RE::Actor* a, const RE::Actor* b) { return gap(a, main) < gap(b, main); });
		bool horse = false, driver = false;
		int  guards = 0;
		for (auto* actor : actors) {
			auto* base = LastingBase(*actor);
			if (!base) continue;
			const float distance = gap(actor, main);
			if (!actor->IsGuard() && distance <= (FromCarriageMod(base) ? 1500.0f : IsHorse(*actor) ? 600.0f : 350.0f)) {
				crew.originals.push_back(actor->GetHandle());
			}
			std::optional<Item::Kind> kind;
			if (IsHorse(*actor)) {
				if (!horse && distance <= 600.0f) kind = Item::Kind::kHorse, horse = true;
			} else if (guards < 4 && ((FromCarriageMod(base) && Lower(actor->GetName()).find("guard") != std::string::npos && distance <= 1500.0f) ||
										 (actor->IsGuard() && distance <= 350.0f))) {
				kind = Item::Kind::kGuard, ++guards;
			} else if (FromCarriageMod(base)) {
				// A second copy of a carriage mod's driver can confuse its scripts and cannot be hired anyway.
				continue;
			} else if (!driver && distance <= 350.0f) {
				kind = Item::Kind::kDriver, driver = true;
			}
			if (!kind) continue;
			crew.items.push_back(Describe(*kind, *actor, *base, *main));
			logger::info("Carriage: will keep '{}' ({}) with the cart.", actor->GetName() ? actor->GetName() : "?",
				*kind == Item::Kind::kHorse ? "horse" : *kind == Item::Kind::kDriver ? "driver" : "guard");
		}
		logger::info("Carriage: {} cart part(s), horse {}, driver {}, {} guard(s).", std::ranges::count_if(crew.items, [](const Item& i) { return i.kind == Item::Kind::kCart; }),
			horse ? "yes" : "no", driver ? "yes" : "no", guards);
		return crew;
	}

	namespace
	{
		void RemoveCopies()
		{
			for (const auto& made : g_made) {
				if (auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(made.ref); ref && made.ref >= 0xFF000000) {
					ref->Disable();
					ref->SetDelete(true);
				}
			}
			g_made.clear();
			g_waiting.clear();
		}
	}

	void Place(const Crew& a_crew, const std::vector<Spot>& a_spots, const std::vector<RE::ObjectRefHandle>& a_enemies,
		RE::FormID a_destination)
	{
		auto* tes = RE::TES::GetSingleton();
		auto* data = RE::TESDataHandler::GetSingleton();
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* world = player ? player->GetWorldspace() : nullptr;
		if (a_crew.items.empty() || a_spots.empty() || !tes || !data || !world) return;
		RemoveCopies();  // of an earlier ambush on the same ride

		std::vector<RE::TESObjectREFR*> objects;
		tes->ForEachReferenceInRange(player, 5000.0f, [&](RE::TESObjectREFR* a_ref) {
			const auto* base = a_ref && !a_ref->IsDisabled() && !a_ref->IsDeleted() ? a_ref->GetBaseObject() : nullptr;
			if (base && (base->Is(RE::FormType::Static) || base->Is(RE::FormType::MovableStatic) || base->Is(RE::FormType::Tree) ||
							base->Is(RE::FormType::Furniture) || base->Is(RE::FormType::Container) || base->Is(RE::FormType::Activator))) {
				objects.push_back(a_ref);
			}
			return RE::BSContainer::ForEachResult::kContinue;
		});
		Spot spot = a_spots.front();
		int  fewest = 10000;
		for (const auto& candidate : a_spots) {
			if (const int blockers = Blockers(*tes, candidate, objects); blockers < fewest) {
				fewest = blockers;
				spot = candidate;
				if (!blockers) break;
			}
		}
		logger::info("Carriage: the spot chosen for the cart has {} thing(s) in the way.", fewest);
		const auto& a_position = spot.pos;
		const float a_heading = spot.heading;

		g_enemies = a_enemies;
		g_destination = a_destination;
		g_crew = a_crew;
		const float s = std::sin(a_heading), c = std::cos(a_heading);
		int         placed = 0, slot = 0;
		for (const auto& item : a_crew.items) {
			auto* form = RE::TESForm::LookupByID(item.base);
			auto* base = form ? form->As<RE::TESBoundObject>() : nullptr;
			if (!base) continue;
			auto offset = item.offset;
			// People get down and stand beside the cart instead of being dropped onto the seat.
			if (item.kind == Item::Kind::kDriver || item.kind == Item::Kind::kGuard) {
				offset = { (slot % 2 ? -1.0f : 1.0f) * 160.0f, -80.0f - 90.0f * static_cast<float>(slot / 2), 0.0f };
				++slot;
			}
			RE::NiPoint3 pos{ a_position.x + offset.x * c + offset.y * s, a_position.y - offset.x * s + offset.y * c, a_position.z };
			if (float land = 0.0f; tes->GetLandHeight(pos, land)) pos.z = land;
			pos.z += item.kind == Item::Kind::kCart ? std::min(a_crew.height, 60.0f) + offset.z : 16.0f;
			auto* cell = tes->GetCell(pos);
			if (!cell || !cell->IsExteriorCell() || !cell->IsAttached()) continue;
			const auto handle = data->CreateReferenceAtLocation(base, pos, { 0.0f, 0.0f, a_heading + item.yaw }, cell, world, nullptr, nullptr,
				RE::ObjectRefHandle{}, false, true);
			const auto ref = handle.get();
			if (!ref) continue;
			ref->SetActivationBlocked(true);  // no hiring here; activating offers to carry on
			const auto now = Clock::now();
			g_made.push_back({ ref->GetFormID(), pos });
			g_waiting.push_back({ handle, item.kind, now + std::chrono::milliseconds(2000), now + std::chrono::seconds(20) });
			++placed;
		}
		logger::info("Carriage: left {} of {} thing(s) near ({:.0f}, {:.0f}).", placed, a_crew.items.size(), a_position.x, a_position.y);
		if (placed && Settings::Get().notify) RE::SendHUDMessage::ShowHUDMessage("After the fight, speak to the driver or the horse to carry on.");
	}

	void Refresh(const Crew& a_crew)
	{
		const auto* player = RE::PlayerCharacter::GetSingleton();
		if (!player) return;
		for (const auto& handle : a_crew.originals) {
			const auto ref = handle.get();
			auto*      actor = ref ? ref->As<RE::Actor>() : nullptr;
			if (!actor || actor->IsDead() || actor->IsDisabled() || actor->IsPlayerTeammate()) continue;
			// Only out of sight.
			if (actor->GetWorldspace() == player->GetWorldspace() && actor->GetPosition().GetDistance(player->GetPosition()) < 8000.0f) continue;
			actor->Disable();
			actor->Enable(false);
			actor->EvaluatePackage();
			logger::info("Carriage: reset '{}' at the hired carriage.", actor->GetName() ? actor->GetName() : "?");
		}
	}

	void Tick(RE::PlayerCharacter* a_player)
	{
		const auto now = Clock::now();
		for (auto it = g_waiting.begin(); it != g_waiting.end();) {
			const auto ref = it->handle.get();
			if (!ref || now > it->expires) {
				it = g_waiting.erase(it);
				continue;
			}
			auto* actor = ref->As<RE::Actor>();
			if (now < it->after || !ref->Is3DLoaded() || (actor && !actor->GetCharController())) {
				++it;
				continue;
			}
			if (it->kind == Item::Kind::kCart) {
				ref->SetMotionType(RE::hkpMotion::MotionType::kKeyframed, false);  // a movable cart must not roll away
			} else if (actor && it->kind == Item::Kind::kGuard) {
				RE::Actor* target = nullptr;
				for (const auto& handle : g_enemies) {
					const auto enemy = handle.get();
					auto*      other = enemy ? enemy->As<RE::Actor>() : nullptr;
					if (!other || other->IsDead() || !other->Is3DLoaded()) continue;
					if (!target || other->GetPosition().GetDistance(actor->GetPosition()) < target->GetPosition().GetDistance(actor->GetPosition())) target = other;
				}
				if (target) actor->StartCombat(target);
			}
			it = g_waiting.erase(it);
		}

		if (g_made.empty() || !a_player || !a_player->Is3DLoaded()) return;
		const auto* cell = a_player->GetParentCell();
		if (cell && cell->IsInteriorCell()) return;
		// Everything was placed within a few hundred units of the first.
		if (a_player->GetPosition().GetDistance(g_made.front().pos) < kRemoveDistance) return;
		logger::info("Carriage: the copies left at an ambush were removed.");
		RemoveCopies();
		g_destination = 0;
	}

	Crew Remembered() { return g_crew; }

	void Install(void (*a_continue)(RE::FormID))
	{
		g_continue = a_continue;
		static ActivateSink sink;
		static bool         added = false;
		if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton(); holder && !added) {
			holder->AddEventSink<RE::TESActivateEvent>(&sink);
			added = true;
		}
	}

	void Revert()
	{
		g_destination = 0;
		g_crew = {};
		g_asking = false;
		g_made.clear();
		g_waiting.clear();
		g_enemies.clear();
	}

	void Save(SKSE::SerializationInterface* a_intfc)
	{
		if (g_made.empty() || !a_intfc->OpenRecord(kRecord, 1)) return;
		const auto count = static_cast<std::uint32_t>(g_made.size());
		a_intfc->WriteRecordData(count);
		for (const auto& made : g_made) a_intfc->WriteRecordData(made);
		if (g_destination && a_intfc->OpenRecord(kDestinationRecord, 1)) a_intfc->WriteRecordData(g_destination);
	}

	bool Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_length)
	{
		if (a_type == kDestinationRecord) {
			RE::FormID saved = 0;
			if (a_length >= sizeof(saved) && a_intfc->ReadRecordData(saved) == sizeof(saved) && !a_intfc->ResolveFormID(saved, g_destination)) g_destination = 0;
			return true;
		}
		if (a_type != kRecord) return false;
		std::uint32_t count = 0;
		if (a_length < sizeof(count)) return true;
		a_intfc->ReadRecordData(count);
		for (std::uint32_t i = 0; i < count && i < 64; ++i) {
			Made made;
			if (a_intfc->ReadRecordData(made) != sizeof(made)) break;
			if (RE::FormID resolved = 0; a_intfc->ResolveFormID(made.ref, resolved)) {
				made.ref = resolved;
				g_made.push_back(made);
			}
		}
		return true;
	}
}

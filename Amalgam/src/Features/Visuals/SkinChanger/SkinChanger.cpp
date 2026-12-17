#include "SkinChanger.h"
#include "SkinData.h"

#include <algorithm>
#include <bit>
#include <charconv>
#include <string_view>

namespace
{
	// tf2 item schema attribute indices
	constexpr int kAttrFestive = 2053;
	constexpr int kAttrTier = 2025;
	constexpr int kAttrSheen = 2014;
	constexpr int kAttrKillstreaker = 2013;
	constexpr int kAttrAustralium = 2027;
	constexpr int kAttrStyle = 542;
	constexpr int kAttrParticle = 134;
	constexpr int kAttrPaintKit = 834;	// set item texture prefab
	constexpr int kAttrWear = 725;		// set item texture wear
	constexpr int kAttrSeedLo = 866;	// set item texture seed (low)
	constexpr int kAttrSeedHi = 867;	// set item texture seed (high)
	constexpr int kAttrInspect = 731;	// show wear immediately

	struct LazySignature_t
	{
		bool bTried = false;
		uintptr_t uAddress = 0;
	};

	// signatures are resolved lazily instead of through MAKE_SIGNATURE so that a pattern
	// broken by a game update only disables the skin changer instead of failing startup
	LazySignature_t tGetItemSchema = {};
	LazySignature_t tGetAttributeDefinition = {};
	LazySignature_t tSetRuntimeAttributeValue = {};

	uintptr_t ResolveSignature(LazySignature_t& tSignature, const char* sModule, const char* sPattern)
	{
		if (!tSignature.bTried)
		{
			tSignature.uAddress = U::Memory.FindSignature(sModule, sPattern);
			tSignature.bTried = true;
		}

		return tSignature.uAddress;
	}

	void* GetSchema()
	{
		const auto uAddress = ResolveSignature(tGetItemSchema, "client.dll", "48 83 EC 28 E8 ?? ?? ?? ?? 48 83 C0 08 48 83 C4 28 C3");
		if (!uAddress)
			return nullptr;

		return reinterpret_cast<void*(__fastcall*)()>(uAddress)();
	}

	void* GetAttributeDefinition(void* pSchema, int iIndex)
	{
		const auto uAddress = ResolveSignature(tGetAttributeDefinition, "client.dll", "85 D2 78 ? 3B 91 18 03 00 00 7D ? 48 8B 81 08 03 00 00 8B D2 48 8B 04 D0 C3 33 C0 C3");
		if (!uAddress || !pSchema)
			return nullptr;

		return reinterpret_cast<void*(__fastcall*)(void*, int)>(uAddress)(pSchema, iIndex);
	}

	// The engine owns this list. Never compact or resize its storage by hand.
	struct CAttributeList {};

	int GetEconOffset(const char* sNetVar)
	{
		for (const char* sTable : { "CTFWeaponBase", "CBaseCombatWeapon", "CEconEntity" })
		{
			if (const int nOffset = U::NetVars.GetNetVar(sTable, sNetVar))
				return nOffset;
		}

		return 0;
	}

	CAttributeList* GetAttributeList(CBaseEntity* pEntity)
	{
		static int nOffset = 0;
		if (!nOffset)
		{
			nOffset = GetEconOffset("m_AttributeList");
			if (!nOffset)
				return nullptr;
		}

		return reinterpret_cast<CAttributeList*>(uintptr_t(pEntity) + nOffset);
	}

	uint16_t* GetDefIndex(CBaseEntity* pEntity)
	{
		static int nOffset = 0;
		if (!nOffset)
		{
			nOffset = GetEconOffset("m_iItemDefinitionIndex");
			if (!nOffset)
				return nullptr;
		}

		return reinterpret_cast<uint16_t*>(uintptr_t(pEntity) + nOffset);
	}

	bool Ready()
	{
		return I::EngineClient->IsInGame() && !I::EngineClient->IsDrawingLoadingImage();
	}

	bool ValidSkin(int weapon, const Skin_t& skin)
	{
		if (weapon <= 0 || weapon > 65535 || skin.iWear < 0 || skin.iWear >= SkinData::kWearCount
			|| skin.iSeed < 0 || skin.iSeed > 1000)
			return false;
		if ((skin.festive && !SkinData::Festivizable(weapon)) || skin.tier < 0 || skin.tier > 3
			|| skin.sheen < 1 || skin.sheen > 7 || skin.killstreaker < 2002 || skin.killstreaker > 2008)
			return false;
		bool knownEffect = false;
		for (const auto& effect : SkinData::kWeaponEffects)
			knownEffect |= effect.iId == skin.iEffect;
		if (!knownEffect)
			return false;
		if (skin.iPaintKit == SkinData::kOriginal)
			return true;
		if (skin.iPaintKit == SkinData::kAustralium)
			return SkinData::AussieName(weapon) != nullptr;
		if (!SkinData::Paintable(weapon))
			return false;
		for (const auto& kit : SkinData::kKits)
			if (kit.iId == skin.iPaintKit)
				return true;
		return false;
	}
}

bool CSkinChanger::Resolve()
{
	if (m_bSignaturesResolved)
		return m_bSignaturesValid;

	m_bSignaturesResolved = true;
	m_bSignaturesValid = true;

	if (!ResolveSignature(tGetItemSchema, "client.dll", "48 83 EC 28 E8 ?? ?? ?? ?? 48 83 C0 08 48 83 C4 28 C3"))
		m_bSignaturesValid = false;
	if (!ResolveSignature(tGetAttributeDefinition, "client.dll", "85 D2 78 ? 3B 91 18 03 00 00 7D ? 48 8B 81 08 03 00 00 8B D2 48 8B 04 D0 C3 33 C0 C3"))
		m_bSignaturesValid = false;
	if (!ResolveSignature(tSetRuntimeAttributeValue, "client.dll", "48 89 5C 24 10 55 56 57 48 8B EC 48 83 EC 50 44"))
		m_bSignaturesValid = false;
	if (!GetEconOffset("m_AttributeList"))
		m_bSignaturesValid = false;
	if (!GetEconOffset("m_iItemDefinitionIndex"))
		m_bSignaturesValid = false;

	if (!m_bSignaturesValid)
		SDK::Output("SkinChanger", "Failed to resolve econ signatures, skin changer disabled", { 255, 100, 100 });

	return m_bSignaturesValid;
}

void CSkinChanger::ParseConfig(const std::string& sConfig)
{
	m_mSkins.clear();

	size_t uPosition = 0;
	while (uPosition < sConfig.size())
	{
		const size_t uEnd = sConfig.find(';', uPosition);
		const std::string sEntry = sConfig.substr(uPosition, uEnd == std::string::npos ? std::string::npos : uEnd - uPosition);
		uPosition = uEnd == std::string::npos ? sConfig.size() : uEnd + 1;

		// Legacy records have four fields. A fifth stores the optional effect.
		int aValues[9] = { 0, 0, 0, 0, 0, 0, 0, 1, 2002 };
		const int count = std::count(sEntry.begin(), sEntry.end(), ':') + 1;
		if (count != 4 && count != 5 && count != 9)
			continue;
		std::string_view fields(sEntry);
		bool valid = true;
		for (int i = 0; i < count; ++i)
		{
			const auto end = fields.find(':');
			const auto field = fields.substr(0, end);
			const auto result = std::from_chars(field.data(), field.data() + field.size(), aValues[i]);
			if (result.ec != std::errc{} || result.ptr != field.data() + field.size())
			{
				valid = false;
				break;
			}
			if (end != std::string_view::npos)
				fields.remove_prefix(end + 1);
		}
		const Skin_t skin{ aValues[1], aValues[2], aValues[3], aValues[4],
			aValues[5] == 1, aValues[6], aValues[7], aValues[8] };
		if (valid && (aValues[5] == 0 || aValues[5] == 1) && !skin.Empty() && ValidSkin(aValues[0], skin))
			m_mSkins[aValues[0]] = skin;
	}
}

std::string CSkinChanger::SerializeConfig()
{
	std::string sConfig = {};
	for (const auto& [iDefIndex, tSkin] : m_mSkins)
	{
		if (tSkin.Empty())
			continue;

		sConfig += std::to_string(iDefIndex) + ':' + std::to_string(tSkin.iPaintKit) + ':'
			+ std::to_string(tSkin.iWear) + ':' + std::to_string(tSkin.iSeed);
		if (tSkin.iEffect || tSkin.festive || tSkin.tier)
			sConfig += ':' + std::to_string(tSkin.iEffect);
		if (tSkin.festive || tSkin.tier)
			sConfig += ':' + std::to_string(tSkin.festive) + ':' + std::to_string(tSkin.tier)
				+ ':' + std::to_string(tSkin.sheen) + ':' + std::to_string(tSkin.killstreaker);
		sConfig += ';';
	}

	return sConfig;
}

void CSkinChanger::SyncFromVars()
{
	const std::string& sConfig = Vars::Skins::Config.Value;
	const bool configChanged = sConfig != m_sConfig;
	if (configChanged)
	{
		m_sConfig = sConfig;
		ParseConfig(sConfig);
	}

	const int iSelected = Vars::Skins::SelectedWeapon.Value;
	const Skin_t tEditor = { Vars::Skins::PaintKit.Value, Vars::Skins::Wear.Value, Vars::Skins::Seed.Value, Vars::Skins::WeaponEffect.Value,
		Vars::Skins::Festive.Value, Vars::Skins::StreakTier.Value, Vars::Skins::Sheen.Value, Vars::Skins::Killstreaker.Value };

	if (configChanged || iSelected != m_iSelected)
	{	// switching weapons loads that weapon's stored skin into the editor
		m_iSelected = iSelected;
		if (iSelected > 0)
		{
			const auto it = m_mSkins.find(iSelected);
			const Skin_t tStored = it != m_mSkins.end() ? it->second : Skin_t{};

			Vars::Skins::PaintKit.Value = Vars::Skins::PaintKit.Map[DEFAULT_BIND] = tStored.iPaintKit;
			Vars::Skins::Wear.Value = Vars::Skins::Wear.Map[DEFAULT_BIND] = tStored.iWear;
			Vars::Skins::Seed.Value = Vars::Skins::Seed.Map[DEFAULT_BIND] = tStored.iSeed;
			Vars::Skins::WeaponEffect.Value = Vars::Skins::WeaponEffect.Map[DEFAULT_BIND] = tStored.iEffect;
			Vars::Skins::Festive.Value = Vars::Skins::Festive.Map[DEFAULT_BIND] = tStored.festive;
			Vars::Skins::StreakTier.Value = Vars::Skins::StreakTier.Map[DEFAULT_BIND] = tStored.tier;
			Vars::Skins::Sheen.Value = Vars::Skins::Sheen.Map[DEFAULT_BIND] = tStored.sheen;
			Vars::Skins::Killstreaker.Value = Vars::Skins::Killstreaker.Map[DEFAULT_BIND] = tStored.killstreaker;
			m_tEditor = tStored;
		}

		return;
	}

	if (iSelected <= 0 || tEditor == m_tEditor || !ValidSkin(iSelected, tEditor))
		return;

	m_tEditor = tEditor;
	if (tEditor.Empty())
		m_mSkins.erase(iSelected);
	else
		m_mSkins[iSelected] = tEditor;

	const std::string sNew = SerializeConfig();
	if (sNew != m_sConfig)
	{
		Vars::Skins::Config.Value = Vars::Skins::Config.Map[DEFAULT_BIND] = sNew;
		m_sConfig = sNew;
	}
}

namespace
{
	struct Update { int index; float value; void* definition = nullptr; };

	// Client effects use the packed entity handle, not the server's slot index.
	void StopAttached(CBaseEntity* owner)
	{
		if (!owner || owner->IsDormant() || !owner->GetRefEHandle().IsValid())
			return;
		CEffectData data{};
		data.m_nEntIndex = owner->GetRefEHandle().ToInt();
		H::Particles.DispatchEffect("ParticleEffectStop", data);
	}

	bool CommitUpdates(CBaseEntity* entity, std::vector<Update>& updates, bool wearable,
		bool replaceEffect, bool rebuild, int finishDefinition = 0)
	{
		if (updates.empty())
			return false;
		auto* list = wearable ? nullptr : GetAttributeList(entity);
		if (wearable)
		{
			static const int offset = U::NetVars.GetNetVar("CEconEntity", "m_AttributeList");
			if (!offset)
				return false;
			list = reinterpret_cast<CAttributeList*>(uintptr_t(entity) + offset);
		}
		auto* schema = GetSchema();
		if (!list || !schema || !tSetRuntimeAttributeValue.uAddress)
			return false;

		for (auto& update : updates)
		{
			update.definition = GetAttributeDefinition(schema, update.index);
			if (!update.definition)
				return false;
		}

		auto* def = finishDefinition ? GetDefIndex(entity) : nullptr;
		if (finishDefinition && !def)
			return false;
		if (replaceEffect)
		{
			StopAttached(entity);
			auto* local = H::Entities.GetLocal();
			if (!wearable && local && local->m_hActiveWeapon().Get() == entity)
			{
				auto* extra = entity->As<CTFWeaponBase>()->m_hExtraWearableViewModel().Get();
				StopAttached(extra ? extra : local->m_hViewModel().Get());
			}
		}

		// TF2 populates the material override and resets particle visibility
		// only on the creation path. Do not replay it on every frame/seed tick.
		const auto change = rebuild ? DATA_UPDATE_CREATED : DATA_UPDATE_DATATABLE_CHANGED;
		entity->OnPreDataChanged(change);
		const int original = def ? *def : 0;
		if (def)
			*def = static_cast<uint16_t>(finishDefinition);
		const auto set = reinterpret_cast<void(__fastcall*)(void*, void*, float)>(tSetRuntimeAttributeValue.uAddress);
		for (const auto& update : updates)
			set(list, update.definition, update.value);
		entity->OnDataChanged(change);
		if (def && *def == finishDefinition)
			*def = static_cast<uint16_t>(original);
		return true;
	}

}

void CSkinChanger::RunWearables()
{
	m_vEquipped.clear();
	m_iWearableClass = 0;
	auto* local = Vars::Skins::WearablesEnabled.Value && Ready() ? H::Entities.GetLocal() : nullptr;
	if (!local || !local->IsAlive() || local->IsDormant())
	{
		m_mWorn.clear();
		return;
	}

	const auto& config = Vars::Skins::WearableConfig.Value;
	if (config != m_sWearables)
	{
		m_sWearables = config;
		m_mWearables = Wearables::Parse(config);
	}
	m_iWearableClass = local->m_iClass();
	decltype(m_mWorn) next;
	for (auto* entity : H::Entities.GetGroup(EntityEnum::LocalCosmetics))
	{
		if (!entity || entity->IsDormant() || entity->m_hOwnerEntity().Get() != local)
			continue;
		// Resolve on CEconEntity, never reuse a weapon-specific offset.
		static const int offset = U::NetVars.GetNetVar("CEconEntity", "m_iItemDefinitionIndex");
		if (!offset)
			continue;
		const int id = *reinterpret_cast<const uint16_t*>(uintptr_t(entity) + offset);
		const Wearables::Key key{ m_iWearableClass, id };
		if (!Wearables::Find(key))
			continue;
		m_vEquipped.push_back(id);
		auto it = m_mWearables.find(key);
		const auto choice = it == m_mWearables.end() ? Wearables::Choice{} : it->second;
		const auto& handle = entity->GetRefEHandle();
		if (!handle.IsValid())
			continue;
		const int serial = handle.ToInt();
		const auto desired = std::make_pair(key, choice);
		auto old = m_mWorn.find(serial);
		if (old != m_mWorn.end() && old->second == desired)
		{
			next.emplace(serial, desired);
			continue;
		}
		const auto prior = old != m_mWorn.end() && old->second.first == key ? old->second.second : Wearables::Choice{};
		if (choice == Wearables::Choice{} && prior == Wearables::Choice{})
			continue;
		// Paint is a render-only substitution. Never mutate or clear original paint.
		if (choice.effect == prior.effect && choice.style == prior.style)
		{
			if (it != m_mWearables.end())
				next.emplace(serial, desired);
			continue;
		}
		if (!Resolve())
			continue;
		std::vector<Update> updates;
		if (choice.effect || prior.effect)
			updates.push_back({ kAttrParticle, float(choice.effect) });
		if (choice.style >= 0 || prior.style >= 0)
			updates.push_back({ kAttrStyle, float(std::max(0, choice.style)) });
		const bool changed = prior.effect != choice.effect;
		if (CommitUpdates(entity, updates, true, prior.effect && changed, changed || prior.style != choice.style))
		{
			if (it != m_mWearables.end())
				next.emplace(serial, desired);
		}
		else if (prior != Wearables::Choice{})
			next.emplace(serial, old->second);
	}
	m_mWorn.swap(next);
}

bool CSkinChanger::Apply(CBaseEntity* pWeapon, const Skin_t& tSkin, const Skin_t& previous)
{
	if (tSkin.Empty() && previous.Empty())
		return false;

	std::vector<Update> updates;
	updates.reserve(12);
	if (tSkin.festive || previous.festive)
		updates.push_back({ kAttrFestive, tSkin.festive ? 1.f : 0.f });
	if (tSkin.tier || previous.tier)
		updates.push_back({ kAttrTier, float(tSkin.tier) });
	if (tSkin.tier >= 2 || previous.tier >= 2)
		updates.push_back({ kAttrSheen, tSkin.tier >= 2 ? float(tSkin.sheen) : 0.f });
	if (tSkin.tier == 3 || previous.tier == 3)
		updates.push_back({ kAttrKillstreaker, tSkin.tier == 3 ? float(tSkin.killstreaker) : 0.f });
	if (tSkin.iPaintKit == SkinData::kAustralium)
	{
		updates.push_back({ kAttrAustralium, std::bit_cast<float>(1) });
		updates.push_back({ kAttrStyle, 1.f });
	}
	else if (tSkin.iPaintKit >= 0)
	{
		updates.push_back({ kAttrPaintKit, std::bit_cast<float>(tSkin.iPaintKit) });
		updates.push_back({ kAttrWear, SkinData::kWear[tSkin.iWear] });
		updates.push_back({ kAttrInspect, 1.f });
		updates.push_back({ kAttrSeedLo, std::bit_cast<float>(tSkin.iSeed) });
		updates.push_back({ kAttrSeedHi, 0.f });
	}
	if (previous.iPaintKit == SkinData::kAustralium && tSkin.iPaintKit != SkinData::kAustralium)
	{
		updates.push_back({ kAttrAustralium, 0.f });
		updates.push_back({ kAttrStyle, 0.f });
	}
	if (previous.iPaintKit >= 0 && tSkin.iPaintKit < 0)
		updates.push_back({ kAttrPaintKit, 0.f });
	if (tSkin.iEffect || previous.iEffect)
		updates.push_back({ kAttrParticle, static_cast<float>(tSkin.iEffect) });
	const auto* def = GetDefIndex(pWeapon);
	if (!def)
		return false;
	const int finish = tSkin.iPaintKit == SkinData::kOriginal && !tSkin.festive ? 0 : SkinData::FinishDefinition(*def);
	const bool changed = previous.iEffect != tSkin.iEffect;
	return CommitUpdates(pWeapon, updates, false, previous.iEffect && changed,
		changed || previous.iPaintKit != tSkin.iPaintKit || previous.festive != tSkin.festive || previous.tier != tSkin.tier, finish);
}

void CSkinChanger::Run()
{
	// Never walk engine-owned attribute storage to remove individual entries.
	if (!Vars::Skins::Enabled.Value || !Ready())
	{
		m_mApplied.clear();
		return;
	}

	SyncFromVars();
	if (m_mSkins.empty() && m_mApplied.empty())
	{
		m_mApplied.clear();
		return;
	}

	auto* local = H::Entities.GetLocal();
	if (!local || !local->IsAlive() || local->IsDormant())
	{
		m_mApplied.clear();
		return;
	}

	decltype(m_mApplied) next;
	for (int i = 0; i < MAX_WEAPONS; ++i)
	{
		const auto& handle = local->m_hMyWeapons()[i];
		auto* weapon = handle.Get();
		if (!weapon || weapon->IsDormant())
			continue;
		const auto* def = GetDefIndex(weapon);
		if (!def)
			continue;
		const int id = *def;
		const int key = handle.ToInt();
		if (next.contains(key))
			continue;
		const auto skin = m_mSkins.find(id);
		const Skin_t desired = skin == m_mSkins.end() ? Skin_t{} : skin->second;
		const auto previous = m_mApplied.find(key);
		const Skin_t prior = previous != m_mApplied.end() && previous->second.iDefIndex == id
			? previous->second.tSkin : Skin_t{};
		if (desired == prior)
		{
			if (!desired.Empty())
				next.emplace(key, previous->second);
			continue;
		}
		if (Resolve() && Apply(weapon, desired, prior))
		{
			if (!desired.Empty())
				next.emplace(key, Applied_t{ id, desired });
		}
		else if (!prior.Empty())
			next.emplace(key, previous->second);
	}
	m_mApplied.swap(next);
}

std::vector<HeldWeapon_t> CSkinChanger::GetHeldWeapons()
{
	std::vector<HeldWeapon_t> vWeapons = {};

	if (!Vars::Skins::Enabled.Value || !Ready())
		return vWeapons;
	auto pLocal = H::Entities.GetLocal();
	if (!pLocal || !pLocal->IsAlive() || pLocal->IsDormant())
		return vWeapons;

	for (int i = 0; i < MAX_WEAPONS; i++)
	{
		auto pWeapon = pLocal->GetWeaponFromSlot(i);
		if (!pWeapon || pWeapon->IsDormant())
			continue;

		const auto pDefIndex = GetDefIndex(pWeapon);
		if (!pDefIndex)
			continue;

		// Avoid calling the item-name virtual on a partially constructed item.
		if (*pDefIndex)
		{
			int id = *pDefIndex;
			for (const auto& entry : m_renderOverrides)
				if (entry.handle.Get() == pWeapon && entry.replacement == id)
					id = entry.original;
			const auto* info = SkinData::WeaponInfo(id);
			vWeapons.push_back({ id, info ? std::string(info->name) : "Unknown weapon #" + std::to_string(id) });
		}
	}

	return vWeapons;
}

// Present the matching upgradeable definition while TF2 resolves draw materials.
// Never persist it into network processing, loadout selection or the config key.
void CSkinChanger::BeginRender()
{
	EndRender();
	if (m_mApplied.empty() || !Vars::Skins::Enabled.Value || !Ready())
		return;
	auto* local = H::Entities.GetLocal();
	if (!local || !local->IsAlive() || local->IsDormant())
		return;
	for (int i = 0; i < MAX_WEAPONS; ++i)
	{
		const auto& handle = local->m_hMyWeapons()[i];
		auto it = m_mApplied.find(handle.ToInt());
		if (it == m_mApplied.end() || (it->second.tSkin.iPaintKit == SkinData::kOriginal && !it->second.tSkin.festive))
			continue;
		const int id = it->second.iDefIndex, replacement = SkinData::FinishDefinition(id);
		if (id == replacement)
			continue;
		auto* weapon = handle.Get();
		if (!weapon || weapon->IsDormant())
			continue;
		auto* def = GetDefIndex(weapon);
		if (!def || *def != id)
			continue;
		m_renderOverrides.push_back({ EHANDLE(handle), id, replacement });
		*def = static_cast<uint16_t>(replacement);
	}
}

void CSkinChanger::EndRender()
{
	for (const auto& entry : m_renderOverrides)
	{
		if (auto* entity = entry.handle.Get())
		{
			auto* def = GetDefIndex(entity);
			if (def && *def == entry.replacement)
				*def = static_cast<uint16_t>(entry.original);
		}
	}
	m_renderOverrides.clear();
}

// Draw-time overrides are per model. A skin family from a weapon model must
// never be applied to arms, props or an unrelated wearable.
CSkinChanger::DrawAppearance CSkinChanger::AppearanceFor(CBaseEntity* entity, int skinCount) const
{
	DrawAppearance result;
	if (!entity || (m_mWorn.empty() && m_mApplied.empty()))
		return result;
	const int serial = entity->GetRefEHandle().ToInt();
	auto worn = m_mWorn.find(serial);
	auto weapon = m_mApplied.find(serial);
	auto* local = H::Entities.GetLocal();
	if (!local || !local->IsAlive())
		return result;
	const bool blue = local->m_iTeamNum() == 3;
	if (worn != m_mWorn.end() && Vars::Skins::WearablesEnabled.Value)
	{
		const auto& [key, choice] = worn->second;
		if (local->m_iClass() != key.first || entity->m_hOwnerEntity().Get() != local)
			return result;
		if (choice.style >= 0)
			for (const auto& entry : WearableData::kStyles)
				if (entry.item == key.second && entry.id == choice.style)
				{
					result.skin = blue ? entry.blue : entry.red;
					break;
				}
		if (choice.paint)
			for (const auto& entry : WearableData::kPaints)
				if (entry.id == choice.paint)
				{
					result.tint = blue ? entry.blue : entry.red;
					break;
				}
	}
	else if (Vars::Skins::Enabled.Value)
	{
		if (entity == local->m_hViewModel().Get())
			weapon = m_mApplied.find(local->m_hActiveWeapon().ToInt());
		if (weapon == m_mApplied.end() || weapon->second.tSkin.iPaintKit != SkinData::kAustralium)
			return result;
		// Style 1 uses families 8/9 for these definitions, 2/3 for the rest.
		switch (SkinData::FinishDefinition(weapon->second.iDefIndex))
		{
		case 194: case 197: case 200: case 201: case 202:
		case 205: case 207: case 208: case 211:
			result.skin = blue ? 9 : 8;
			break;
		default:
			result.skin = blue ? 3 : 2;
		}
	}
	if (result.skin >= skinCount)
		result.skin = -1;
	return result;
}

bool CSkinChanger::IsAustraliumKill(int attacker, int victim, int definition) const
{
	if (!Vars::Skins::Enabled.Value || attacker <= 0 || victim <= 0 || attacker == victim || definition <= 0
		|| attacker != I::EngineClient->GetLocalPlayer() || I::EngineClient->IsPlayingDemo())
		return false;
	// Match the projectile's killing item, not whatever is held when it lands.
	for (const auto& [handle, applied] : m_mApplied)
		if (applied.tSkin.iPaintKit == SkinData::kAustralium
			&& SkinData::FinishDefinition(applied.iDefIndex) == SkinData::FinishDefinition(definition))
			return true;
	return false;
}

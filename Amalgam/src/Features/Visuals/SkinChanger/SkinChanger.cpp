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
	if (!local || !local->IsAlive() || local->IsDormant() || !I::EngineClient->IsInGame())
	{
		m_mWorn.clear();
		DestroySpawnedWearables();
		return;
	}

	const auto& config = Vars::Skins::WearableConfig.Value;
	if (config != m_sWearables)
	{
		m_sWearables = config;
		m_mWearables = Wearables::Parse(config);
	}
	m_iWearableClass = local->m_iClass();
	const int curTeam = local->m_iTeamNum();
	if (m_bReapplyWearables)
	{
		m_bReapplyWearables = false;
		m_iLastWearableTeam = curTeam;
		m_mWorn.clear();
		DestroySpawnedWearables();
	}
	else if (curTeam != m_iLastWearableTeam)
	{
		m_iLastWearableTeam = curTeam;
		DestroySpawnedWearables();
	}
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
	UpdateClientWearables(local, m_iWearableClass);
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

	if (m_bReapplyWeapons)
	{
		m_bReapplyWeapons = false;
		m_mApplied.clear();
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

namespace
{
	LazySignature_t tTFInventoryManager = {};
	LazySignature_t tCEconItemCtor = {};
	LazySignature_t tCEconItemAllocSite = {};
	LazySignature_t tCEconItemAddAttr = {};
	LazySignature_t tCEconItemEquip = {};
	LazySignature_t tTFWearableCreate = {};
	LazySignature_t tInitClientEntity = {};
	LazySignature_t tSetModelIndex = {};
	LazySignature_t tFollowEntity = {};

	void* GetTFInventoryManager()
	{
		const auto uAddress = ResolveSignature(tTFInventoryManager, "client.dll", "48 8D 05 ? ? ? ? C3 CC CC CC CC CC CC CC CC 48 83 EC 38 4C 8D 0D");
		if (!uAddress)
			return nullptr;
		return reinterpret_cast<void*(__fastcall*)()>(uAddress)();
	}

	void* GetLocalPlayerInventory()
	{
		auto* pMgr = GetTFInventoryManager();
		return pMgr ? reinterpret_cast<void*>(uintptr_t(pMgr) + 0x198) : nullptr;
	}

	void* AllocAndConstructEconItem()
	{
		const auto uAllocSite = ResolveSignature(tCEconItemAllocSite, "client.dll", "B9 80 00 00 00 E8 ? ? ? ? 4C 8B F0 48 85 C0");
		const auto uCtor = ResolveSignature(tCEconItemCtor, "client.dll", "48 89 5C 24 ? 57 48 83 EC 20 48 8D 05 ? ? ? ? 48 8B F9 48 89 01 48 83 C1 08 E8 ? ? ? ? 48 8B 5C 24 30 48 8D 05");
		if (!uAllocSite || !uCtor)
			return nullptr;

		// Resolve relative CALL at uAllocSite + 5 (B9 80 00 00 00 E8 <rel32>)
		const int32_t iRel = *reinterpret_cast<const int32_t*>(uAllocSite + 6);
		const uintptr_t uAllocFn = uAllocSite + 10 + iRel;
		void* pMem = reinterpret_cast<void*(__fastcall*)(size_t)>(uAllocFn)(0x80);
		if (!pMem)
			return nullptr;

		return reinterpret_cast<void*(__fastcall*)(void*)>(uCtor)(pMem);
	}

	void AddEconAttributeRaw(void* pEconItem, uint16_t uAttrDef, uint32_t uRawValue)
	{
		const auto uFn = ResolveSignature(tCEconItemAddAttr, "client.dll", "40 53 48 83 EC 20 48 8B D9 48 8B 49 78 48 85 C9 74 05 8B 41 10");
		if (!uFn || !pEconItem)
			return;
		void* pAttr = reinterpret_cast<void*(__fastcall*)(void*)>(uFn)(pEconItem);
		if (!pAttr)
			return;
		*reinterpret_cast<uint16_t*>(uintptr_t(pAttr) + 0x0) = uAttrDef;
		*reinterpret_cast<uint64_t*>(uintptr_t(pAttr) + 0x8) = 0;
		*reinterpret_cast<uint32_t*>(uintptr_t(pAttr) + 0x8) = uRawValue;
	}

	void AddEconAttributeFloat(void* pEconItem, uint16_t uAttrDef, float flValue)
	{
		AddEconAttributeRaw(pEconItem, uAttrDef, std::bit_cast<uint32_t>(flValue));
	}

	void EquipEconItem(void* pEconItem, uint16_t unClass, uint16_t unSlot)
	{
		const auto uFn = ResolveSignature(tCEconItemEquip, "client.dll", "48 89 5C 24 10 48 89 6C 24 18 48 89 74 24 20 57 48 83 EC 20 0F B6 41 5F 41 0F B7 E8 0F B7 FA");
		if (!uFn || !pEconItem)
			return;
		reinterpret_cast<void(__fastcall*)(void*, uint16_t, uint16_t)>(uFn)(pEconItem, unClass, unSlot);
	}

	CBaseEntity* CreateTFWearable()
	{
		const auto uFn = ResolveSignature(tTFWearableCreate, "client.dll", "48 83 EC 28 B9 E0 0E 00 00 E8 ? ? ? ? 48 85 C0 74 0C 48 8B C8 48 83 C4 28 E9 C1 FD FF FF");
		if (!uFn)
			return nullptr;
		return reinterpret_cast<CBaseEntity*(__fastcall*)()>(uFn)();
	}

	bool InitializeAsClientEntity(CBaseEntity* pEnt, const char* pszModel, int renderGroup)
	{
		const auto uFn = ResolveSignature(tInitClientEntity, "client.dll", "48 89 5C 24 08 48 89 74 24 18 57 48 83 EC 20 41 8B F0 48 8B D9 48 85 D2 74 26");
		if (!uFn || !pEnt)
			return false;
		return reinterpret_cast<bool(__fastcall*)(CBaseEntity*, const char*, int)>(uFn)(pEnt, pszModel, renderGroup);
	}

	void SetEntityModelIndex(CBaseEntity* pEnt, int iModelIndex)
	{
		const auto uFn = ResolveSignature(tSetModelIndex, "client.dll", "48 89 5C 24 10 57 48 83 EC 20 66 89 91 CC 00 00 00");
		if (!uFn || !pEnt)
			return;
		reinterpret_cast<void(__fastcall*)(CBaseEntity*, int)>(uFn)(pEnt, iModelIndex);
	}

	void FollowEntity(CBaseEntity* pEnt, CBaseEntity* pTarget, bool bBoneMerge)
	{
		const auto uFn = ResolveSignature(tFollowEntity, "client.dll", "48 89 5C 24 08 57 48 83 EC 20 41 0F B6 F8 48 8B D9 48 85 D2 74 5C 45 33 C0");
		if (!uFn || !pEnt)
			return;
		reinterpret_cast<void(__fastcall*)(CBaseEntity*, CBaseEntity*, bool)>(uFn)(pEnt, pTarget, bBoneMerge);
	}

	bool IsEconItemEquippedOnClass(void* pEconItem, int iClass)
	{
		if (!pEconItem || iClass <= 0)
			return false;
		const auto flags = *reinterpret_cast<const uint8_t*>(uintptr_t(pEconItem) + 0x5F);
		if (flags & 0x2)
		{
			const auto eqClass = *reinterpret_cast<const uint16_t*>(uintptr_t(pEconItem) + 0x60);
			const auto eqSlot = *reinterpret_cast<const uint16_t*>(uintptr_t(pEconItem) + 0x62);
			return eqClass == uint16_t(iClass) && eqSlot != 0xFFFF;
		}
		const uintptr_t pCustom = *reinterpret_cast<const uintptr_t*>(uintptr_t(pEconItem) + 0x78);
		if (pCustom)
		{
			const int count = *reinterpret_cast<const int*>(pCustom + 0x48);
			const uintptr_t base = *reinterpret_cast<const uintptr_t*>(pCustom + 0x38);
			for (int i = 0; i < count && base; ++i)
			{
				const auto c = *reinterpret_cast<const uint16_t*>(base + i * 4);
				const auto s = *reinterpret_cast<const uint16_t*>(base + i * 4 + 2);
				if (c == uint16_t(iClass) && s != 0xFFFF)
					return true;
			}
		}
		return false;
	}

	bool IsEconItemEquippedInSlot(void* pEconItem, uint16_t unClass, uint16_t unSlot)
	{
		if (!pEconItem || unClass == 0 || unSlot == 0xFFFF)
			return false;
		const auto flags = *reinterpret_cast<const uint8_t*>(uintptr_t(pEconItem) + 0x5F);
		if (flags & 0x2)
		{
			const auto eqClass = *reinterpret_cast<const uint16_t*>(uintptr_t(pEconItem) + 0x60);
			const auto eqSlot = *reinterpret_cast<const uint16_t*>(uintptr_t(pEconItem) + 0x62);
			return eqClass == unClass && eqSlot == unSlot;
		}
		const uintptr_t pCustom = *reinterpret_cast<const uintptr_t*>(uintptr_t(pEconItem) + 0x78);
		if (pCustom)
		{
			const int count = *reinterpret_cast<const int*>(pCustom + 0x48);
			const uintptr_t base = *reinterpret_cast<const uintptr_t*>(pCustom + 0x38);
			for (int i = 0; i < count && base; ++i)
			{
				const auto c = *reinterpret_cast<const uint16_t*>(base + i * 4);
				const auto s = *reinterpret_cast<const uint16_t*>(base + i * 4 + 2);
				if (c == unClass && s == unSlot)
					return true;
			}
		}
		return false;
	}

	// Removes the equipped entry for unClass, matching CEconItem::Equip's removal prologue.
	bool UnequipEconItemFromClass(void* pEconItem, uint16_t unClass)
	{
		if (!pEconItem || unClass == 0)
			return false;
		auto* pFlags = reinterpret_cast<uint8_t*>(uintptr_t(pEconItem) + 0x5F);
		if (*pFlags & 0x2)
		{
			if (*reinterpret_cast<const uint16_t*>(uintptr_t(pEconItem) + 0x60) == unClass)
			{
				*pFlags &= ~uint8_t(0x2);
				*reinterpret_cast<uint16_t*>(uintptr_t(pEconItem) + 0x60) = 0;
				*reinterpret_cast<uint16_t*>(uintptr_t(pEconItem) + 0x62) = 0xFFFF;
				return true;
			}
			return false;
		}
		const uintptr_t pCustom = *reinterpret_cast<const uintptr_t*>(uintptr_t(pEconItem) + 0x78);
		if (!pCustom)
			return false;
		auto* pCount = reinterpret_cast<int*>(pCustom + 0x48);
		const uintptr_t base = *reinterpret_cast<const uintptr_t*>(pCustom + 0x38);
		for (int i = 0; i < *pCount && base; ++i)
		{
			if (*reinterpret_cast<const uint16_t*>(base + i * 4) == unClass)
			{
				if (i < *pCount - 1)
					*reinterpret_cast<uint32_t*>(base + i * 4) = *reinterpret_cast<const uint32_t*>(base + (*pCount - 1) * 4);
				--(*pCount);
				return true;
			}
		}
		return false;
	}

	uint32_t FindFreeBackpackSlot(CGCClientSharedObjectTypeCache* pTypeCache)
	{
		std::vector<bool> used(1024, false);
		if (pTypeCache)
		{
			const int nCount = pTypeCache->GetCacheCount();
			const auto pBase = *reinterpret_cast<uintptr_t*>(uintptr_t(pTypeCache) + 8);
			for (int i = 0; i < nCount && pBase; ++i)
			{
				const auto pObj = *reinterpret_cast<uintptr_t*>(pBase + 8 * uintptr_t(i));
				if (!pObj)
					continue;
				const uint32_t slot = *reinterpret_cast<const uint32_t*>(pObj + 0x54) & 0xFFFFu;
				if (slot > 0 && slot < used.size())
					used[slot] = true;
			}
		}
		for (uint32_t s = 1; s < used.size(); ++s)
		{
			if (!used[s])
				return s;
		}
		return 1;
	}

	struct ParsedRecord_t
	{
		int iDefIndex = 0;
		int iQuality = 6; // Unique
		int iStyle = -1;
		bool bWearable = false;
		// Weapon fields
		int iPaintKit = -1;
		int iWear = 0;
		int iSeed = 0;
		int iEffect = 0;
		bool bFestive = false;
		int iTier = 0;
		int iSheen = 1;
		int iKillstreaker = 2002;
		// Wearable fields
		int iPaint = 0;
	};

	bool ParseRecordMeta(const LocalInventory::Item& item, ParsedRecord_t& out)
	{
		out = {};
		out.bWearable = item.wearable;

		if (item.wearable)
		{
			auto parsed = Wearables::Parse(item.record);
			if (parsed.empty())
				return false;
			const auto& [key, choice] = *parsed.begin();
			out.iDefIndex = key.second;
			out.iStyle = choice.style;
			out.iEffect = choice.effect;
			out.iPaint = choice.paint;
			if (choice.effect > 0)
				out.iQuality = 5; // Unusual
			return out.iDefIndex > 0;
		}

		// Weapon record: defIndex:paintKit:wear:seed[:effect[:festive:tier:sheen:killstreaker]]
		std::string_view sv = item.record;
		auto nextInt = [&sv](int& dst) -> bool
		{
			if (sv.empty())
				return false;
			const auto sep = sv.find(':');
			const auto tok = sv.substr(0, sep);
			sv.remove_prefix(sep == sv.npos ? sv.size() : sep + 1);
			const auto res = std::from_chars(tok.data(), tok.data() + tok.size(), dst);
			return res.ec == std::errc{} && res.ptr == tok.data() + tok.size();
		};
		int festive = 0;
		if (!nextInt(out.iDefIndex) || out.iDefIndex <= 0)
			return false;
		out.iDefIndex = SkinData::FinishDefinition(out.iDefIndex);
		nextInt(out.iPaintKit);
		nextInt(out.iWear);
		nextInt(out.iSeed);
		nextInt(out.iEffect);
		if (nextInt(festive))
			out.bFestive = (festive == 1);
		nextInt(out.iTier);
		nextInt(out.iSheen);
		nextInt(out.iKillstreaker);
		out.iWear = std::clamp(out.iWear, 0, int(std::size(SkinData::kWear)) - 1);

		if (out.iEffect > 0)
			out.iQuality = 5; // Unusual
		else if (out.iPaintKit == SkinData::kAustralium)
			out.iQuality = 11; // Strange (Australium)
		else if (out.iPaintKit >= 0)
			out.iQuality = 15; // Decorated
		return true;
	}
}

bool CSkinChanger::SpawnBackpackItem(const LocalInventory::Item& item, int iQualityOverride)
{
	if (!I::TFGCClientSystem || !I::SteamUser)
		return false;

	auto* pSOCache = I::TFGCClientSystem->m_pSOCache();
	if (!pSOCache)
		return false;

	auto* pTypeCache = pSOCache->FindTypeCache(1); // k_EEconTypeItem
	auto* pInv = GetLocalPlayerInventory();
	if (!pTypeCache || !pInv)
		return false;

	ParsedRecord_t meta{};
	if (!ParseRecordMeta(item, meta))
		return false;
	if (iQualityOverride > 0)
		meta.iQuality = iQualityOverride;

	for (const auto& existing : m_vBackpackItems)
	{
		if (existing.item.record == item.record && existing.item.wearable == item.wearable)
			return true;
	}

	void* pEconItem = AllocAndConstructEconItem();
	if (!pEconItem)
		return false;

	const uint64_t ownerSteamID = *reinterpret_cast<const uint64_t*>(uintptr_t(pInv) + 0x8);
	const uint64_t uItemID = kFakeItemBase + m_uNextFakeID++;
	const uint32_t uSlot = FindFreeBackpackSlot(pTypeCache);

	*reinterpret_cast<uint64_t*>(uintptr_t(pEconItem) + 0x48) = uItemID;
	*reinterpret_cast<uint32_t*>(uintptr_t(pEconItem) + 0x50) = uint32_t(ownerSteamID & 0xFFFFFFFFu);
	*reinterpret_cast<uint32_t*>(uintptr_t(pEconItem) + 0x54) = uSlot;
	*reinterpret_cast<uint16_t*>(uintptr_t(pEconItem) + 0x58) = uint16_t(meta.iDefIndex);
	*reinterpret_cast<uint8_t*>(uintptr_t(pEconItem) + 0x5A) = 100;
	*reinterpret_cast<uint8_t*>(uintptr_t(pEconItem) + 0x5B) = uint8_t(meta.iQuality);
	*reinterpret_cast<uint8_t*>(uintptr_t(pEconItem) + 0x5C) = 0;
	*reinterpret_cast<uint8_t*>(uintptr_t(pEconItem) + 0x5D) = 0;
	*reinterpret_cast<uint8_t*>(uintptr_t(pEconItem) + 0x5E) = uint8_t(meta.iStyle >= 0 ? meta.iStyle : 0);
	*reinterpret_cast<uint16_t*>(uintptr_t(pEconItem) + 0x60) = 0;
	*reinterpret_cast<uint16_t*>(uintptr_t(pEconItem) + 0x62) = 0xFFFF;

	// Attach dynamic attributes before SOCreated so TF2 generates the full name,
	// tooltip/description, quality styling, and 3D icon preview automatically.
	if (meta.bWearable)
	{
		if (meta.iPaint > 0)
		{
			for (const auto& entry : WearableData::kPaints)
			{
				if (entry.id == meta.iPaint)
				{
					AddEconAttributeFloat(pEconItem, 142, float(entry.red));
					if (entry.blue != entry.red)
						AddEconAttributeFloat(pEconItem, 261, float(entry.blue));
					break;
				}
			}
		}
		if (meta.iEffect > 0)
			AddEconAttributeFloat(pEconItem, kAttrParticle, float(meta.iEffect));
		if (meta.iStyle >= 0)
			AddEconAttributeFloat(pEconItem, kAttrStyle, float(meta.iStyle));
	}
	else
	{
		if (meta.bFestive)
			AddEconAttributeFloat(pEconItem, kAttrFestive, 1.f);
		if (meta.iTier > 0)
			AddEconAttributeFloat(pEconItem, kAttrTier, float(meta.iTier));
		if (meta.iTier >= 2)
			AddEconAttributeFloat(pEconItem, kAttrSheen, float(meta.iSheen));
		if (meta.iTier == 3)
			AddEconAttributeFloat(pEconItem, kAttrKillstreaker, float(meta.iKillstreaker));
		if (meta.iPaintKit == SkinData::kAustralium)
		{
			AddEconAttributeRaw(pEconItem, kAttrAustralium, 1u);
			AddEconAttributeFloat(pEconItem, kAttrStyle, 1.f);
		}
		else if (meta.iPaintKit >= 0)
		{
			AddEconAttributeRaw(pEconItem, kAttrPaintKit, uint32_t(meta.iPaintKit));
			AddEconAttributeFloat(pEconItem, kAttrWear, SkinData::kWear[meta.iWear]);
			AddEconAttributeFloat(pEconItem, kAttrInspect, 1.f);
			AddEconAttributeRaw(pEconItem, kAttrSeedLo, uint32_t(meta.iSeed));
			AddEconAttributeRaw(pEconItem, kAttrSeedHi, 0u);
		}
		if (meta.iEffect > 0)
			AddEconAttributeFloat(pEconItem, kAttrParticle, float(meta.iEffect));
	}

	U::Memory.CallVirtual<2, bool>(pTypeCache, pEconItem); // AddObject
	U::Memory.CallVirtual<0, void>(pInv, &ownerSteamID, pEconItem, 4); // SOCreated (eSOCacheEvent_Incremental = 4)

	m_vBackpackItems.push_back({ uItemID, pEconItem, item, meta.iDefIndex, meta.iQuality, meta.iStyle });
	return true;
}

bool CSkinChanger::RemoveBackpackItem(uint64_t uItemID)
{
	auto it = std::find_if(m_vBackpackItems.begin(), m_vBackpackItems.end(),
		[uItemID](const BackpackEntry_t& e) { return e.uItemID == uItemID; });
	if (it == m_vBackpackItems.end())
		return false;

	if (I::TFGCClientSystem && I::SteamUser && it->pEconItem)
	{
		if (auto* pSOCache = I::TFGCClientSystem->m_pSOCache())
		{
			auto* pTypeCache = pSOCache->FindTypeCache(1);
			auto* pInv = GetLocalPlayerInventory();
			if (pInv)
			{
				const uint64_t ownerSteamID = *reinterpret_cast<const uint64_t*>(uintptr_t(pInv) + 0x8);
				U::Memory.CallVirtual<4, void>(pInv, &ownerSteamID, it->pEconItem, 4); // SODestroyed (eSOCacheEvent_Incremental = 4)
			}
			if (pTypeCache)
				U::Memory.CallVirtual<4, void>(pTypeCache, it->pEconItem); // RemoveObject
		}
	}

	m_vBackpackItems.erase(it);
	DestroySpawnedWearables();
	return true;
}

int CSkinChanger::SyncBackpackFromInventory()
{
	int spawned = 0;
	for (const auto& item : LocalInventory::Read(Vars::Skins::LocalInventory.Value))
	{
		if (SpawnBackpackItem(item))
			++spawned;
	}
	return spawned;
}

void CSkinChanger::ClearBackpackItems()
{
	m_mActiveFakeSlot.clear();
	DestroySpawnedWearables();
	RestoreOwnedItemQualities();
	while (!m_vBackpackItems.empty())
		RemoveBackpackItem(m_vBackpackItems.back().uItemID);
}

std::vector<CSkinChanger::OwnedItem_t> CSkinChanger::GetOwnedBackpackItems() const
{
	std::vector<OwnedItem_t> result;
	if (!I::TFGCClientSystem)
		return result;
	auto* pSOCache = I::TFGCClientSystem->m_pSOCache();
	if (!pSOCache)
		return result;
	auto* pTypeCache = pSOCache->FindTypeCache(1); // k_EEconTypeItem
	if (!pTypeCache)
		return result;

	const int nCount = pTypeCache->GetCacheCount();
	const auto pBase = *reinterpret_cast<uintptr_t*>(uintptr_t(pTypeCache) + 8);
	for (int i = 0; i < nCount && pBase; ++i)
	{
		const auto pObj = *reinterpret_cast<uintptr_t*>(pBase + 8 * uintptr_t(i));
		if (!pObj)
			continue;
		const uint64_t uID = *reinterpret_cast<const uint64_t*>(pObj + 0x48);
		if (uID >= kFakeItemBase)
			continue;
		const int iDef = *reinterpret_cast<const uint16_t*>(pObj + 0x58);
		const int iQual = *reinterpret_cast<const uint8_t*>(pObj + 0x5B);
		std::string name;
		if (const auto* w = SkinData::WeaponInfo(iDef))
			name = w->name;
		else
		{
			switch (iDef)
			{
			case 57: name = "The Razorback"; break;
			case 131: name = "The Chargin' Targe"; break;
			case 133: name = "The Gunboats"; break;
			case 231: name = "Darwin's Danger Shield"; break;
			case 405: name = "Ali Baba's Wee Booties"; break;
			case 406: name = "The Splendid Screen"; break;
			case 444: name = "The Mantreads"; break;
			case 608: name = "The Bootlegger"; break;
			case 642: name = "The Cozy Camper"; break;
			case 1099: name = "The Tide Turner"; break;
			case 1101: name = "The B.A.S.E. Jumper"; break;
			default: break;
			}
			if (name.empty())
			{
				for (const auto& h : WearableData::kItems)
				{
					if (h.id == iDef)
					{
						name = h.name;
						break;
					}
				}
			}
			if (name.empty())
				name = "Item #" + std::to_string(iDef);
		}
		result.push_back({ uID, iDef, iQual, std::move(name) });
	}
	std::sort(result.begin(), result.end(), [](const OwnedItem_t& a, const OwnedItem_t& b) {
		return a.sName < b.sName;
	});
	return result;
}

bool CSkinChanger::SetOwnedItemQuality(uint64_t uItemID, int iQuality)
{
	if (!I::TFGCClientSystem || uItemID >= kFakeItemBase || iQuality < 0 || iQuality > 15)
		return false;
	auto* pSOCache = I::TFGCClientSystem->m_pSOCache();
	auto* pInv = GetLocalPlayerInventory();
	if (!pSOCache || !pInv)
		return false;
	auto* pTypeCache = pSOCache->FindTypeCache(1);
	if (!pTypeCache)
		return false;

	const int nCount = pTypeCache->GetCacheCount();
	const auto pBase = *reinterpret_cast<uintptr_t*>(uintptr_t(pTypeCache) + 8);
	for (int i = 0; i < nCount && pBase; ++i)
	{
		const auto pObj = *reinterpret_cast<uintptr_t*>(pBase + 8 * uintptr_t(i));
		if (!pObj)
			continue;
		if (*reinterpret_cast<const uint64_t*>(pObj + 0x48) != uItemID)
			continue;
		auto* pQual = reinterpret_cast<uint8_t*>(pObj + 0x5B);
		if (m_mOriginalQualities.find(uItemID) == m_mOriginalQualities.end())
			m_mOriginalQualities[uItemID] = *pQual;
		m_mQualityOverrides[uItemID] = uint8_t(iQuality);
		*pQual = uint8_t(iQuality);
		const uint64_t ownerSteamID = *reinterpret_cast<const uint64_t*>(uintptr_t(pInv) + 0x8);
		U::Memory.CallVirtual<2, void>(pInv, &ownerSteamID, reinterpret_cast<void*>(pObj), 4); // SOUpdated
		return true;
	}
	return false;
}

void CSkinChanger::RestoreOwnedItemQualities()
{
	m_mQualityOverrides.clear();
	if (m_mOriginalQualities.empty())
		return;
	if (I::TFGCClientSystem)
	{
		auto* pSOCache = I::TFGCClientSystem->m_pSOCache();
		auto* pInv = GetLocalPlayerInventory();
		auto* pTypeCache = pSOCache ? pSOCache->FindTypeCache(1) : nullptr;
		if (pTypeCache && pInv)
		{
			const uint64_t ownerSteamID = *reinterpret_cast<const uint64_t*>(uintptr_t(pInv) + 0x8);
			const int nCount = pTypeCache->GetCacheCount();
			const auto pBase = *reinterpret_cast<uintptr_t*>(uintptr_t(pTypeCache) + 8);
			for (int i = 0; i < nCount && pBase; ++i)
			{
				const auto pObj = *reinterpret_cast<uintptr_t*>(pBase + 8 * uintptr_t(i));
				if (!pObj)
					continue;
				const uint64_t uID = *reinterpret_cast<const uint64_t*>(pObj + 0x48);
				auto it = m_mOriginalQualities.find(uID);
				if (it != m_mOriginalQualities.end())
				{
					*reinterpret_cast<uint8_t*>(pObj + 0x5B) = it->second;
					U::Memory.CallVirtual<2, void>(pInv, &ownerSteamID, reinterpret_cast<void*>(pObj), 4);
				}
			}
		}
	}
	m_mOriginalQualities.clear();
}

void CSkinChanger::DestroySpawnedWearables()
{
	for (auto& sw : m_vSpawnedWearables)
	{
		if (sw.hEntity.Get())
		{
			auto* pEnt = sw.hEntity.Get();
			// IClientNetworkable lives at pEnt + 0x10; Release() is vtable[1].
			auto* pNet = reinterpret_cast<void*>(uintptr_t(pEnt) + 0x10);
			U::Memory.CallVirtual<1, void>(pNet);
		}
		if (sw.bDynamicModel && sw.iModelIndex != -1 && I::ModelInfoClient)
			I::ModelInfoClient->ReleaseDynamicModel(sw.iModelIndex);
	}
	m_vSpawnedWearables.clear();
}

void CSkinChanger::UpdateClientWearables(CBaseEntity* pLocal, int iClass)
{
	if (!pLocal || iClass <= 0 || !I::ModelInfoClient || !I::EngineClient->IsInGame())
	{
		DestroySpawnedWearables();
		return;
	}

	std::vector<const BackpackEntry_t*> desired;
	for (const auto& entry : m_vBackpackItems)
	{
		if (!entry.item.wearable || !entry.pEconItem)
			continue;
		if (!IsEconItemEquippedOnClass(entry.pEconItem, iClass))
			continue;
		// Skip if the server already spawned an owned copy of this exact hat.
		if (std::find(m_vEquipped.begin(), m_vEquipped.end(), entry.iDefIndex) != m_vEquipped.end())
			continue;
		desired.push_back(&entry);
	}

	static const int offTeam = U::NetVars.GetNetVar("CBaseEntity", "m_iTeamNum");
	const int curTeam = offTeam ? *reinterpret_cast<const int*>(uintptr_t(pLocal) + offTeam) : 2;
	bool same = (desired.size() == m_vSpawnedWearables.size());
	for (size_t i = 0; same && i < desired.size(); ++i)
	{
		const auto& sw = m_vSpawnedWearables[i];
		if (sw.uItemID != desired[i]->uItemID || sw.iClass != iClass || sw.iTeam != curTeam || !sw.hEntity.Get())
			same = false;
	}
	if (same)
	{
		// Keep spawned wearables registered in m_mWorn for render-only paint tint.
		for (size_t i = 0; i < desired.size(); ++i)
		{
			ParsedRecord_t meta{};
			if (ParseRecordMeta(desired[i]->item, meta))
			{
				const auto serial = m_vSpawnedWearables[i].hEntity.ToInt();
				m_mWorn[serial] = { { iClass, meta.iDefIndex }, { meta.iPaint, meta.iEffect, meta.iStyle } };
			}
		}
		return;
	}

	DestroySpawnedWearables();
	if (desired.empty())
		return;

	static const int offOwner = U::NetVars.GetNetVar("CBaseEntity", "m_hOwnerEntity");
	static const int offSkin = U::NetVars.GetNetVar("CBaseAnimating", "m_nSkin");
	static const int offDef = U::NetVars.GetNetVar("CEconEntity", "m_iItemDefinitionIndex");
	static const int offInit = U::NetVars.GetNetVar("CEconEntity", "m_bInitialized");
	static const int offValid = U::NetVars.GetNetVar("CEconEntity", "m_bValidatedAttachedEntity");
	static const int offQual = U::NetVars.GetNetVar("CEconEntity", "m_iEntityQuality");
	static const int offLvl = U::NetVars.GetNetVar("CEconEntity", "m_iEntityLevel");
	static const int offAcct = U::NetVars.GetNetVar("CEconEntity", "m_iAccountID");

	const int iTeam = curTeam;

	for (const auto* pEntry : desired)
	{
		// CEconItem::GetStaticData() is IEconItemInterface (pEconItem + 8) vtable[6].
		auto* pDef = U::Memory.CallVirtual<6, void*>(reinterpret_cast<void*>(uintptr_t(pEntry->pEconItem) + 8));
		if (!pDef)
			continue;
		// CTFItemDefinition::GetPlayerDisplayModel(int iClass) is vtable[11].
		const char* pszModel = U::Memory.CallVirtual<11, const char*>(pDef, iClass);
		if (!pszModel || !*pszModel)
			pszModel = U::Memory.CallVirtual<11, const char*>(pDef, 0);
		if (!pszModel || !*pszModel)
			continue;

		int iModel = I::ModelInfoClient->GetModelIndex(pszModel);
		bool bDynamic = false;
		if (iModel == -1)
		{
			iModel = I::ModelInfoClient->RegisterDynamicModel(pszModel, true);
			if (iModel != -1)
			{
				I::ModelInfoClient->AddRefDynamicModel(iModel);
				bDynamic = true;
			}
		}
		if (iModel == -1)
			continue;

		CBaseEntity* pWearable = CreateTFWearable();
		if (!pWearable)
		{
			if (bDynamic)
				I::ModelInfoClient->ReleaseDynamicModel(iModel);
			continue;
		}
		if (!InitializeAsClientEntity(pWearable, nullptr, 0))
		{
			U::Memory.CallVirtual<1, void>(reinterpret_cast<void*>(uintptr_t(pWearable) + 0x10));
			if (bDynamic)
				I::ModelInfoClient->ReleaseDynamicModel(iModel);
			continue;
		}

		SetEntityModelIndex(pWearable, iModel);
		if (offOwner)
			*reinterpret_cast<int*>(uintptr_t(pWearable) + offOwner) = pLocal->GetRefEHandle().ToInt();
		if (offTeam)
			*reinterpret_cast<int*>(uintptr_t(pWearable) + offTeam) = iTeam;
		if (offSkin)
			*reinterpret_cast<int*>(uintptr_t(pWearable) + offSkin) = (iTeam == 3 ? 1 : 0);
		if (offDef)
			*reinterpret_cast<uint16_t*>(uintptr_t(pWearable) + offDef) = uint16_t(pEntry->iDefIndex);
		if (offInit)
			*reinterpret_cast<bool*>(uintptr_t(pWearable) + offInit) = true;
		if (offValid)
			*reinterpret_cast<bool*>(uintptr_t(pWearable) + offValid) = true;
		if (offQual)
			*reinterpret_cast<int*>(uintptr_t(pWearable) + offQual) = pEntry->iQuality;
		if (offLvl)
			*reinterpret_cast<int*>(uintptr_t(pWearable) + offLvl) = 100;
		if (offAcct)
			*reinterpret_cast<uint32_t*>(uintptr_t(pWearable) + offAcct) = *reinterpret_cast<const uint32_t*>(uintptr_t(pEntry->pEconItem) + 0x50);

		FollowEntity(pWearable, pLocal, true);

		ParsedRecord_t meta{};
		if (ParseRecordMeta(pEntry->item, meta) && Resolve())
		{
			std::vector<Update> updates;
			if (meta.iEffect > 0)
				updates.push_back({ kAttrParticle, float(meta.iEffect) });
			if (meta.iStyle >= 0)
				updates.push_back({ kAttrStyle, float(meta.iStyle) });
			if (meta.iPaint > 0)
			{
				for (const auto& pe : WearableData::kPaints)
				{
					if (pe.id == meta.iPaint)
					{
						updates.push_back({ 142, float(pe.red) });
						if (pe.blue != pe.red)
							updates.push_back({ 261, float(pe.blue) });
						break;
					}
				}
			}
			CommitUpdates(pWearable, updates, true, false, true);
		}
		else
		{
			pWearable->OnPreDataChanged(DATA_UPDATE_CREATED);
			pWearable->OnDataChanged(DATA_UPDATE_CREATED);
		}

		// C_BaseEntity::UpdateVisibility is vtable[91].
		U::Memory.CallVirtual<91, void>(pWearable);

		const auto& ref = pWearable->GetRefEHandle();
		if (ref.IsValid())
		{
			EHANDLE hEnt{};
			*reinterpret_cast<int*>(&hEnt) = ref.ToInt();
			m_vSpawnedWearables.push_back({ pEntry->uItemID, iClass, iTeam, pEntry->iDefIndex, iModel, bDynamic, hEnt });
			if (ParseRecordMeta(pEntry->item, meta))
				m_mWorn[ref.ToInt()] = { { iClass, meta.iDefIndex }, { meta.iPaint, meta.iEffect, meta.iStyle } };
		}
	}
}

void CSkinChanger::UnequipFakeItemsInSlot(void* pPlayerInventory, uint16_t unClass, uint16_t unSlot)
{
	if (!pPlayerInventory)
		return;
	const uint64_t ownerSteamID = *reinterpret_cast<const uint64_t*>(uintptr_t(pPlayerInventory) + 0x8);
	bool removedWearable = false;
	for (auto& entry : m_vBackpackItems)
	{
		if (!entry.pEconItem)
			continue;
		if (IsEconItemEquippedInSlot(entry.pEconItem, unClass, unSlot))
		{
			if (UnequipEconItemFromClass(entry.pEconItem, unClass))
			{
				U::Memory.CallVirtual<2, void>(pPlayerInventory, &ownerSteamID, entry.pEconItem, 4); // SOUpdated
				if (entry.item.wearable)
					removedWearable = true;
			}
		}
	}
	if (removedWearable)
		DestroySpawnedWearables();
}

void CSkinChanger::InvalidateApplied()
{
	m_bReapplyWeapons = true;
	m_bReapplyWearables = true;
}

void CSkinChanger::OnSOUpdated(void* pEconItem, std::vector<uint32_t>& vStrippedSlots)
{
	if (!pEconItem || (m_mActiveFakeSlot.empty() && m_mQualityOverrides.empty()))
		return;
	// CSharedObject::GetTypeID() is vtable[1]; k_EEconTypeItem == 1.
	if (U::Memory.CallVirtual<1, int>(pEconItem) != 1)
		return;
	const uint64_t uID = *reinterpret_cast<const uint64_t*>(uintptr_t(pEconItem) + 0x48);
	if (uID >= kFakeItemBase)
		return;

	// Re-apply local quality override (e.g. Collector's Gunboats) before TF2 caches the GC update.
	if (auto qit = m_mQualityOverrides.find(uID); qit != m_mQualityOverrides.end())
		*reinterpret_cast<uint8_t*>(uintptr_t(pEconItem) + 0x5B) = qit->second;

	for (const auto& [slotKey, fakeID] : m_mActiveFakeSlot)
	{
		const uint16_t unClass = uint16_t(slotKey >> 16);
		const uint16_t unSlot = uint16_t(slotKey & 0xFFFFu);
		if (IsEconItemEquippedInSlot(pEconItem, unClass, unSlot))
		{
			if (UnequipEconItemFromClass(pEconItem, unClass))
				vStrippedSlots.push_back(slotKey);
		}
	}
}

void CSkinChanger::ReassertFakeSlots(void* pPlayerInventory, const std::vector<uint32_t>& vSlots)
{
	if (!pPlayerInventory || vSlots.empty())
		return;
	const uint64_t ownerSteamID = *reinterpret_cast<const uint64_t*>(uintptr_t(pPlayerInventory) + 0x8);
	for (uint32_t slotKey : vSlots)
	{
		auto sit = m_mActiveFakeSlot.find(slotKey);
		if (sit == m_mActiveFakeSlot.end())
			continue;
		const uint64_t fakeID = sit->second;
		auto it = std::find_if(m_vBackpackItems.begin(), m_vBackpackItems.end(),
			[fakeID](const BackpackEntry_t& e) { return e.uItemID == fakeID; });
		if (it != m_vBackpackItems.end() && it->pEconItem)
			U::Memory.CallVirtual<2, void>(pPlayerInventory, &ownerSteamID, it->pEconItem, 4);
	}
}

void CSkinChanger::HandleEquipRealItem(void* pPlayerInventory, uint64_t uItemID, uint16_t unClass, uint16_t unSlot)
{
	const uint32_t slotKey = (uint32_t(unClass) << 16) | unSlot;
	const bool hadFake = (m_mActiveFakeSlot.erase(slotKey) > 0);
	UnequipFakeItemsInSlot(pPlayerInventory, unClass, unSlot);

	// If the user switched back to the same real item already equipped on the GC,
	// Valve's GC won't send a fresh SOUpdated — restore its local Equipped badge now.
	if (hadFake && pPlayerInventory && uItemID != 0xFFFFFFFFFFFFFFFFULL && I::TFGCClientSystem)
	{
		auto* pSOCache = I::TFGCClientSystem->m_pSOCache();
		auto* pTypeCache = pSOCache ? pSOCache->FindTypeCache(1) : nullptr;
		if (pTypeCache)
		{
			const uint64_t ownerSteamID = *reinterpret_cast<const uint64_t*>(uintptr_t(pPlayerInventory) + 0x8);
			const int nCount = pTypeCache->GetCacheCount();
			const auto pBase = *reinterpret_cast<uintptr_t*>(uintptr_t(pTypeCache) + 8);
			for (int i = 0; i < nCount && pBase; ++i)
			{
				auto* pObj = *reinterpret_cast<void**>(pBase + 8 * uintptr_t(i));
				if (pObj && *reinterpret_cast<const uint64_t*>(uintptr_t(pObj) + 0x48) == uItemID)
				{
					EquipEconItem(pObj, unClass, unSlot);
					U::Memory.CallVirtual<2, void>(pPlayerInventory, &ownerSteamID, pObj, 4);
					break;
				}
			}
		}
	}
}

bool CSkinChanger::HandleEquipBackpackItem(void* pPlayerInventory, uint64_t uItemID, uint16_t unClass, uint16_t unSlot, bool& bForwardToGC, uint64_t& uForwardItemID)
{
	bForwardToGC = false;
	uForwardItemID = 0xFFFFFFFFFFFFFFFFULL;
	if (uItemID < kFakeItemBase || uItemID == 0xFFFFFFFFFFFFFFFFULL)
		return false;

	auto it = std::find_if(m_vBackpackItems.begin(), m_vBackpackItems.end(),
		[uItemID](const BackpackEntry_t& e) { return e.uItemID == uItemID; });
	if (it == m_vBackpackItems.end() || !it->pEconItem)
		return false;

	const uint32_t slotKey = (uint32_t(unClass) << 16) | unSlot;
	if (unSlot != 0xFFFF)
		m_mActiveFakeSlot[slotKey] = uItemID;
	else
	{
		for (auto sit = m_mActiveFakeSlot.begin(); sit != m_mActiveFakeSlot.end(); )
		{
			if ((sit->first >> 16) == unClass && sit->second == uItemID)
				sit = m_mActiveFakeSlot.erase(sit);
			else
				++sit;
		}
	}

	if (pPlayerInventory && unSlot != 0xFFFF)
		UnequipFakeItemsInSlot(pPlayerInventory, unClass, unSlot);

	// Check real items in SOCache: clear any duplicate local Equipped badge in this slot,
	// and decide which real item ID (or stock/empty ~0ULL) to forward to Valve's GC.
	uint64_t uPrevRealInSlot = 0xFFFFFFFFFFFFFFFFULL;
	uint64_t uMatchingRealWeapon = 0xFFFFFFFFFFFFFFFFULL;
	const int targetFinishDef = it->item.wearable ? it->iDefIndex : SkinData::FinishDefinition(it->iDefIndex);
	if (pPlayerInventory && unSlot != 0xFFFF && I::TFGCClientSystem)
	{
		auto* pSOCache = I::TFGCClientSystem->m_pSOCache();
		auto* pTypeCache = pSOCache ? pSOCache->FindTypeCache(1) : nullptr;
		if (pTypeCache)
		{
			const uint64_t ownerSteamID = *reinterpret_cast<const uint64_t*>(uintptr_t(pPlayerInventory) + 0x8);
			const int nCount = pTypeCache->GetCacheCount();
			const auto pBase = *reinterpret_cast<uintptr_t*>(uintptr_t(pTypeCache) + 8);
			for (int i = 0; i < nCount && pBase; ++i)
			{
				auto* pObj = *reinterpret_cast<void**>(pBase + 8 * uintptr_t(i));
				if (!pObj)
					continue;
				const uint64_t realID = *reinterpret_cast<const uint64_t*>(uintptr_t(pObj) + 0x48);
				if (realID >= kFakeItemBase)
					continue;
				const int realDef = *reinterpret_cast<const uint16_t*>(uintptr_t(pObj) + 0x58);
				if (!it->item.wearable && uMatchingRealWeapon == 0xFFFFFFFFFFFFFFFFULL &&
					(realDef == it->iDefIndex || SkinData::FinishDefinition(realDef) == targetFinishDef))
				{
					uMatchingRealWeapon = realID;
				}
				if (IsEconItemEquippedInSlot(pObj, unClass, unSlot))
				{
					uPrevRealInSlot = realID;
					if (UnequipEconItemFromClass(pObj, unClass))
						U::Memory.CallVirtual<2, void>(pPlayerInventory, &ownerSteamID, pObj, 4); // SOUpdated
				}
			}
		}
	}

	if (unSlot != 0xFFFF)
	{
		if (it->item.wearable)
		{
			// Unequip the real cosmetic on the server so it doesn't clip under our spawned hat.
			if (uPrevRealInSlot != 0xFFFFFFFFFFFFFFFFULL)
			{
				bForwardToGC = true;
				uForwardItemID = 0xFFFFFFFFFFFFFFFFULL;
			}
		}
		else
		{
			// Equip the matching real weapon (or stock ~0ULL) on the server so the player actually holds it.
			uForwardItemID = uMatchingRealWeapon;
			bForwardToGC = (uForwardItemID != uPrevRealInSlot);
		}
	}

	if (unSlot == 0xFFFF)
		UnequipEconItemFromClass(it->pEconItem, unClass);
	else
		EquipEconItem(it->pEconItem, unClass, unSlot);

	if (pPlayerInventory)
	{
		const uint64_t ownerSteamID = *reinterpret_cast<const uint64_t*>(uintptr_t(pPlayerInventory) + 0x8);
		U::Memory.CallVirtual<2, void>(pPlayerInventory, &ownerSteamID, it->pEconItem, 4); // SOUpdated (eSOCacheEvent_Incremental = 4)
	}

	if (it->item.wearable)
		DestroySpawnedWearables();

	// Sync equipped look into SkinChanger vars so it applies in-game too.
	auto syncItem = it->item;
	if (syncItem.wearable && unClass > 0)
	{
		const auto sep = syncItem.record.find(':');
		if (sep != syncItem.record.npos)
		{
			const auto sep2 = syncItem.record.find(':', sep + 1);
			if (sep2 != syncItem.record.npos)
			{
				const std::string rest = syncItem.record.substr(sep);
				syncItem.record = std::to_string(unClass) + rest;
				syncItem.key = std::to_string(unClass) + syncItem.record.substr(std::to_string(unClass).size(), sep2 - sep + 1);
			}
		}
	}
	auto& target = it->item.wearable ? Vars::Skins::WearableConfig : Vars::Skins::Config;
	target.Map[DEFAULT_BIND] = target.Value = LocalInventory::Equip(target.Value, syncItem);
	return true;
}

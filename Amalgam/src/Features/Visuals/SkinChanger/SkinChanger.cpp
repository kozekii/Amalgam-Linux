#include "SkinChanger.h"
#include "SkinData.h"

#include <algorithm>
#include <bit>
#include <charconv>
#include <string_view>

namespace
{
	// tf2 item schema attribute indices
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
	LazySignature_t tInitializeAttributes = {};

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

	void InitializeAttributes(CBaseEntity* pEntity)
	{
		const auto uAddress = ResolveSignature(tInitializeAttributes, "client.dll", "48 89 5C 24 08 57 48 83 EC 40 48 8B D9 48 81 C1 38 0C 00 00 48 8B D3 48 8B 01 FF 50 20 83 BB 94 0C 00 00 01 74 1E 48 8D");
		if (!uAddress)
			return;

		reinterpret_cast<void(__fastcall*)(void*)>(uAddress)(pEntity);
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
		bool knownEffect = false;
		for (const auto& effect : SkinData::kWeaponEffects)
			knownEffect |= effect.iId == skin.iEffect;
		if (!knownEffect)
			return false;
		if (skin.iPaintKit == SkinData::kOriginal)
			return true;
		if (skin.iPaintKit == SkinData::kAustralium)
			return SkinData::AussieName(weapon) != nullptr;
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
	if (!ResolveSignature(tInitializeAttributes, "client.dll", "48 89 5C 24 08 57 48 83 EC 40 48 8B D9 48 81 C1 38 0C 00 00 48 8B D3 48 8B 01 FF 50 20 83 BB 94 0C 00 00 01 74 1E 48 8D"))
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
		int aValues[5] = {};
		const int count = std::count(sEntry.begin(), sEntry.end(), ':') + 1;
		if (count != 4 && count != 5)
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
		const Skin_t skin{ aValues[1], aValues[2], aValues[3], aValues[4] };
		if (valid && !skin.Empty() && ValidSkin(aValues[0], skin))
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
		if (tSkin.iEffect)
			sConfig += ':' + std::to_string(tSkin.iEffect);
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
	const Skin_t tEditor = { Vars::Skins::PaintKit.Value, Vars::Skins::Wear.Value, Vars::Skins::Seed.Value, Vars::Skins::WeaponEffect.Value };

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

	bool CommitUpdates(CBaseEntity* entity, std::vector<Update>& updates, bool wearable = false)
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
		if (!list || !schema || !tSetRuntimeAttributeValue.uAddress || !tInitializeAttributes.uAddress)
			return false;

		for (auto& update : updates)
		{
			update.definition = GetAttributeDefinition(schema, update.index);
			if (!update.definition)
				return false;
		}

		const auto set = reinterpret_cast<void(__fastcall*)(void*, void*, float)>(tSetRuntimeAttributeValue.uAddress);
		for (const auto& update : updates)
			set(list, update.definition, update.value);
		// The weapon initializer has no validated wearable contract.
		if (!wearable)
			InitializeAttributes(entity);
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
		if (it == m_mWearables.end())
			continue;
		const auto& choice = it->second;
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
		if (!Resolve())
			continue;
		std::vector<Update> updates;
		if (choice.paint)
		{
			for (const auto& paint : WearableData::kPaints)
			{
				if (paint.id != choice.paint)
					continue;
				updates.push_back({ 142, float(paint.red) });
				updates.push_back({ 261, float(paint.blue) });
				break;
			}
		}
		if (choice.effect)
			updates.push_back({ kAttrParticle, float(choice.effect) });
		if (choice.style >= 0)
			updates.push_back({ kAttrStyle, float(choice.style) });
		if (CommitUpdates(entity, updates, true))
			next.emplace(serial, desired);
	}
	m_mWorn.swap(next);
}

bool CSkinChanger::Apply(CBaseEntity* pWeapon, const Skin_t& tSkin)
{
	if (tSkin.Empty())
		return false;

	std::vector<Update> updates;
	updates.reserve(6);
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
	if (tSkin.iEffect)
		updates.push_back({ kAttrParticle, static_cast<float>(tSkin.iEffect) });
	return CommitUpdates(pWeapon, updates);
}

void CSkinChanger::Run()
{
	// Let TF2 replace the item on refresh. Removing attributes is not restoration:
	// they may have been present before the override.
	if (!Vars::Skins::Enabled.Value || !Ready())
	{
		m_mApplied.clear();
		return;
	}

	SyncFromVars();
	if (m_mSkins.empty())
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
		const auto skin = m_mSkins.find(id);
		if (skin == m_mSkins.end() || skin->second.Empty())
			continue;

		const int key = handle.ToInt(); // Includes the entity serial, unlike the address.
		const auto previous = m_mApplied.find(key);
		if (previous != m_mApplied.end() && previous->second.iDefIndex == id
			&& previous->second.tSkin == skin->second)
			next.emplace(key, previous->second);
		else if (!next.contains(key) && Resolve() && Apply(weapon, skin->second))
			next.emplace(key, Applied_t{ id, skin->second });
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
			const char* name = SkinData::AussieName(*pDefIndex);
			vWeapons.push_back({ *pDefIndex, std::string(name ? name : "Weapon") + " #" + std::to_string(*pDefIndex) });
		}
	}

	return vWeapons;
}

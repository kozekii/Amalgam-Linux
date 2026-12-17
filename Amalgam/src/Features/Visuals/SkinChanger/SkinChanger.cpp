#include "SkinChanger.h"
#include "SkinData.h"

#include <algorithm>
#include <bit>
#include <cstdlib>
#include <cstring>

namespace
{
	// tf2 item schema attribute indices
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

	// layout of the attribute list on econ entities: data pointer at +8, count at +24,
	// entries are 24 bytes with the definition index at +8 and the value at +12
	class CAttributeList
	{
	public:
		inline uint8_t* Data() const
		{
			return *reinterpret_cast<uint8_t* const*>(uintptr_t(this) + 8);
		}

		inline int& Count() const
		{
			return *reinterpret_cast<int*>(uintptr_t(this) + 24);
		}

		inline void SetAttribute(int iIndex, float flValue)
		{
			const auto uAddress = ResolveSignature(tSetRuntimeAttributeValue, "client.dll", "48 89 5C 24 10 55 56 57 48 8B EC 48 83 EC 50 44");
			if (!uAddress)
				return;

			auto pDefinition = GetAttributeDefinition(GetSchema(), iIndex);
			if (!pDefinition)
				return;

			reinterpret_cast<void(__fastcall*)(void*, void*, float)>(uAddress)(this, pDefinition, flValue);
		}

		inline void SetInt(int iIndex, int iValue)
		{
			SetAttribute(iIndex, std::bit_cast<float>(iValue));
		}

		inline float GetValue(int iIndex, float flDefault = -1.f) const
		{
			auto* pData = Data();
			const int iCount = Count();
			for (int i = 0; pData && i < iCount; i++)
			{
				if (*reinterpret_cast<uint16_t*>(pData + size_t(i) * 24 + 8) == iIndex)
					return *reinterpret_cast<float*>(pData + size_t(i) * 24 + 12);
			}

			return flDefault;
		}

		inline void RemoveAttribute(int iIndex)
		{
			auto* pData = Data();
			int& iCount = Count();
			for (int i = 0; pData && i < iCount; i++)
			{
				if (*reinterpret_cast<uint16_t*>(pData + size_t(i) * 24 + 8) != iIndex)
					continue;

				std::memmove(pData + size_t(i) * 24, pData + size_t(i + 1) * 24, size_t(iCount - i - 1) * 24);
				iCount--;
				return;
			}
		}
	};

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

	std::string Narrow(const wchar_t* pString)
	{
		std::string sString = {};
		for (; pString && *pString; pString++)
			sString.push_back(*pString < 128 ? char(*pString) : '?');

		return sString;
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

		int aValues[4] = {};
		int iCount = 0;
		size_t uValue = 0;
		while (iCount < 4)
		{
			const size_t uNext = sEntry.find(':', uValue);
			aValues[iCount++] = std::atoi(sEntry.substr(uValue, uNext == std::string::npos ? std::string::npos : uNext - uValue).c_str());
			if (uNext == std::string::npos)
				break;
			uValue = uNext + 1;
		}

		if (iCount != 4 || aValues[0] <= 0)
			continue;

		m_mSkins[aValues[0]] = { aValues[1], std::clamp(aValues[2], 0, int(SkinData::kWearCount) - 1), std::max(aValues[3], 0) };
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
			+ std::to_string(tSkin.iWear) + ':' + std::to_string(tSkin.iSeed) + ';';
	}

	return sConfig;
}

void CSkinChanger::SyncFromVars()
{
	const std::string& sConfig = Vars::Skins::Config.Value;
	if (sConfig != m_sConfig)
	{
		m_sConfig = sConfig;
		ParseConfig(sConfig);
	}

	const int iSelected = Vars::Skins::SelectedWeapon.Value;
	const Skin_t tEditor = { Vars::Skins::PaintKit.Value, Vars::Skins::Wear.Value, Vars::Skins::Seed.Value };

	if (iSelected != m_iSelected)
	{	// switching weapons loads that weapon's stored skin into the editor
		m_iSelected = iSelected;
		if (iSelected > 0)
		{
			const auto it = m_mSkins.find(iSelected);
			const Skin_t tStored = it != m_mSkins.end() ? it->second : Skin_t{};

			Vars::Skins::PaintKit.Value = tStored.iPaintKit;
			Vars::Skins::Wear.Value = tStored.iWear;
			Vars::Skins::Seed.Value = tStored.iSeed;
			m_tEditor = tStored;
		}

		return;
	}

	if (iSelected <= 0 || tEditor == m_tEditor)
		return;

	m_tEditor = tEditor;
	if (tEditor.Empty())
		m_mSkins.erase(iSelected);
	else
		m_mSkins[iSelected] = tEditor;

	const std::string sNew = SerializeConfig();
	if (sNew != m_sConfig)
	{
		Vars::Skins::Config.Value = sNew;
		m_sConfig = sNew;
	}
}

bool CSkinChanger::Apply(CBaseEntity* pWeapon, const Skin_t& tSkin)
{
	auto pList = GetAttributeList(pWeapon);
	if (!pList)
		return false;

	if (tSkin.Empty())
	{
		pList->RemoveAttribute(kAttrPaintKit);
		pList->RemoveAttribute(kAttrWear);
		pList->RemoveAttribute(kAttrSeedLo);
		pList->RemoveAttribute(kAttrSeedHi);
		pList->RemoveAttribute(kAttrInspect);
	}
	else
	{
		pList->SetInt(kAttrPaintKit, tSkin.iPaintKit);
		pList->SetAttribute(kAttrWear, SkinData::kWear[std::clamp(tSkin.iWear, 0, int(SkinData::kWearCount) - 1)]);
		pList->SetAttribute(kAttrInspect, 1.f);
		pList->SetInt(kAttrSeedLo, tSkin.iSeed);
		pList->SetInt(kAttrSeedHi, 0);
	}

	InitializeAttributes(pWeapon);
	return true;
}

void CSkinChanger::Restore(CBaseEntity* pWeapon)
{
	if (auto pList = GetAttributeList(pWeapon))
	{
		pList->RemoveAttribute(kAttrPaintKit);
		pList->RemoveAttribute(kAttrWear);
		pList->RemoveAttribute(kAttrSeedLo);
		pList->RemoveAttribute(kAttrSeedHi);
		pList->RemoveAttribute(kAttrInspect);
	}

	InitializeAttributes(pWeapon);
}

void CSkinChanger::RestoreAll()
{
	if (auto pLocal = H::Entities.GetLocal())
	{
		for (int i = 0; i < MAX_WEAPONS; i++)
		{
			if (auto pWeapon = pLocal->GetWeaponFromSlot(i))
				Restore(pWeapon);
		}
	}

	m_mApplied.clear();
}

void CSkinChanger::Run()
{
	if (!Vars::Skins::Enabled.Value)
	{
		if (!m_bWasEnabled)
			return;

		m_bWasEnabled = false;
		RestoreAll();
		return;
	}

	if (!Resolve())
		return;

	m_bWasEnabled = true;
	SyncFromVars();

	auto pLocal = H::Entities.GetLocal();
	if (!pLocal)
	{
		m_mApplied.clear();
		return;
	}

	std::unordered_map<CBaseEntity*, Applied_t> mApplied = {};
	for (int i = 0; i < MAX_WEAPONS; i++)
	{
		auto pWeapon = pLocal->GetWeaponFromSlot(i);
		if (!pWeapon)
			continue;

		const auto pDefIndex = GetDefIndex(pWeapon);
		if (!pDefIndex)
			continue;

		const auto it = m_mSkins.find(*pDefIndex);
		const Skin_t tSkin = it != m_mSkins.end() ? it->second : Skin_t{};

		const auto itApplied = m_mApplied.find(pWeapon);
		if (itApplied != m_mApplied.end() && itApplied->second.bValid && itApplied->second.tSkin == tSkin)
		{
			mApplied[pWeapon] = itApplied->second;
			continue;
		}

		if (Apply(pWeapon, tSkin))
			mApplied[pWeapon] = { true, tSkin };
	}

	m_mApplied = std::move(mApplied);
}

std::vector<HeldWeapon_t> CSkinChanger::GetHeldWeapons()
{
	std::vector<HeldWeapon_t> vWeapons = {};

	auto pLocal = H::Entities.GetLocal();
	if (!pLocal)
		return vWeapons;

	for (int i = 0; i < MAX_WEAPONS; i++)
	{
		auto pWeapon = pLocal->GetWeaponFromSlot(i);
		if (!pWeapon)
			continue;

		const auto pDefIndex = GetDefIndex(pWeapon);
		if (!pDefIndex)
			continue;

		std::string sName = Narrow(pWeapon->GetWeaponName());
		if (sName.empty())
			sName = "Weapon #" + std::to_string(*pDefIndex);

		vWeapons.push_back({ *pDefIndex, sName });
	}

	return vWeapons;
}

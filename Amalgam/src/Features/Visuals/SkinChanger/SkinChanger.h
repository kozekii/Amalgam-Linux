#pragma once
#include "../../../SDK/SDK.h"

#include "Wearables.h"
#include "LocalInventory.h"

struct Skin_t
{
	int iPaintKit = -1;
	int iWear = 0;
	int iSeed = 0;
	int iEffect = 0;
	bool festive = false;
	int tier = 0, sheen = 1, killstreaker = 2002;

	bool Empty() const
	{
		return iPaintKit == -1 && !iEffect && !festive && !tier;
	}

	bool operator==(const Skin_t&) const = default;
};

struct HeldWeapon_t
{
	int iDefIndex = 0;
	std::string sName;
};

class CSkinChanger
{
private:
	struct Applied_t
	{
		int iDefIndex = 0;
		Skin_t tSkin = {};
	};

	std::unordered_map<int, Skin_t> m_mSkins = {};
	std::unordered_map<int, Applied_t> m_mApplied = {};

	std::string m_sConfig = {};
	int m_iSelected = 0;
	Skin_t m_tEditor = {};

	bool m_bSignaturesResolved = false;
	bool m_bSignaturesValid = false;

	bool Resolve();
	void ParseConfig(const std::string& sConfig);
	std::string SerializeConfig();

	void SyncFromVars();
	bool Apply(CBaseEntity* pWeapon, const Skin_t& tSkin, const Skin_t& previous);

	struct RenderOverride
	{
		EHANDLE handle;
		int original, replacement;
	};
	std::vector<RenderOverride> m_renderOverrides;

public:
	inline static thread_local void* tintOwner = nullptr;
	inline static thread_local int tintRGB = -1;
	struct DrawAppearance
	{
		int skin = -1, tint = -1;
	};
	DrawAppearance AppearanceFor(CBaseEntity* entity, int skinCount) const;
	bool IsAustraliumKill(int attacker, int victim, int definition) const;
	void BeginRender();
	void EndRender();
	void Run();
	void RunWearables();
	int m_iWearableClass = 0;
	std::vector<int> m_vEquipped;

private:
	std::string m_sWearables;
	Wearables::Presets m_mWearables;
	std::unordered_map<int, std::pair<Wearables::Key, Wearables::Choice>> m_mWorn;

public:
	static constexpr uint64_t kFakeItemBase = 0xF000000000000001ULL;

	struct BackpackEntry_t
	{
		uint64_t uItemID = 0;
		void* pEconItem = nullptr;
		LocalInventory::Item item = {};
		int iDefIndex = 0;
		int iQuality = 6;
		int iStyle = -1;
	};

	struct OwnedItem_t
	{
		uint64_t uItemID = 0;
		int iDefIndex = 0;
		int iQuality = 6;
		std::string sName = {};
	};

	bool SpawnBackpackItem(const LocalInventory::Item& item, int iQualityOverride = 0);
	bool RemoveBackpackItem(uint64_t uItemID);
	int SyncBackpackFromInventory();
	void ClearBackpackItems();
	void DestroySpawnedWearables();
	std::vector<OwnedItem_t> GetOwnedBackpackItems() const;
	bool SetOwnedItemQuality(uint64_t uItemID, int iQuality);
	void RestoreOwnedItemQualities();
	bool HandleEquipBackpackItem(void* pPlayerInventory, uint64_t uItemID, uint16_t unClass, uint16_t unSlot, bool& bForwardToGC, uint64_t& uForwardItemID);
	void HandleEquipRealItem(void* pPlayerInventory, uint64_t uItemID, uint16_t unClass, uint16_t unSlot);
	void OnSOUpdated(void* pEconItem, std::vector<uint32_t>& vStrippedSlots);
	void ReassertFakeSlots(void* pPlayerInventory, const std::vector<uint32_t>& vSlots);
	void InvalidateApplied();
	void UnequipFakeItemsInSlot(void* pPlayerInventory, uint16_t unClass, uint16_t unSlot);
	const std::vector<BackpackEntry_t>& GetBackpackItems() const { return m_vBackpackItems; }

	std::vector<HeldWeapon_t> GetHeldWeapons();

private:
	struct SpawnedWearable_t
	{
		uint64_t uItemID = 0;
		int iClass = 0;
		int iTeam = 0;
		int iDefIndex = 0;
		int iModelIndex = -1;
		bool bDynamicModel = false;
		EHANDLE hEntity = {};
	};

	void UpdateClientWearables(CBaseEntity* pLocal, int iClass);

	uint64_t m_uNextFakeID = 0;
	std::vector<BackpackEntry_t> m_vBackpackItems;
	std::vector<SpawnedWearable_t> m_vSpawnedWearables;
	std::unordered_map<uint64_t, uint8_t> m_mOriginalQualities;
	std::unordered_map<uint64_t, uint8_t> m_mQualityOverrides;
	std::unordered_map<uint32_t, uint64_t> m_mActiveFakeSlot;
	int m_iLastWeaponTeam = 0;
	int m_iLastWeaponClass = 0;
	int m_iLastWearableTeam = 0;
	bool m_bReapplyWeapons = false;
	bool m_bReapplyWearables = false;
};

ADD_FEATURE(CSkinChanger, SkinChanger);

#pragma once
#include "../../../SDK/SDK.h"

#include "Wearables.h"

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

	std::vector<HeldWeapon_t> GetHeldWeapons();
};

ADD_FEATURE(CSkinChanger, SkinChanger);

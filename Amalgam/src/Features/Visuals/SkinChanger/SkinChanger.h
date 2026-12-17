#pragma once
#include "../../../SDK/SDK.h"

struct Skin_t
{
	int iPaintKit = -1;
	int iWear = 0;
	int iSeed = 0;

	bool Empty() const
	{
		return iPaintKit < 0;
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
		bool bValid = false;
		Skin_t tSkin = {};
	};

	std::unordered_map<int, Skin_t> m_mSkins = {};
	std::unordered_map<CBaseEntity*, Applied_t> m_mApplied = {};

	std::string m_sConfig = {};
	int m_iSelected = 0;
	Skin_t m_tEditor = {};

	bool m_bWasEnabled = false;
	bool m_bSignaturesResolved = false;
	bool m_bSignaturesValid = false;

	bool Resolve();
	void ParseConfig(const std::string& sConfig);
	std::string SerializeConfig();

	void SyncFromVars();
	bool Apply(CBaseEntity* pWeapon, const Skin_t& tSkin);
	void Restore(CBaseEntity* pWeapon);
	void RestoreAll();

public:
	void Run();

	std::vector<HeldWeapon_t> GetHeldWeapons();
};

ADD_FEATURE(CSkinChanger, SkinChanger);

#include <cstring>
#include "../SDK/SDK.h"
#include "../Features/Visuals/SkinChanger/SkinChanger.h"

namespace
{
	// Apply only to incoming client events, before the HUD consumes them.
	void LocalDeathNotice(IGameEvent* event)
	{
		if (!event || !Vars::Skins::Enabled.Value || std::strcmp(event->GetName(), "player_death") != 0)
			return;
		const int flags = event->GetInt("death_flags");
		if (flags & TF_DEATH_AUSTRALIUM)
			return;
		const int attacker = I::EngineClient->GetPlayerForUserID(event->GetInt("attacker"));
		const int victim = I::EngineClient->GetPlayerForUserID(event->GetInt("userid"));
		if (F::SkinChanger.IsAustraliumKill(attacker, victim, event->GetInt("weapon_def_index", -1)))
			event->SetInt("death_flags", flags | TF_DEATH_AUSTRALIUM);
	}

	// Obtain the bind callback from Valve's public IMaterialProxy003 factory.
	void* TintBind()
	{
		auto* proxy = U::Memory.FindInterface("client.dll", "ItemTintColor_IMaterialProxy003");
		if (!proxy)
			return nullptr;
		auto* bind = U::Memory.GetVirtual(proxy, 1);
		U::Memory.CallVirtual<2, void>(proxy); // IMaterialProxy::Release
		return bind;
	}
}

MAKE_HOOK(CosmeticDeathNotice, U::Memory.GetVirtual(I::GameEventManager, 12), IGameEvent*,
	void* rcx, bf_read* buffer)
{
	auto* event = CALL_ORIGINAL(rcx, buffer);
	if (!G::Unload)
		LocalDeathNotice(event);
	return event;
}

MAKE_HOOK(CosmeticTint, TintBind(), void, void* rcx, void* renderable)
{
	CALL_ORIGINAL(rcx, renderable);
	// The proxy has just populated the paint mask input from the item's cached RGB.
	// Substitute the chosen color here, before the material evaluates its blend.
	if (!renderable || renderable != CSkinChanger::tintOwner || CSkinChanger::tintRGB < 0 || G::Unload)
		return;
	auto* material = U::Memory.CallVirtual<3, IMaterial*>(rcx);
	if (!material || material->IsErrorMaterial())
		return;
	const int rgb = CSkinChanger::tintRGB;
	for (auto* name : { "$colortint_tmp", "$detailtint_tmp" })
	{
		bool found = false;
		auto* var = material->FindVar(name, &found, false);
		if (found && var)
		{
			var->SetVecValue(((rgb >> 16) & 255) / 255.f, ((rgb >> 8) & 255) / 255.f, (rgb & 255) / 255.f);
			break;
		}
	}
}

MAKE_SIGNATURE(CInventoryManager_EquipItemInLoadoutHelper, "client.dll", "48 89 5C 24 ? 48 89 74 24 ? 57 48 83 EC ? 41 0F B7 F1 49 8B D8 4C 8B DA 49 83 F8 FF", 0x0);

MAKE_HOOK(CInventoryManager_EquipItemInLoadoutHelper, S::CInventoryManager_EquipItemInLoadoutHelper(), void,
	void* rcx, void* pPlayerInventory, uint64_t uItemID, uint16_t unClass, uint16_t unSlot)
{
	if (!G::Unload)
	{
		if (uItemID >= CSkinChanger::kFakeItemBase && F::SkinChanger.HandleEquipBackpackItem(pPlayerInventory, uItemID, unClass, unSlot))
			return;
		if (unSlot != 0xFFFF)
			F::SkinChanger.UnequipFakeItemsInSlot(pPlayerInventory, unClass, unSlot);
	}

	CALL_ORIGINAL(rcx, pPlayerInventory, uItemID, unClass, unSlot);
}

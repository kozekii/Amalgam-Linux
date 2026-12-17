#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
src=Amalgam/src/Features/Visuals/SkinChanger
cp "$src"/LocalInventory.h "$src"/Wear*.h "$src"/Skin{Changer.cpp,Data.h} "$tmp/"
sed '/#include .*SDK.h/d' "$src/SkinChanger.h" > "$tmp/SkinChanger.h"
cat > "$tmp/test.cpp" <<'CPP'
#include <cassert>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>
#ifndef __fastcall
#define __fastcall
#endif
#define ADD_FEATURE(...)
constexpr int MAX_WEAPONS=2;
int reads=0, writes=0, inits=0, scans=0, missing=0;
struct CBaseEntity;
using CTFWeaponBase=CBaseEntity;
constexpr int DATA_UPDATE_CREATED=0, DATA_UPDATE_DATATABLE_CHANGED=1;
struct CEffectData {int m_nEntIndex=0;};
int pre=0,post=0,stopped=0;

struct Owner { CBaseEntity* ptr=nullptr; CBaseEntity* Get(){return ptr;} int ToInt()const{return 4;} };
struct Ref { bool IsValid()const{return true;} int ToInt()const{return 10;} };
struct CBaseEntity {
 Owner owner{}; Owner m_hOwnerEntity(){return owner;} Ref GetRefEHandle(){return {};}
 void OnPreDataChanged(int){++pre;} void OnDataChanged(int type){++post;if(type==DATA_UPDATE_CREATED)++inits;}
 template<class T> T* As(){return this;}
 Owner m_hExtraWearableViewModel(){return {};}
 int pad=0; uint16_t def=447; int list=0;
 bool IsDormant() {return false;}
} a,b;
struct Handle {
 CBaseEntity* entity; int serial;
 CBaseEntity* Get() const {return entity;}
 int ToInt() const {return serial;}
};
using EHANDLE=Handle;
struct Player : CBaseEntity {
 Owner m_hActiveWeapon(){return {&a};} Owner m_hViewModel(){return {&b};}
 Handle slots[2]={{&a,1},{&b,2}};
 int team=2; int m_iTeamNum(){return team;}
 int cls=1; int m_iClass(){return cls;}
 bool alive=true;
 bool IsAlive(){return alive;}
 Handle* m_hMyWeapons(){++reads; return slots;}
 CBaseEntity* GetWeaponFromSlot(int i){return slots[i].Get();}
} player;
namespace EntityEnum { constexpr int LocalCosmetics=0; }
namespace H {struct MockParticles {void DispatchEffect(std::string name,CEffectData data){assert(name=="ParticleEffectStop" && data.m_nEntIndex==10);++stopped;}} Particles; struct EntitiesMock {std::vector<CBaseEntity*> GetGroup(int){return {&a};} Player* GetLocal(){return &player;}} Entities;}
struct CSteamID { uint32_t GetAccountID() const { return 12345; } };
struct CGCClientSharedObjectTypeCache { int GetCacheCount() { return 0; } };
struct CGCClientSharedObjectCache { CGCClientSharedObjectTypeCache* FindTypeCache(int) { return nullptr; } };
struct CTFGCClientSystem { CGCClientSharedObjectCache* m_pSOCache() { return nullptr; } };
struct ISteamUser { CSteamID GetSteamID() { return {}; } };
struct IVModelInfoClient {
 int GetModelIndex(const char*) { return -1; }
 int RegisterDynamicModel(const char*, bool) { return -1; }
 void AddRefDynamicModel(int) {}
 void ReleaseDynamicModel(int) {}
};
namespace I {struct Engine {int GetLocalPlayer(){return 1;} bool IsPlayingDemo(){return false;} bool loading=false; bool IsInGame(){return true;}
 bool IsDrawingLoadingImage(){return loading;}} engine, *EngineClient=&engine;
 CTFGCClientSystem* TFGCClientSystem = nullptr;
 ISteamUser* SteamUser = nullptr;
 IVModelInfoClient* ModelInfoClient = nullptr;
}
constexpr int DEFAULT_BIND=-1;
namespace Vars::Skins {
 template<class T> struct Var {T Value{}; std::unordered_map<int,T> Map{};};
 Var<bool> Enabled, WearablesEnabled, Festive;
 Var<int> StreakTier, Sheen{1}, Killstreaker{2002};
 Var<int> SelectedWeapon, PaintKit{-1}, Wear, Seed, WeaponEffect;
 Var<std::string> Config, WearableConfig, LocalInventory;
}
namespace SDK {struct Color {int r,g,b;}; void Output(const char*,const char*,Color){}}
void* schema(){return &a;}
int ids[3000]{};
std::unordered_map<int,float> updates;
void* definition(void*,int id){return missing==id?nullptr:&ids[id];}
void set(void* list,void* def,float value){assert(list==&a.list);updates[static_cast<int*>(def)-ids]=value;++writes;}

namespace U {
 struct Net {int GetNetVar(const char*,std::string name){
 return name=="m_AttributeList"?offsetof(CBaseEntity,list):offsetof(CBaseEntity,def);}} NetVars;
 struct Mem {uintptr_t FindSignature(const char*,const char*){
 uintptr_t calls[]={(uintptr_t)schema,(uintptr_t)definition,(uintptr_t)set};
 return calls[scans++];}
 template<int, typename R = void, typename... Args> R CallVirtual(void*, Args&&...) { if constexpr (!std::is_void_v<R>) return R{}; }
 } Memory;
}
#include "SkinChanger.cpp"
#include "LocalInventory.h"
int main(){
 using namespace Vars::Skins;
 CSkinChanger feature;
 std::string bag;
 assert(LocalInventory::Save(bag,false,"18:","18:102:0:0:703:1:3:7:2002;","Iron Wood"));
 assert(LocalInventory::Save(bag,false,"18:","18:-2:0:0;","Gold"));
 assert(LocalInventory::Save(bag,true,"1:52:","1:52:5046:13:1;","Flames"));
 auto looks=LocalInventory::Read(bag);
 assert(looks.size()==3 && LocalInventory::Serialize(looks)==bag);
 assert(LocalInventory::Equip("18:102:0:0;447:104:0:0;",looks[1])=="447:104:0:0;18:-2:0:0;");
 assert(LocalInventory::Equip("1:52:5051:9:2;3:378:0:13:-1;",looks[2])=="3:378:0:13:-1;1:52:5046:13:1;");
 assert(!LocalInventory::Save(bag,false,"18:","18:-2:0:0;","Gold"));
 b.def=43;
 feature.Run(); assert(feature.GetHeldWeapons().empty());
 Enabled.Value=true;
 feature.Run(); assert(!reads && !scans && !writes && !inits);
 for(auto invalid:{"447:abc:1:2","447:102:0:2x","447:102:0:2:3","447:102:0:1001","447:102:5:1","447:102::1"}){
 Config.Value=invalid;feature.Run();assert(!reads && !scans);}
 Config.Value="447:102:0:1;";
 I::engine.loading=true;feature.Run();assert(feature.GetHeldWeapons().empty());
 I::engine.loading=false;player.alive=false;feature.Run();assert(!reads && !scans);
 player.alive=true;missing=867;feature.Run();assert(!writes && !inits);
 missing=0;feature.Run();feature.Run();assert(writes==5 && inits==1);
 player.slots[0].serial=3;feature.Run();assert(writes==10 && inits==2);
 SelectedWeapon.Value=447;feature.Run();assert(PaintKit.Value==102);
 Config.Value="447:104:2:3;";feature.Run();assert(PaintKit.Value==104 && writes==15);
 PaintKit.Value=-1;feature.Run();assert(Config.Value.empty() && writes==16 && inits==4);
 Enabled.Value=false;feature.Run();assert(writes==16 && inits==4);
 Enabled.Value=true;
 for(auto invalid:{"447:-2:0:0;","447:-1:0:0:700;","447:-1:0:0:705;","447:102:0:1:701:2;"}){
  Config.Value=invalid;feature.Run();assert(writes==16);}
 a.def=205; SelectedWeapon.Value=205;
 Config.Value="205:-2:0:0:702;"; missing=134;
 updates.clear();feature.Run();assert(updates.empty());
 missing=0;feature.Run();feature.Run();
 assert(writes==19 && updates.size()==3 && std::bit_cast<int>(updates.at(2027))==1);
 assert(updates.at(542)==1.f && updates.at(134)==702.f);
 assert(WeaponEffect.Map.at(DEFAULT_BIND)==702 && PaintKit.Map.at(DEFAULT_BIND)==-2);
 for(int effect=701;effect<=704;++effect){
  ++player.slots[0].serial;updates.clear();
  PaintKit.Value=-1;WeaponEffect.Value=effect;feature.Run();
  assert(updates.size()==1 && updates.at(134)==effect);
  assert(Config.Map.at(DEFAULT_BIND)=="205:-1:0:0:"+std::to_string(effect)+";");
 }
 ++player.slots[0].serial;updates.clear();PaintKit.Value=102;feature.Run();
 assert(updates.size()==6 && updates.at(134)==704.f && updates.contains(834));
 ++player.slots[0].serial;updates.clear();PaintKit.Value=-2;WeaponEffect.Value=0;feature.Run();
 assert(updates.size()==2 && !updates.contains(134) && !updates.contains(834));
 assert(Config.Map.at(DEFAULT_BIND)=="205:-2:0:0;");
 ++player.slots[0].serial;a.def=18;b.def=447;
 SelectedWeapon.Value=18;Config.Value="18:-2:0:0:702;";feature.Run();
 assert(feature.IsAustraliumKill(1,2,18) && feature.IsAustraliumKill(1,2,205));
 assert(!feature.IsAustraliumKill(2,1,18) && !feature.IsAustraliumKill(1,1,18) && !feature.IsAustraliumKill(1,2,447));
 auto names=feature.GetHeldWeapons();
 assert(names.at(0).sName=="Rocket Launcher" && names.at(1).sName=="Disciplinary Action");
 player.slots[0].serial=4;feature.Run();
 assert(feature.AppearanceFor(&b,10).skin==8);
 player.team=3;assert(feature.AppearanceFor(&b,10).skin==9);
 assert(feature.AppearanceFor(&b,2).skin==-1);player.team=2;
 feature.BeginRender();assert(a.def==205 && b.def==447);
 assert(feature.GetHeldWeapons().at(0).iDefIndex==18);
 feature.EndRender();assert(a.def==18);
 updates.clear();WeaponEffect.Value=701;feature.Run();feature.Run();
 assert(stopped==2 && updates.at(134)==701.f && pre==post);
 WeaponEffect.Value=0;feature.Run();assert(stopped==4 && updates.at(134)==0.f);
 PaintKit.Value=102;feature.Run();assert(updates.at(542)==0.f && updates.contains(834));
 feature.BeginRender();assert(a.def==205);a.def=447;feature.EndRender();assert(a.def==447);
 a.def=18;updates.clear();
 Festive.Value=true;StreakTier.Value=3;Sheen.Value=7;Killstreaker.Value=2008;
 missing=2013;feature.Run();assert(updates.empty());
 missing=0;feature.Run();assert(updates.at(2053)==1 && updates.at(2025)==3 && updates.at(2014)==7 && updates.at(2013)==2008);
 assert(Config.Value=="18:102:0:0:0:1:3:7:2008;");
 updates.clear();StreakTier.Value=2;feature.Run();assert(updates.at(2013)==0 && updates.at(2014)==7);
 updates.clear();StreakTier.Value=1;feature.Run();assert(updates.at(2025)==1 && updates.at(2014)==0);
 updates.clear();StreakTier.Value=0;Festive.Value=false;feature.Run();assert(updates.at(2025)==0 && updates.at(2053)==0);
 Config.Value="18:-1:0:0:0:1:3:6:2007;";feature.Run();assert(Festive.Value && StreakTier.Value==3 && Sheen.Value==6 && Killstreaker.Value==2007);
 feature.BeginRender();assert(a.def==205);feature.EndRender();assert(a.def==18);
 updates.clear();a.def=52;a.owner.ptr=&player;
 feature.RunWearables();assert(feature.m_vEquipped.empty());
 WearablesEnabled.Value=true;feature.RunWearables();
 assert(feature.m_vEquipped.size()==1 && updates.empty());
 for(auto bad:{"2:52:5046:13:1;","1:52:0:701:-1;","1:52:0:13:999;","1:52:0:13:1:1;","1:52:0:13:x;","1:52:0:0:-1;"})
  assert(Wearables::Parse(bad).empty());
 WearableConfig.Value="1:52:5046:13:1;";
 assert(Wearables::Serialize(Wearables::Parse(WearableConfig.Value))==WearableConfig.Value);
 a.owner.ptr=&b;feature.RunWearables();assert(updates.empty());
 a.owner.ptr=&player;I::engine.loading=true;feature.RunWearables();assert(updates.empty());
 I::engine.loading=false;missing=542;feature.RunWearables();assert(updates.empty());
 missing=0;feature.RunWearables();assert(updates.size()==2);
 assert(!updates.contains(142) && !updates.contains(261) && updates.at(134)==13 && updates.at(542)==1);
 assert(feature.AppearanceFor(&a,2).tint==12073019);
 player.team=3;assert(feature.AppearanceFor(&a,2).tint==5801378);player.team=2;
 updates.clear();feature.RunWearables();assert(updates.empty());
 WearableConfig.Value="1:52:5051:9:2;";feature.RunWearables();
 assert(feature.AppearanceFor(&a,2).tint==16738740 && updates.at(134)==9 && updates.at(542)==2 && stopped==5);
 assert(pre==post);updates.clear();
 WearableConfig.Value="1:52:5040:9:2;";feature.RunWearables();
 assert(feature.AppearanceFor(&a,2).tint==1315860 && updates.empty());
 WearableConfig.Value="1:52:0:9:2;";feature.RunWearables();
 assert(feature.AppearanceFor(&a,2).tint==-1 && updates.empty());
 player.cls=2;feature.RunWearables();assert(updates.empty() && feature.m_vEquipped.empty());
 // Soldier: Mann Co. Cap, Pink as Hell -> Lime -> original, keep Burning Flames.
 player.cls=3;a.def=261;WearableConfig.Value="3:261:5051:13:-1;";feature.RunWearables();
 assert(feature.AppearanceFor(&a,2).tint==0xff69b4 && updates.at(134)==13);
 updates.clear();int before=stopped;
 WearableConfig.Value="3:261:5054:13:-1;";feature.RunWearables();
 assert(feature.AppearanceFor(&a,2).tint==0x32cd32 && updates.empty() && stopped==before);
 player.team=3;assert(feature.AppearanceFor(&a,2).tint==0x32cd32);
 WearableConfig.Value="3:261:0:13:-1;";feature.RunWearables();
 assert(feature.AppearanceFor(&a,2).tint==-1 && updates.empty() && stopped==before);
}
CPP
if command -v x86_64-w64-mingw32-g++ >/dev/null; then
  x86_64-w64-mingw32-g++ -std=c++20 -Wall -Wextra -Werror -fsyntax-only "$tmp/test.cpp"
fi
g++ -std=c++20 -Wall -Wextra -Werror -fsanitize=address,undefined "$tmp/test.cpp" -o "$tmp/test"
"$tmp/test"
echo 'Skin changer mock regression checks passed'

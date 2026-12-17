#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
src=Amalgam/src/Features/Visuals/SkinChanger
cp "$src"/Wear*.h "$src"/Skin{Changer.cpp,Data.h} "$tmp/"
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
struct Owner { CBaseEntity* ptr=nullptr; CBaseEntity* Get(){return ptr;} };
struct Ref { bool IsValid()const{return true;} int ToInt()const{return 10;} };
struct CBaseEntity {
 Owner owner{}; Owner m_hOwnerEntity(){return owner;} Ref GetRefEHandle(){return {};}
 int pad=0; uint16_t def=42; int list=0;
 bool IsDormant() {return false;}
} a,b;
struct Handle {
 CBaseEntity* entity; int serial;
 CBaseEntity* Get() const {return entity;}
 int ToInt() const {return serial;}
};
struct Player : CBaseEntity {
 Handle slots[2]={{&a,1},{&b,2}};
 int cls=1; int m_iClass(){return cls;}
 bool alive=true;
 bool IsAlive(){return alive;}
 Handle* m_hMyWeapons(){++reads; return slots;}
 CBaseEntity* GetWeaponFromSlot(int i){return slots[i].Get();}
} player;
namespace EntityEnum { constexpr int LocalCosmetics=0; }
namespace H {struct EntitiesMock {std::vector<CBaseEntity*> GetGroup(int){return {&a};} Player* GetLocal(){return &player;}} Entities;}
namespace I {struct Engine {bool loading=false; bool IsInGame(){return true;}
 bool IsDrawingLoadingImage(){return loading;}} engine, *EngineClient=&engine;}
constexpr int DEFAULT_BIND=-1;
namespace Vars::Skins {
 template<class T> struct Var {T Value{}; std::unordered_map<int,T> Map{};};
 Var<bool> Enabled, WearablesEnabled;
 Var<int> SelectedWeapon, PaintKit{-1}, Wear, Seed, WeaponEffect;
 Var<std::string> Config, WearableConfig;
}
namespace SDK {struct Color {int r,g,b;}; void Output(const char*,const char*,Color){}}
void* schema(){return &a;}
int ids[3000]{};
std::unordered_map<int,float> updates;
void* definition(void*,int id){return missing==id?nullptr:&ids[id];}
void set(void* list,void* def,float value){assert(list==&a.list);updates[static_cast<int*>(def)-ids]=value;++writes;}
void init(void* entity){assert(entity==&a);++inits;}
namespace U {
 struct Net {int GetNetVar(const char*,std::string name){
 return name=="m_AttributeList"?offsetof(CBaseEntity,list):offsetof(CBaseEntity,def);}} NetVars;
 struct Mem {uintptr_t FindSignature(const char*,const char*){
 uintptr_t calls[]={(uintptr_t)schema,(uintptr_t)definition,(uintptr_t)set,(uintptr_t)init};
 return calls[scans++];}} Memory;
}
#include "SkinChanger.cpp"
int main(){
 using namespace Vars::Skins;
 CSkinChanger feature;
 b.def=43;
 feature.Run(); assert(feature.GetHeldWeapons().empty());
 Enabled.Value=true;
 feature.Run(); assert(!reads && !scans && !writes && !inits);
 for(auto invalid:{"42:abc:1:2","42:102:0:2x","42:102:0:2:3","42:102:0:1001","42:102:5:1","42:102::1"}){
 Config.Value=invalid;feature.Run();assert(!reads && !scans);}
 Config.Value="42:102:0:1;";
 I::engine.loading=true;feature.Run();assert(feature.GetHeldWeapons().empty());
 I::engine.loading=false;player.alive=false;feature.Run();assert(!reads && !scans);
 player.alive=true;missing=867;feature.Run();assert(!writes && !inits);
 missing=0;feature.Run();feature.Run();assert(writes==5 && inits==1);
 player.slots[0].serial=3;feature.Run();assert(writes==10 && inits==2);
 SelectedWeapon.Value=42;feature.Run();assert(PaintKit.Value==102);
 Config.Value="42:104:2:3;";feature.Run();assert(PaintKit.Value==104 && writes==15);
 PaintKit.Value=-1;feature.Run();assert(Config.Value.empty() && writes==15 && inits==3);
 Enabled.Value=false;feature.Run();assert(writes==15 && inits==3);
 Enabled.Value=true;
 for(auto invalid:{"42:-2:0:0;","42:-1:0:0:700;","42:-1:0:0:705;","42:102:0:1:701:2;"}){
  Config.Value=invalid;feature.Run();assert(writes==15);}
 a.def=205; SelectedWeapon.Value=205;
 Config.Value="205:-2:0:0:702;"; missing=134;
 updates.clear();feature.Run();assert(updates.empty());
 missing=0;feature.Run();feature.Run();
 assert(writes==18 && updates.size()==3 && std::bit_cast<int>(updates.at(2027))==1);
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
 missing=0;feature.RunWearables();assert(updates.size()==4);
 assert(updates.at(142)==12073019 && updates.at(261)==5801378 && updates.at(134)==13 && updates.at(542)==1);
 updates.clear();feature.RunWearables();assert(updates.empty());
 player.cls=2;feature.RunWearables();assert(updates.empty() && feature.m_vEquipped.empty());
}
CPP
if command -v x86_64-w64-mingw32-g++ >/dev/null; then
  x86_64-w64-mingw32-g++ -std=c++20 -Wall -Wextra -Werror -fsyntax-only "$tmp/test.cpp"
fi
g++ -std=c++20 -Wall -Wextra -Werror -fsanitize=address,undefined "$tmp/test.cpp" -o "$tmp/test"
"$tmp/test"
echo 'Skin changer mock regression checks passed'

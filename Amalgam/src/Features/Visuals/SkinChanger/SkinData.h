#pragma once
#include "WearableData.h"

namespace SkinData
{
	inline constexpr int kOriginal = -1;
	inline constexpr int kAustralium = -2;

	// Local presentation only: stock definitions lack paintkit_base or style 1.
	inline constexpr int FinishDefinition(int id)
	{
		switch (id)
		{
		case 4: return 194;
		case 7: return 197;
		case 9: case 10: case 11: case 12: return 199;
		case 13: return 200;
		case 14: return 201;
		case 15: return 202;
		case 16: return 203;
		case 18: return 205;
		case 19: return 206;
		case 20: return 207;
		case 21: return 208;
		case 22: case 23: return 209;
		case 24: return 210;
		case 29: return 211;
		default: return id;
		}
	}

	inline const WearableData::Weapon* WeaponInfo(int id)
	{
		for (const auto& item : WearableData::kWeapons)
			if (item.id == id)
				return &item;
		return nullptr;
	}

	inline bool Festivizable(int id)
	{
		const auto* item = WeaponInfo(FinishDefinition(id));
		return item && item->festive;
	}

	inline bool Paintable(int id)
	{
		const auto* item = WeaponInfo(FinishDefinition(id));
		return item && item->paintable;
	}

	inline constexpr const char* AussieName(int id)
	{
		switch (FinishDefinition(id))
		{
		case 16: case 203: return "SMG";
		case 36: return "Blutsauger";
		case 38: return "Axtinguisher";
		case 45: return "Force-A-Nature";
		case 61: return "Ambassador";
		case 132: return "Eyelander";
		case 141: return "Frontier Justice";
		case 194: return "Knife";
		case 197: return "Wrench";
		case 200: return "Scattergun";
		case 201: return "Sniper Rifle";
		case 202: return "Minigun";
		case 205: return "Rocket Launcher";
		case 206: return "Grenade Launcher";
		case 207: return "Stickybomb Launcher";
		case 208: return "Flame Thrower";
		case 211: return "Medi Gun";
		case 228: return "Black Box";
		case 424: return "Tomislav";
		default: return nullptr;
		}
	}

	struct Kit_t
	{
		int iId;
		const char* sName;
	};

	inline constexpr Kit_t kWeaponEffects[] = {
		{ 0, "None" }, { 701, "Hot" }, { 702, "Isotope" },
		{ 703, "Cool" }, { 704, "Energy Orb" }
	};

	// universal warpaints (Mk.II and later collections) - these apply to any paintable weapon,
	// so they need no item definition redirect. weapon specific Mk.I kits come with the inventory pass.
	inline constexpr Kit_t kKits[] =
	{
		{ 102, "Wrapped Reviver Mk.II" },
		{ 104, "Carpet Bomber Mk.II" },
		{ 105, "Masked Mender Mk.II" },
		{ 106, "Woodland Warrior Mk.II" },
		{ 109, "Forest Fire Mk.II" },
		{ 112, "Backwoods Boomstick Mk.II" },
		{ 113, "Woodsy Widowmaker Mk.II" },
		{ 114, "Night Owl Mk.II" },
		{ 120, "Iron Wood Mk.II" },
		{ 122, "Plaid Potshotter Mk.II" },
		{ 130, "Bovine Blazemaker Mk.II" },
		{ 139, "Civil Servant Mk.II" },
		{ 143, "Smalltown Bringdown Mk.II" },
		{ 144, "Civic Duty Mk.II" },
		{ 151, "Dead Reckoner Mk.II" },
		{ 160, "Autumn Mk.II" },
		{ 161, "Nutcracker Mk.II" },
		{ 163, "Macabre Web Mk.II" },
		{ 200, "Bloom Buffed" },
		{ 201, "Quack Canvassed" },
		{ 202, "Bank Rolled" },
		{ 203, "Merc Stained" },
		{ 204, "Kill Covered" },
		{ 205, "Fire Glazed" },
		{ 206, "Pizza Polished" },
		{ 207, "Bonk Varnished" },
		{ 208, "Star Crossed" },
		{ 209, "Clover Camo'd" },
		{ 210, "Freedom Wrapped" },
		{ 211, "Cardboard Boxed" },
		{ 212, "Dream Piped" },
		{ 213, "Miami Element" },
		{ 214, "Neo Tokyo" },
		{ 215, "Geometrical Teams" },
		{ 217, "Bomber Soul" },
		{ 218, "Uranium" },
		{ 220, "Cabin Fevered" },
		{ 221, "Polar Surprise" },
		{ 223, "Hana" },
		{ 224, "Dovetailed" },
		{ 225, "Cosmic Calamity" },
		{ 226, "Hazard Warning" },
		{ 228, "Mosaic" },
		{ 230, "Jazzy" },
		{ 232, "Alien Tech" },
		{ 234, "Damascus and Mahogany" },
		{ 235, "Skull Study" },
		{ 236, "Haunted Ghosts" },
		{ 237, "Spectral Shimmered" },
		{ 238, "Spirit of Halloween" },
		{ 239, "Horror Holiday" },
		{ 240, "Totally Boned" },
		{ 241, "Electroshocked" },
		{ 242, "Ghost Town" },
		{ 243, "Tumor Toasted" },
		{ 244, "Calavera Canvas" },
		{ 245, "Snow Covered" },
		{ 246, "Frost Ornamented" },
		{ 247, "Smissmas Village" },
		{ 248, "Igloo" },
		{ 249, "Seriously Snowed" },
		{ 250, "Smissmas Camo" },
		{ 251, "Sleighin' Style" },
		{ 252, "Alpine" },
		{ 253, "Gift Wrapped" },
		{ 254, "Winterland Wrapped" },
		{ 255, "Helldriver" },
		{ 256, "Organ-ically Hellraised" },
		{ 257, "Spectrum Splattered" },
		{ 258, "Candy Coated" },
		{ 259, "Pumpkin Pied" },
		{ 260, "Sweet Toothed" },
		{ 261, "Crawlspace Critters" },
		{ 262, "Portal Plastered" },
		{ 263, "Death Deluxe" },
		{ 264, "Raving Dead" },
		{ 265, "Eyestalker" },
		{ 266, "Spider's Cluster" },
		{ 267, "Gourdy Green" },
		{ 268, "Mummified Mimic" },
		{ 269, "Spider Season" },
		{ 270, "Gingerbread Winner" },
		{ 271, "Saccharine Striped" },
		{ 272, "Elfin Enamel" },
		{ 273, "Peppermint Swirl" },
		{ 275, "Snow Globalization" },
		{ 276, "Gifting Mann's Wrapping Paper" },
		{ 277, "Snowflake Swirled" },
		{ 278, "Smissmas Spycrabs" },
		{ 279, "Frozen Aurora" },
		{ 280, "Starlight Serenity" },
		{ 281, "Frosty Delivery" },
		{ 282, "Glacial Glazed" },
		{ 283, "Cookie Fortress" },
		{ 284, "Sarsaparilla Sprayed" },
		{ 285, "Swashbuckled" },
		{ 286, "Skull Cracked" },
		{ 287, "Misfortunate" },
		{ 289, "Neon-ween" },
		{ 290, "Simple Spirits" },
		{ 291, "Broken Bones" },
		{ 292, "Potent Poison" },
		{ 293, "Searing Souls" },
		{ 294, "Party Phantoms" },
		{ 295, "Polter-Guised" },
		{ 296, "Kiln and Conquer" },
		{ 297, "Necromanced" },
		{ 300, "Yeti Coated" },
		{ 301, "Park Pigmented" },
		{ 302, "Mannana Peeled" },
		{ 303, "Macaw Masked" },
		{ 304, "Sax Waxed" },
		{ 305, "Anodized Aloha" },
		{ 306, "Bamboo Brushed" },
		{ 307, "Tiger Buffed" },
		{ 308, "Croc Dusted" },
		{ 309, "Pi\303\261a Polished" },
		{ 310, "Leopard Printed" },
		{ 391, "Smissmas Sweater" },
		{ 400, "Ghoul Blaster" },
		{ 401, "Cream Corned" },
		{ 402, "Sunriser" },
		{ 403, "Sacred Slayer" },
		{ 404, "Metalized Soul" },
		{ 405, "Bonzo Gnawed" },
		{ 406, "Health and Hell" },
		{ 407, "Health and Hell (Green)" },
		{ 408, "Hypergon" },
		{ 409, "Pumpkin Plastered" },
		{ 410, "Chilly Autumn" },
		{ 411, "Steel Brushed" },
		{ 412, "Secretly Serviced" },
		{ 413, "Sky Stallion" },
		{ 414, "Bomb Carrier" },
		{ 415, "Business Class" },
		{ 416, "Deadly Dragon" },
		{ 417, "Team Serviced" },
		{ 418, "Warborn" },
		{ 419, "Pacific Peacemaker" },
		{ 420, "Mechanized Monster" },
		{ 421, "Stardust" },
		{ 422, "Team Detail" },
		{ 423, "Gobi Glazed" },
		{ 424, "Sleek Greek" },
		{ 425, "Graphite Gripped" },
		{ 426, "Stealth Specialist" },
		{ 427, "Piranha Mania" },
		{ 428, "Team Charged" },
		{ 429, "Brawler's Iron" },
		{ 430, "Necropolish" },
		{ 431, "Blackout" },
		{ 432, "Broken Record" },
		{ 433, "Sandwich Diner" },
		{ 434, "Beachy Boy" },
		{ 435, "Army Guns" },
		{ 436, "Taxi Cabbed" },
		{ 437, "Ocean Mapped" },
		{ 438, "Krak-coated" },
		{ 439, "Team Union" },
		{ 440, "Sideshow" },
		{ 441, "Storage War" },
		{ 442, "Die'n Dasher" },
	};

	inline constexpr float kWear[] = { 0.2f, 0.4f, 0.6f, 0.8f, 1.f };
	inline constexpr int kWearCount = sizeof(kWear) / sizeof(kWear[0]);
	inline constexpr const char* kWearNames[] = { "Factory new", "Minimal wear", "Field tested", "Well worn", "Battle scarred" };
}

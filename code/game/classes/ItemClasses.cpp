/*
============================================================================
Copyright (C) 2026 V.

This file is part of Qio source code.

Qio source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

Qio source code is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software Foundation,
Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA,
or simply visit <http://www.gnu.org/licenses/>.
============================================================================
*/
// ItemClasses.cpp - Quake3 and RTCW pickup item classes (health, armor, ammo, powerups).
// Every map classname has its own class; class names match the map classnames
// (class lookup is case insensitive), so no aliases are needed.
// When a classname exists in more than one game, the class uses the first
// model that exists in the mounted game data (Quake3 .md3 first, then RTCW .mdc).
#include "Item.h"

// One class per classname. Quantity is health/armor/ammo amount or powerup time in seconds.
#define QIO_ITEM_CLASS(className, kind, quantity, respawnSeconds, model0, model1)	\
class className : public Item {														\
public:																				\
	DECLARE_CLASS( className );														\
	className() {																	\
		setItemInfo(kind,quantity,respawnSeconds,model0,model1);					\
	}																				\
};																					\
DEFINE_CLASS(className, "Item");

// Quake3 respawn times (seconds)
#define Q3_RESPAWN_ARMOR		25
#define Q3_RESPAWN_HEALTH		35
#define Q3_RESPAWN_AMMO			40
#define Q3_RESPAWN_HOLDABLE		60
#define Q3_RESPAWN_MEGAHEALTH	35
#define Q3_RESPAWN_POWERUP		120

//
// health (Item_Health itself is in Item_Health.cpp)
//
QIO_ITEM_CLASS(Item_Health_Small, IK_HEALTH, 5, Q3_RESPAWN_HEALTH,
	"models/powerups/health/small_cross.md3", "models/powerups/health/health_s.mdc")
QIO_ITEM_CLASS(Item_Health_Large, IK_HEALTH, 50, Q3_RESPAWN_HEALTH,
	"models/powerups/health/large_cross.md3", "models/powerups/health/health_l.mdc")
QIO_ITEM_CLASS(Item_Health_Mega, IK_MEGAHEALTH, 100, Q3_RESPAWN_MEGAHEALTH,
	"models/powerups/health/mega_cross.md3", 0)

//
// armor (Item_Armor_Body is in Item_Armor_Body.cpp)
//
QIO_ITEM_CLASS(Item_Armor_Shard, IK_ARMOR, 5, Q3_RESPAWN_ARMOR,
	"models/powerups/armor/shard.md3", 0)
QIO_ITEM_CLASS(Item_Armor_Combat, IK_ARMOR, 50, Q3_RESPAWN_ARMOR,
	"models/powerups/armor/armor_yel.md3", 0)

//
// Quake3 ammo (Ammo_Grenades is in Ammo_Grenades.cpp)
//
QIO_ITEM_CLASS(Ammo_Shells, IK_AMMO, 10, Q3_RESPAWN_AMMO, "models/powerups/ammo/shotgunam.md3", 0)
QIO_ITEM_CLASS(Ammo_Bullets, IK_AMMO, 50, Q3_RESPAWN_AMMO, "models/powerups/ammo/machinegunam.md3", 0)
QIO_ITEM_CLASS(Ammo_Cells, IK_AMMO, 30, Q3_RESPAWN_AMMO, "models/powerups/ammo/plasmaam.md3", 0)
QIO_ITEM_CLASS(Ammo_Lightning, IK_AMMO, 60, Q3_RESPAWN_AMMO, "models/powerups/ammo/lightningam.md3", 0)
QIO_ITEM_CLASS(Ammo_Rockets, IK_AMMO, 5, Q3_RESPAWN_AMMO, "models/powerups/ammo/rocketam.md3", "models/powerups/ammo/amrocket.mdc")
QIO_ITEM_CLASS(Ammo_Slugs, IK_AMMO, 10, Q3_RESPAWN_AMMO, "models/powerups/ammo/railgunam.md3", 0)
QIO_ITEM_CLASS(Ammo_BFG, IK_AMMO, 15, Q3_RESPAWN_AMMO, "models/powerups/ammo/bfgam.md3", 0)
// Team Arena
QIO_ITEM_CLASS(Ammo_Nails, IK_AMMO, 20, Q3_RESPAWN_AMMO, "models/powerups/ammo/nailgunam.md3", 0)
QIO_ITEM_CLASS(Ammo_Mines, IK_AMMO, 10, Q3_RESPAWN_AMMO, "models/powerups/ammo/proxmineam.md3", 0)
QIO_ITEM_CLASS(Ammo_Belt, IK_AMMO, 100, Q3_RESPAWN_AMMO, "models/powerups/ammo/chaingunam.md3", 0)

//
// Quake3 powerups and holdables
//
QIO_ITEM_CLASS(Item_Quad, IK_POWERUP, 30, Q3_RESPAWN_POWERUP, "models/powerups/instant/quad.md3", 0)
QIO_ITEM_CLASS(Item_Enviro, IK_POWERUP, 30, Q3_RESPAWN_POWERUP, "models/powerups/instant/enviro.md3", 0)
QIO_ITEM_CLASS(Item_Haste, IK_POWERUP, 30, Q3_RESPAWN_POWERUP, "models/powerups/instant/haste.md3", 0)
QIO_ITEM_CLASS(Item_Invis, IK_POWERUP, 30, Q3_RESPAWN_POWERUP, "models/powerups/instant/invis.md3", 0)
QIO_ITEM_CLASS(Item_Regen, IK_POWERUP, 30, Q3_RESPAWN_POWERUP, "models/powerups/instant/regen.md3", 0)
QIO_ITEM_CLASS(Item_Flight, IK_POWERUP, 60, Q3_RESPAWN_POWERUP, "models/powerups/instant/flight.md3", 0)
QIO_ITEM_CLASS(Holdable_Teleporter, IK_HOLDABLE, 60, Q3_RESPAWN_HOLDABLE, "models/powerups/holdable/teleporter.md3", 0)
QIO_ITEM_CLASS(Holdable_Medkit, IK_HOLDABLE, 60, Q3_RESPAWN_HOLDABLE, "models/powerups/holdable/medkit.md3", 0)
// Team Arena
QIO_ITEM_CLASS(Holdable_Kamikaze, IK_HOLDABLE, 60, Q3_RESPAWN_HOLDABLE, "models/powerups/kamikazi.md3", 0)
QIO_ITEM_CLASS(Holdable_Portal, IK_HOLDABLE, 60, Q3_RESPAWN_HOLDABLE, "models/powerups/holdable/porter.md3", 0)
QIO_ITEM_CLASS(Holdable_Invulnerability, IK_HOLDABLE, 60, Q3_RESPAWN_HOLDABLE, "models/powerups/holdable/invulnerability.md3", 0)
QIO_ITEM_CLASS(Item_Scout, IK_POWERUP, 30, 0, "models/powerups/scout.md3", 0)
QIO_ITEM_CLASS(Item_Guard, IK_POWERUP, 30, 0, "models/powerups/guard.md3", 0)
QIO_ITEM_CLASS(Item_Doubler, IK_POWERUP, 30, 0, "models/powerups/doubler.md3", 0)
QIO_ITEM_CLASS(Item_AmmoRegen, IK_POWERUP, 30, 0, "models/powerups/ammo.md3", 0)
QIO_ITEM_CLASS(Item_RedCube, IK_TEAM, 0, 0, "models/powerups/orb/r_orb.md3", 0)
QIO_ITEM_CLASS(Item_BlueCube, IK_TEAM, 0, 0, "models/powerups/orb/b_orb.md3", 0)
// CTF flags (not picked up until Qio has a CTF game mode)
QIO_ITEM_CLASS(Team_CTF_RedFlag, IK_TEAM, 0, 0, "models/flags/r_flag.md3", 0)
QIO_ITEM_CLASS(Team_CTF_BlueFlag, IK_TEAM, 0, 0, "models/flags/b_flag.md3", 0)
QIO_ITEM_CLASS(Team_CTF_NeutralFlag, IK_TEAM, 0, 0, "models/flags/n_flag.md3", 0)

//
// RTCW ammo (Ammo_9mm, Ammo_9mm_Small, Ammo_792mm_Small, Ammo_Panzerfaust exist as separate files)
//
QIO_ITEM_CLASS(Ammo_9mm_Large, IK_AMMO, 64, 0, "models/powerups/ammo/am9mm_l.mdc", "models/powerups/ammo/am9mm_l.md3")
QIO_ITEM_CLASS(Ammo_45cal_Small, IK_AMMO, 8, 0, "models/powerups/ammo/am45cal_s.mdc", "models/powerups/ammo/am45cal_s.md3")
QIO_ITEM_CLASS(Ammo_45cal, IK_AMMO, 16, 0, "models/powerups/ammo/am45cal_m.mdc", "models/powerups/ammo/am45cal_m.md3")
QIO_ITEM_CLASS(Ammo_45cal_Large, IK_AMMO, 24, 0, "models/powerups/ammo/am45cal_l.mdc", "models/powerups/ammo/am45cal_l.md3")
QIO_ITEM_CLASS(Ammo_792mm, IK_AMMO, 16, 0, "models/powerups/ammo/am792mm_m.mdc", "models/powerups/ammo/am792mm_m.md3")
QIO_ITEM_CLASS(Ammo_792mm_Large, IK_AMMO, 24, 0, "models/powerups/ammo/am792mm_l.mdc", "models/powerups/ammo/am792mm_l.md3")
QIO_ITEM_CLASS(Ammo_30cal_Small, IK_AMMO, 8, 0, "models/powerups/ammo/am30cal_s.mdc", "models/powerups/ammo/am30cal_s.md3")
QIO_ITEM_CLASS(Ammo_30cal, IK_AMMO, 16, 0, "models/powerups/ammo/am30cal_m.mdc", "models/powerups/ammo/am30cal_m.md3")
QIO_ITEM_CLASS(Ammo_30cal_Large, IK_AMMO, 24, 0, "models/powerups/ammo/am30cal_l.mdc", "models/powerups/ammo/am30cal_l.md3")
QIO_ITEM_CLASS(Ammo_127mm, IK_AMMO, 100, 0, "models/powerups/ammo/am127mm.mdc", "models/powerups/ammo/am127mm.md3")
QIO_ITEM_CLASS(Ammo_Grenades_American, IK_AMMO, 1, 0, "models/powerups/ammo/amgrenus_bag.mdc", "models/powerups/ammo/amgrenus_bag.md3")
QIO_ITEM_CLASS(Ammo_Dynamite, IK_AMMO, 1, 0, "models/powerups/ammo/dynamite.mdc", "models/powerups/ammo/dynamite.md3")
QIO_ITEM_CLASS(Ammo_Cell, IK_AMMO, 50, 0, "models/powerups/ammo/amcell.mdc", "models/powerups/ammo/amcell.md3")
QIO_ITEM_CLASS(Ammo_Fuel, IK_AMMO, 100, 0, "models/powerups/ammo/amfuel.mdc", "models/powerups/ammo/amfuel.md3")
QIO_ITEM_CLASS(Ammo_Charges, IK_AMMO, 1, 0, "models/powerups/ammo/amcharges.mdc", "models/powerups/ammo/amcharges.md3")

//
// RTCW items
//
QIO_ITEM_CLASS(Item_Clipboard, IK_GENERIC, 0, 0, "models/powerups/clipboard/clipboard.mdc", "models/powerups/clipboard/clipboard.md3")
QIO_ITEM_CLASS(Item_Health_Wall_Box, IK_HEALTH, 25, 0, "models/powerups/health/health_wallbox2.mdc", "models/powerups/health/health_wallbox2.md3")
QIO_ITEM_CLASS(Item_Stamina_Stein, IK_GENERIC, 30, 0, "models/powerups/instant/stamina_stein.mdc", "models/powerups/instant/stamina_stein.md3")
QIO_ITEM_CLASS(Item_Stamina_Brandy, IK_GENERIC, 30, 0, "models/powerups/instant/stamina_brandy2.mdc", "models/powerups/instant/stamina_brandy2.md3")
QIO_ITEM_CLASS(Item_Armor_Body_Hang, IK_ARMOR, 50, 0, "models/powerups/armor/armor_body2.mdc", "models/powerups/armor/armor_body2.md3")
QIO_ITEM_CLASS(Holdable_Wine, IK_HOLDABLE, 1, 0, "models/powerups/holdable/wine.mdc", "models/powerups/holdable/wine.md3")
QIO_ITEM_CLASS(Holdable_Stamina, IK_HOLDABLE, 1, 0, "models/powerups/holdable/stamina.mdc", "models/powerups/holdable/stamina.md3")
#define QIO_RTCW_HOLDABLE(className, name) \
	QIO_ITEM_CLASS(className, IK_HOLDABLE, 1, 0, "models/powerups/holdable/" name ".mdc", "models/powerups/holdable/" name ".md3")
QIO_RTCW_HOLDABLE(Holdable_11, "11")
QIO_RTCW_HOLDABLE(Holdable_12, "12")
QIO_RTCW_HOLDABLE(Holdable_13, "13")
QIO_RTCW_HOLDABLE(Holdable_14, "14")
QIO_RTCW_HOLDABLE(Holdable_15, "15")
QIO_RTCW_HOLDABLE(Holdable_Book1, "venom_book")
QIO_RTCW_HOLDABLE(Holdable_Book2, "paranormal_book")
QIO_RTCW_HOLDABLE(Holdable_Book3, "zemphr_book")
QIO_RTCW_HOLDABLE(Holdable_P_Elec, "elec")
QIO_RTCW_HOLDABLE(Holdable_P_Fire, "fire")
QIO_RTCW_HOLDABLE(Holdable_P_Water, "water")
QIO_RTCW_HOLDABLE(Holdable_Skull, "skull")
QIO_ITEM_CLASS(Ammo_Speargun, IK_AMMO, 10, 0, "models/powerups/ammo/amspear.mdc", "models/powerups/ammo/amspear.md3")
QIO_ITEM_CLASS(Ammo_Speargun_CO2, IK_AMMO, 10, 0, "models/powerups/ammo/amspear.mdc", "models/powerups/ammo/amspear.md3")

//
// RTCW keys (picked up, used by scripts/doors later)
//
#define QIO_RTCW_KEY(className, name) \
	QIO_ITEM_CLASS(className, IK_GENERIC, 0, 0, "models/powerups/keys/" name ".mdc", "models/powerups/keys/" name ".md3")
QIO_RTCW_KEY(Key_Binocs, "binoculars")
QIO_RTCW_KEY(Key_Chalice2, "chalice")
QIO_RTCW_KEY(Key_Eye3, "eye")
QIO_RTCW_KEY(Key_Key7, "key7")
QIO_RTCW_KEY(Key_Key8, "key")
QIO_RTCW_KEY(Key_Key9, "key")
QIO_RTCW_KEY(Key_Key10, "key")
QIO_RTCW_KEY(Key_Key11, "key")
QIO_RTCW_KEY(Key_Key12, "key")
QIO_RTCW_KEY(Key_Key13, "key")
QIO_RTCW_KEY(Key_Key14, "key")
QIO_RTCW_KEY(Key_Key15, "key")
QIO_RTCW_KEY(Key_Key16, "key")
QIO_RTCW_KEY(Key_Radio4, "radio_port")
QIO_RTCW_KEY(Key_SatchelCharge5, "satchel_charge")
QIO_RTCW_KEY(Key_Skull1, "skull")

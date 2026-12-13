// Octane - the weapons of game build 1.0.2.1 and their keys, from the list in ViceHook's menu/weaponlist.h (MIT).
#pragma once
#include <cstdint>

// How many of a kind you can carry at once is the game's rule: 2 long guns, 2 handguns, 1 melee weapon. The numbers are its own.
enum class Carry { Free = 0, Melee = 1, Handgun = 2, LongGun = 3 };
struct Weapon { const char* name; uint32_t key; };
struct Rack { const char* title; Carry carry; const Weapon* weapons; int count; };

inline constexpr Weapon kW0[] = {
    {"Duke 1922 Pistol", 0x63701876}, {"Fairview Kalinga .50", 0x29EB8AE0}, {"Girardi ES9 Pistol", 0x362C337E},
    {"Girardi ES18 Pistol", 0xB46F4EFE},
    {"Klose K17 MCD Pistol", 0x58A6DAA2}, {"Klose K17 Pistol", 0x5875B5DC}, {"Pistol", 0x7F0243FE},
    {"Schlamm DRX Pistol", 0x9FCAD864}, {"Scorpio Nipper .38", 0xA0F6D6A7},
};
inline constexpr Weapon kW1[] = {
    {"Duke Mustang .357 Revolver", 0x63900E61}, {"Hawk & Little .38", 0xB0942FB7}, {"Hawk & Little Morgan", 0x796A1F2A},
    {"Scorpio Akulus Revolver", 0xA96D4140}, {"Wortham WCR1", 0x40C2BFB8},
};
inline constexpr Weapon kW2[] = {
    {"AdB PD-90", 0x78F78BAD}, {"BZI Vatra", 0x5EA6E528}, {"Deever Tech DSG SMG", 0x3B209582}, {"Schlamm DW-9 SMG", 0x42A2194A},
    {"Vom Feuer VF5", 0x9B877501}, {"Vom Feuer VF5C", 0xEDDA1BF8}, {"Wortham W-10", 0x241C85A2}, {"Zhang Wu Type 9", 0x817F229B},
};
inline constexpr Weapon kW3[] = {
    {"Fortune & Son Gorse 425", 0x73C0E6BD}, {"Fortune & Son Moreland 850", 0xF238661C}, {"Girardi AZ1200 Shotgun", 0x2E40179C},
    {"Girardi Super400 Shotgun", 0xA4C51AAE}, {"Girardi Verro Shotgun", 0x218CBD7D}, {"Goodwin Comshot 12", 0x8A47693C},
    {"Kozlov KVGA-12", 0x62315124}, {"Mason & Keen Longshot", 0x6EE185AC}, {"Mason & Keen Shortstraw", 0xDD26FA33},
    {"Shotgun", 0xE33BF980}, {"Shrewsbury Drifter Shotgun", 0x3A7F4DE1}, {"Shrewsbury Hobo Shotgun", 0xF6A49C8C},
};
inline constexpr Weapon kW4[] = {
    {"AdB FRA", 0xD20C3144}, {"Assault Rifle", 0xA13BCF8E}, {"Duke 556 Assault Rifle", 0x298D4E30},
    {"Hillinger Heathen", 0x1CDD313E}, {"Kozlov Hind Assault Rifle", 0x01B42DD9}, {"Kozlov KZ-59", 0x5DD5E66D},
    {"Vom Feuer VF-G1", 0xB371B958},
};
inline constexpr Weapon kW5[] = {
    {"Hawk & Little Mediator", 0xE685E32F}, {"Hillinger M306", 0xACBF3E81}, {"Hillinger M306 TMR", 0xCF339C0D},
    {"Wortham W-14", 0x77080F3E}, {"Wortham W-22", 0x5694B416},
};
inline constexpr Weapon kW6[] = {
    {"Fairview FF-50", 0xF6F083A9}, {"Fairview FF-SR", 0x2F824957}, {"Fortune & Son Laird 350", 0x13A8DC79},
    {"Shrewsbury SM-69", 0x3DB03763}, {"Shrewsbury SMS-01", 0xC4E9D4ED},
};
inline constexpr Weapon kW7[] = {
    {"AdB M350", 0xD1882243}, {"Goodwin LMG 6", 0xF2FB85F4},
};
inline constexpr Weapon kW8[] = {
    {"Arras Bullhead", 0x9C7767FE}, {"Deever Tech GLR40", 0x7115D13A}, {"Hauners H-AT 1", 0x1FEF3CBD},
    {"Hauners H-AT 2", 0x5DDF8E20}, {"Hillinger Boomer", 0x9A605B86},
};
inline constexpr Weapon kW9[] = {
    {"Flash Grenade", 0x82ACE2D4}, {"Frag Grenade", 0xC24E18BF}, {"Molotov", 0x517AB3F0}, {"Sticky Bomb", 0x25EAE03C},
};
inline constexpr Weapon kW10[] = {
    {"Arras Flasher", 0xCECD88AB}, {"Coil Shocker", 0xF591E1D5},
};
inline constexpr Weapon kW11[] = {
    {"Aluminum Bat", 0xA856495A}, {"Baseball Bat", 0x29E48687}, {"Baton", 0x304358ED}, {"Brass Knuckles", 0xE9578D10},
    {"Bushcraft Knife", 0x8D6185FC}, {"Chef's Knife", 0x98E79C22}, {"Claw Hammer 1", 0x3BB4EDF6}, {"Claw Hammer 2", 0xF59F9D17},
    {"Claw Hammer 3", 0x573FE73A}, {"Cleaver", 0xD5B28DE0}, {"Club Hammer", 0x92B24A47}, {"Combat Knife", 0x4969611C},
    {"Crowbar", 0xD39BACD9}, {"Diving Knife", 0xEC26DA4A}, {"EDC Knife", 0xBB98E9A9}, {"Fillet Knife", 0x1F1A340C},
    {"Hunting Knife", 0x6B992EEE}, {"Machete", 0xED6E6008}, {"Mallet", 0x72E7B75C}, {"Pipe", 0x2EDAFB4B},
    {"Pipe Wrench 1", 0xDC972F17}, {"Pipe Wrench 2", 0x2ADA4BA0}, {"Pool Cue", 0x25DCBACC}, {"Shovel 1", 0xFB1F3128},
    {"Shovel 2", 0x57DF654F}, {"Shovel 3", 0xCD41EFD4}, {"Sledgehammer", 0x027DF103}, {"Spade", 0x44B3E022},
    {"Survival Knife", 0xA17B7528}, {"Switchblade", 0x3DEF9F33}, {"Torque Wrench", 0xC64CC482}, {"Vegetable Knife", 0x8A545EC9},
    {"Wrench", 0x6531E559},
};
inline constexpr Weapon kW12[] = {
    {"Binoculars", 0x9B1C613C}, {"Binoculars, High-Tech", 0xA120AF7B}, {"Camera", 0xA6023444}, {"Flashlight", 0xEBA4BBDE},
    {"Gas Can", 0xA2FB1CAE}, {"Metal Detector", 0xD17E2826},
};
inline constexpr Weapon kW13[] = {
    {"Basketball", 0x665A20B5}, {"Fishing Rod", 0xCCCA787D}, {"Football", 0x300AEA9F}, {"Golf Club (Driver)", 0x0208AC5F},
    {"Golf Club (Iron)", 0x2B14D923}, {"Golf Club (Putter)", 0x1D1EABBB}, {"Golf Club (Wedge)", 0x6D3C24F6},
    {"Tennis Racket", 0x7B806ACE}, {"Volleyball", 0xC35C9BF1}, {"Wheee Disc", 0x48281305},
};
inline constexpr Weapon kW14[] = {
    {"Easter Egg", 0xB77A8708}, {"Golf Club", 0x74FBF8D2}, {"Mini Football", 0x9BFBEA47},
    {"Wrench", 0x535741A4},
};

inline constexpr Rack kRacks[] = {
    {"Pistols", Carry::Handgun, kW0, 9},
    {"Revolvers", Carry::Handgun, kW1, 5},
    {"SMGs", Carry::LongGun, kW2, 8},
    {"Shotguns", Carry::LongGun, kW3, 12},
    {"Assault Rifles", Carry::LongGun, kW4, 7},
    {"Tactical Rifles", Carry::LongGun, kW5, 5},
    {"Sniper Rifles", Carry::LongGun, kW6, 5},
    {"Machine Guns", Carry::LongGun, kW7, 2},
    {"Launchers", Carry::LongGun, kW8, 5},
    {"Thrown", Carry::Free, kW9, 4},
    {"Special", Carry::Handgun, kW10, 2},
    {"Melee", Carry::Melee, kW11, 33},
    {"Tools", Carry::Free, kW12, 6},
    {"Sports", Carry::Free, kW13, 10},
    {"Other", Carry::Free, kW14, 4},
};

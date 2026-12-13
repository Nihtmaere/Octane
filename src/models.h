// Octane - the vehicles of game build 1.0.2.1 (names of the model files, from the list in ViceHook's menu/spawnlist.h, MIT). Trains are left
// out: they only run on rails.
#pragma once

struct Model { const char* model; const char* name; };  // the game's name and ours
struct Kind { const char* title; float ahead; const Model* models; int count; };  // ahead: metres in front of you

inline constexpr Model kModels0[] = {
    {"emerus", "Emerus"}, {"furia", "Furia"}, {"tempesta", "Tempesta"}, {"thrax", "Thrax"}, {"vitello", "Vitello"},
    {"zorrusso", "Zorrusso"},
};
inline constexpr Model kModels1[] = {
    {"banshee", "Banshee"}, {"carbonizzare", "Carbonizzare"}, {"comet7", "Comet"}, {"cometretro", "Comet Retro"},
    {"coquette", "Coquette"}, {"coquette4", "Coquette D10"}, {"elegy", "Elegy"}, {"growler", "Growler"},
    {"italirsx", "Itali RSX"}, {"jugular", "Jugular"}, {"neon", "Neon"}, {"paragon", "Paragon"}, {"raiden", "Raiden"},
    {"schutzen", "Schutzen"},
};
inline constexpr Model kModels2[] = {
    {"cheetah2", "Cheetah Classic"}, {"coquette2", "Coquette Classic"}, {"infernus2", "Infernus Classic"}, {"lasso", "Lasso"},
    {"mambagt", "Mamba GT"}, {"wymankitcar", "Wyman Kit Car"},
};
inline constexpr Model kModels3[] = {
    {"buccaneer", "Buccaneer"}, {"chino", "Chino"}, {"deviant", "Deviant"}, {"dominator", "Dominator"},
    {"dominator7", "Dominator ASP"}, {"dominatorclassic", "Dominator Classic"}, {"dominator9", "Dominator GT"},
    {"gauntlet5", "Gauntlet Classic Custom"}, {"gauntlet4", "Gauntlet Hellfire"}, {"phoenix", "Phoenix"}, {"ruiner", "Ruiner"},
    {"stallion", "Stallion"}, {"transgressor", "Transgressor"}, {"tulip", "Tulip"}, {"tulip2", "Tulip M-100"}, {"vamos", "Vamos"},
    {"vigero3", "Vigero ZX Convertible"},
};
inline constexpr Model kModels4[] = {
    {"drafter", "8F Drafter"}, {"akane", "Akane"}, {"arcturus", "Arcturus"}, {"blista2", "Blista Compact"}, {"cypher", "Cypher"},
    {"fr36", "FR36"}, {"futo", "Futo"}, {"penumbra", "Penumbra"}, {"penumbraff", "Penumbra FF"}, {"vectre", "Vectre"},
    {"windsor2", "Windsor Drop"}, {"zion2", "Zion Cabrio"},
};
inline constexpr Model kModels5[] = {
    {"devanity", "Devanity"}, {"hermes", "Hermes"}, {"hustler", "Hustler"}, {"impaler6", "Impaler LX"}, {"manana", "Manana"},
    {"parkland", "Parkland"}, {"sentinelclassic2", "Sentinel Classic"}, {"slamvan", "Slamvan"}, {"stanier55", "Stanier '55"},
    {"sungrazer", "Sungrazer"}, {"woodland", "Woodland"},
};
inline constexpr Model kModels6[] = {
    {"animus", "Animus"}, {"asterope2", "Asterope GZ"}, {"bogan", "Bogan"}, {"buffalo", "Buffalo"}, {"buffalo6", "Buffalo 6"},
    {"chavosxs", "Chavos XS"}, {"emperor", "Emperor"}, {"feroci", "Feroci"}, {"greta", "Greta"}, {"grouse", "Grouse"},
    {"impaler5", "Impaler SZ"}, {"intruder", "Intruder"}, {"lowline", "Lowline"}, {"meritlx", "Merit LX"}, {"pmp700", "PMP 700"},
    {"primo", "Primo"}, {"schafters", "Schafter S"}, {"schafter3", "Schafter V12"}, {"stanier", "Stanier"},
    {"stanierg2", "Stanier G2"}, {"sugoi", "Sugoi"}, {"sultan", "Sultan"}, {"tailgater2", "Tailgater S"}, {"vstr", "V-STR"},
    {"willard", "Willard"},
};
inline constexpr Model kModels7[] = {
    {"aleutian", "Aleutian"}, {"allander", "Allander"}, {"astron", "Astron"}, {"baller2", "Baller 2"}, {"baller8", "Baller ST-D"},
    {"cavalcade3", "Cavalcade XL"}, {"dorado", "Dorado"}, {"dubsta", "Dubsta"}, {"granger", "Granger"},
    {"granger3600lx", "Granger 3600LX"}, {"gresleyxt", "Gresley XT"}, {"hellion", "Hellion"}, {"jubilee", "Jubilee"},
    {"landstalker2", "Landstalker XL"}, {"montagne", "Montagne"}, {"montagnexl", "Montagne XL"}, {"reblagts", "Rebla GTS"},
    {"toros", "Toros"}, {"xls", "XLS"},
};
inline constexpr Model kModels8[] = {
    {"bison", "Bison"}, {"bison1800", "Bison 1800"}, {"bison3800", "Bison 3800"}, {"bison4", "Bison 4x4"},
    {"bison900", "Bison 900"}, {"bobcatxl", "Bobcat XL"}, {"caracara4x4", "Caracara 4x4"}, {"contender", "Contender"},
    {"crawler", "Crawler"}, {"declasse500", "Declasse 500"}, {"ganado", "Ganado"}, {"kamacho", "Kamacho"},
    {"montagnepu", "Montagne Pickup"}, {"picador", "Picador"}, {"rancher", "Rancher"}, {"rebel", "Rebel"},
    {"reclaimer", "Reclaimer"}, {"reclaimerclassic", "Reclaimer Classic"}, {"riata", "Riata"}, {"riataclassic", "Riata Classic"},
    {"sandkingxt", "Sandking XT"}, {"walton", "Walton"}, {"yosemite", "Yosemite"}, {"yosemite1500", "Yosemite 1500"},
};
inline constexpr Model kModels9[] = {
    {"bandito", "Bandito"}, {"bfinjection4", "BF Injection"}, {"blast", "Blast (Quad)"}, {"blazer4", "Blazer (Quad)"},
    {"dominatorbuggy", "Dominator Buggy"}, {"marshall", "Marshall"}, {"mesa", "Mesa"}, {"outlaw", "Outlaw"}, {"swamp", "Swamp"},
    {"verus", "Verus (Quad)"}, {"wastelander", "Wastelander"},
};
inline constexpr Model kModels10[] = {
    {"alvinov1", "Alvino V1"}, {"avarus", "Avarus"}, {"carbonrs", "Carbon RS"}, {"cliffhanger", "Cliffhanger"},
    {"double", "Double T"}, {"enduro", "Enduro"}, {"esskey", "Esskey"}, {"fcr", "FCR"}, {"lectro", "Lectro"},
    {"manchez", "Manchez"}, {"nightblade2", "Nightblade"}, {"pulsebike", "Pulse"}, {"ragno", "Ragno"}, {"sanchez", "Sanchez"},
    {"sfb1000", "SFB 1000"}, {"sovereign107", "Sovereign 107"}, {"zombieb", "Zombie Bobber"},
};
inline constexpr Model kModels11[] = {
    {"aphid", "Aphid"}, {"bmx", "BMX"}, {"cruiser", "Cruiser"}, {"crusher", "Crusher"}, {"eboost", "E-Boost"}, {"erode", "Erode"},
    {"lombike", "LOM Bike"}, {"mobilityscooter", "Mobility Scooter"}, {"nimbe", "Nimbe"}, {"scorcher", "Scorcher"},
    {"tribike", "Tri-Cycles Race Bike"}, {"wheelchair", "Wheelchair"},
};
inline constexpr Model kModels12[] = {
    {"216cstreamer", "216C Streamer"}, {"dodo", "Dodo"}, {"duster", "Duster"}, {"duster2", "Duster 2"}, {"dzy", "DZY"},
    {"dzy200", "DZY 200"}, {"dzy80", "DZY 80"}, {"jet", "Jet"}, {"jet2", "Jet 2"}, {"lazer", "Lazer"}, {"mallard", "Mallard"},
    {"mammatus", "Mammatus"}, {"nimbus", "Nimbus"}, {"shamal", "Shamal"},
};
inline constexpr Model kModels13[] = {
    {"buzzard", "Buzzard"}, {"cargobob", "Cargobob"}, {"crake", "Crake"}, {"maverick", "Maverick"}, {"polmav", "Police Maverick"},
    {"seasparrow", "Sea Sparrow"}, {"supervolito", "Supervolito"}, {"swift", "Swift"}, {"valkyrie", "Valkyrie"},
    {"volatus", "Volatus"},
};
inline constexpr Model kModels14[] = {
    {"airgator", "Airgator"}, {"azure", "Azure"}, {"blade500", "Blade 500"}, {"bombora", "Bombora"}, {"calder", "Calder"},
    {"clarion", "Clarion"}, {"coastguard", "Coast Guard"}, {"cretacean", "Cretacean"}, {"dibnah", "Dibnah"}, {"dinghy", "Dinghy"},
    {"flatdeck", "Flat Deck"}, {"fortune", "Fortune"}, {"hemming", "Hemming"}, {"inflatableflamingo", "Inflatable Flamingo"},
    {"inflatabletowring", "Inflatable Tow Ring"}, {"kayak", "Kayak"}, {"lurepredator", "Lure Predator"}, {"marquis", "Marquis"},
    {"nepa", "Nepa"}, {"pontoon", "Pontoon"}, {"rhode", "Rhode"}, {"seacab", "Sea Cab"}, {"seaenchantress", "Sea Enchantress"},
    {"seashark", "Seashark"}, {"sedna", "Sedna"}, {"shasa", "Shasa"}, {"skivvy", "Skivvy"}, {"speeder700gt", "Speeder 700 GT"},
    {"squalo", "Squalo"}, {"tao", "Tao"}, {"torlan", "Torlan"}, {"yakuruna", "Yakuruna"},
};
inline constexpr Model kModels15[] = {
    {"ambulance", "Ambulance"}, {"ambulance2", "Ambulance 2"}, {"brigade", "Brigade"}, {"firetruk2", "Fire Truck"},
    {"riot", "Riot"}, {"stockade", "Stockade"},
};
inline constexpr Model kModels16[] = {
    {"apc", "APC"}, {"patriot3", "Patriot Mil-Spec"}, {"rhino", "Rhino"}, {"ridgway", "Ridgway"},
};
inline constexpr Model kModels17[] = {
    {"boxville", "Boxville"}, {"burrito", "Burrito"}, {"journey", "Journey"}, {"minivan", "Minivan"}, {"moocher", "Moocher"},
    {"rumpo", "Rumpo"}, {"shifter", "Shifter"}, {"speedo", "Speedo"}, {"spritz", "Spritz"}, {"taco", "Taco"},
    {"trotter", "Trotter"}, {"vivanite", "Vivanite"}, {"voyager", "Voyager"}, {"youga2", "Youga Classic"},
    {"yougaxl", "Youga XL"},
};
inline constexpr Model kModels18[] = {
    {"benson", "Benson"}, {"biff", "Biff"}, {"guardiantx2", "Guardian TX2"}, {"hauler", "Hauler"}, {"mb210", "MB210"},
    {"mule", "Mule"}, {"packer", "Packer"}, {"phantom3", "Phantom"}, {"rubble", "Rubble"}, {"tiptruck", "Tipper"},
    {"towtruck", "Tow Truck"},
};
inline constexpr Model kModels19[] = {
    {"airbus", "Airport Bus"}, {"bus2", "Bus"}, {"coach", "Coach"}, {"rentalbus", "Rental Shuttle Bus"}, {"shuttle", "Shuttle"},
};
inline constexpr Model kModels20[] = {
    {"airtug", "Airtug"}, {"bulldozer", "Bulldozer"}, {"caddy", "Caddy"}, {"caddy2", "Caddy 2"}, {"crane", "Crane"},
    {"digger", "Digger"}, {"dump", "Dump"}, {"forklift", "Forklift"}, {"furrowtc2350", "Furrow TC2350"},
    {"golfcarthotrod", "Golf Cart Hot Rod"}, {"iota", "Iota"}, {"muckspreader", "Muck Spreader"}, {"ripley", "Ripley"},
    {"sprayer", "Sprayer"}, {"spreader", "Spreader"}, {"telehandler", "Telehandler"}, {"tractor2", "Tractor"},
};
inline constexpr Model kModels21[] = {
    {"traileradvert", "Advert Trailer"}, {"trailerbaggage1", "Baggage Trailer 1"}, {"trailerbaggage2", "Baggage Trailer 2"},
    {"baletrailer", "Bale Trailer"}, {"trailerboats1", "Boat Trailer 1"}, {"trailerboats2", "Boat Trailer 2"},
    {"trailerboats3", "Boat Trailer 3"}, {"trailerboats4", "Boat Trailer 4"}, {"trailerboats5", "Boat Trailer 5"},
    {"trailerbox", "Box Trailer"}, {"trailercar", "Car Trailer"}, {"trailerfood", "Food Trailer"},
    {"freighttrailer", "Freight Trailer"}, {"trailerfuel", "Fuel Trailer"}, {"trailergenerator", "Generator Trailer"},
    {"trailergooseneck", "Gooseneck Trailer"}, {"graintrailer", "Grain Trailer"}, {"trailerjetfuel", "Jet Fuel Trailer"},
    {"trailerlivestock", "Livestock Trailer"}, {"trailermotorbike", "Motorcycle Trailer"}, {"quadtrailer", "Quad Trailer"},
    {"trailers", "Semi-Trailer"}, {"trailersmall", "Small Trailer"}, {"trailersmoker", "Smoker Trailer"},
    {"trailertip", "Tipper Trailer"}, {"traileruld1", "ULD Trailer 1"}, {"traileruld2", "ULD Trailer 2"},
    {"trailerwyman", "Wyman Trailer"},
};

inline constexpr Kind kKinds[] = {
    {"Super", 7.f, kModels0, 6},
    {"Sports", 7.f, kModels1, 14},
    {"Sports Classics", 7.f, kModels2, 6},
    {"Muscle", 7.f, kModels3, 17},
    {"Coupes & Compacts", 7.f, kModels4, 12},
    {"Classics & Custom", 7.f, kModels5, 11},
    {"Sedans", 7.f, kModels6, 25},
    {"SUVs", 7.f, kModels7, 19},
    {"Pickups", 8.f, kModels8, 24},
    {"Off-Road", 8.f, kModels9, 11},
    {"Motorcycles", 5.f, kModels10, 17},
    {"Bicycles & Scooters", 5.f, kModels11, 12},
    {"Planes", 20.f, kModels12, 14},
    {"Helicopters", 14.f, kModels13, 10},
    {"Boats", 12.f, kModels14, 32},
    {"Emergency", 8.f, kModels15, 6},
    {"Military", 10.f, kModels16, 4},
    {"Vans", 8.f, kModels17, 15},
    {"Trucks", 11.f, kModels18, 11},
    {"Buses", 12.f, kModels19, 5},
    {"Work & Farm", 9.f, kModels20, 17},
    {"Trailers", 12.f, kModels21, 28},
};

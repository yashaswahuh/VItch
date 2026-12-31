#include "catalog.hpp"
#include "landmarks_data.hpp"
#include "vehicles_data.hpp"
#include "weapons_data.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <unordered_set>

namespace vitch::catalog {

namespace {

std::vector<CatalogEntry> g_vehicles;
std::vector<VehicleClassGroup> g_vehicleClasses;
std::vector<CatalogEntry> g_weapons;
std::vector<WeaponClassGroup> g_weaponClasses;
std::vector<LandmarkEntry> g_landmarks;
std::vector<CatalogEntry> g_squadPeds;
std::vector<CatalogEntry> g_peds;
std::vector<PedClassGroup> g_pedClasses;
std::unordered_map<uint32_t, std::string> g_clothingNames;
std::unordered_map<uint32_t, std::string> g_clothingIds;
std::unordered_set<uint32_t> g_clothingKeys;
std::vector<PartCatalogEntry> g_vehicleParts;
bool g_dynVehDone = false;
bool g_dynWepDone = false;
bool g_dynAddonDone = false;
bool g_dynPartsDone = false;
bool g_dynAddonPedDone = false;
bool g_dynPedDone = false;
bool g_dynClothingDone = false;
int g_dynVehRetries = 0;
int g_dynWepRetries = 0;
int g_dynAddonRetries = 0;
int g_dynAddonPedRetries = 0;
int g_dynPartsRetries = 0;
int g_dynPedRetries = 0;
int g_dynClothingRetries = 0;
uint32_t g_catalogVersion = 1;

// Lightweight parser for ViceHook's catalogGet flat JSON object array:
// [{"kind":"vehicle","key":"4892be1f9e76de37","id":"banshee","label":"...","name":"Banshee","addon":true}, ...]
std::string ExtractJsonString(const std::string& obj, const char* field) {
    std::string needle = "\"";
    needle += field;
    needle += "\"";
    size_t pos = obj.find(needle);
    if (pos == std::string::npos) return {};
    pos = obj.find(':', pos + needle.size());
    if (pos == std::string::npos) return {};
    pos = obj.find('"', pos + 1);
    if (pos == std::string::npos) return {};
    ++pos;
    std::string out;
    while (pos < obj.size()) {
        char c = obj[pos++];
        if (c == '\\' && pos < obj.size()) {
            char next = obj[pos++];
            if (next == '"' || next == '\\' || next == '/') out.push_back(next);
            else if (next == 'n') out.push_back(' ');
            else out.push_back(next);
        } else if (c == '"') {
            break;
        } else {
            out.push_back(c);
        }
    }
    return out;
}

bool ExtractJsonBool(const std::string& obj, const char* field) {
    std::string needle = "\"";
    needle += field;
    needle += "\"";
    size_t pos = obj.find(needle);
    if (pos == std::string::npos) return false;
    pos = obj.find(':', pos + needle.size());
    if (pos == std::string::npos) return false;
    while (pos + 1 < obj.size() && (obj[pos + 1] == ' ' || obj[pos + 1] == '\t')) ++pos;
    return obj.compare(pos + 1, 4, "true") == 0;
}

uint64_t ParseHex64(const std::string& s) {
    if (s.empty()) return 0;
    return std::strtoull(s.c_str(), nullptr, 16);
}

void ParseCatalogArray(const std::string& json, bool isVehicle, std::vector<CatalogEntry>& target) {
    size_t i = 0;
    while (i < json.size()) {
        const size_t open = json.find('{', i);
        if (open == std::string::npos) break;
        const size_t close = json.find('}', open + 1);
        if (close == std::string::npos) break;
        i = close + 1;

        std::string obj = json.substr(open, close - open + 1);
        const std::string keyStr = ExtractJsonString(obj, "key");
        const std::string id = ExtractJsonString(obj, "id");
        std::string name = ExtractJsonString(obj, "name");
        const bool addon = ExtractJsonBool(obj, "addon");

        if (keyStr.empty()) continue;
        const uint64_t parsedKey = ParseHex64(keyStr);
        if (parsedKey == 0) continue;

        if (name.empty()) name = !id.empty() ? id : keyStr;

        // Deduplicate by key
        bool exists = false;
        for (auto& existing : target) {
            if ((isVehicle && existing.key64 == parsedKey) ||
                (!isVehicle && existing.hash32 == static_cast<uint32_t>(parsedKey))) {
                if (existing.name == existing.id && !name.empty()) existing.name = name;
                exists = true;
                break;
            }
        }
        if (exists) continue;

        CatalogEntry e;
        e.id = id.empty() ? keyStr : id;
        e.name = name;
        e.category = addon ? "Add-on" : (isVehicle ? "Game" : "Weapon");
        e.isAddon = addon;
        if (isVehicle) e.key64 = parsedKey;
        else e.hash32 = static_cast<uint32_t>(parsedKey);
        target.push_back(std::move(e));
    }
}

void ParsePartsArray(const std::string& json, std::vector<PartCatalogEntry>& target) {
    target.clear();
    size_t i = 0;
    while (i < json.size()) {
        const size_t open = json.find('{', i);
        if (open == std::string::npos) break;
        const size_t close = json.find('}', open + 1);
        if (close == std::string::npos) break;
        i = close + 1;

        std::string obj = json.substr(open, close - open + 1);
        const std::string keyStr = ExtractJsonString(obj, "key");
        const std::string id = ExtractJsonString(obj, "id");
        std::string name = ExtractJsonString(obj, "name");
        std::string slot = ExtractJsonString(obj, "slot");

        if (keyStr.empty()) continue;
        const uint32_t partId = static_cast<uint32_t>(ParseHex64(keyStr));
        if (partId == 0) continue;

        if (name.empty()) name = !id.empty() ? id : keyStr;
        if (slot.empty()) slot = "Part";

        PartCatalogEntry p;
        p.id = partId;
        p.name = std::move(name);
        p.slot = std::move(slot);
        target.push_back(std::move(p));
    }
}

void AddDefaultVeh(const char* id, const char* name, const char* cat, uint64_t explicitKey = 0) {
    CatalogEntry e;
    e.id = id;
    e.name = name;
    e.category = cat;
    e.key64 = explicitKey ? explicitKey : ModelKey64(id);
    g_vehicles.push_back(std::move(e));
}

void AddDefaultWep(const char* id, const char* name, const char* cat, uint32_t explicitHash = 0) {
    CatalogEntry e;
    e.id = id;
    e.name = name;
    e.category = cat;
    e.hash32 = explicitHash ? explicitHash : Joaat(id);
    g_weapons.push_back(std::move(e));
}

void ClassifyPed(CatalogEntry& e) {
    if (e.isAddon) {
        e.category = "Add-on Peds";
        return;
    }
    if (e.id.rfind("a_c_", 0) == 0) {
        e.category = "Animals";
    } else if (e.id.rfind("player_", 0) == 0 || e.id.rfind("cs_", 0) == 0 || e.id.rfind("ig_", 0) == 0) {
        e.category = "Story & Lead";
    } else if (e.id.rfind("s_m_y_cop", 0) == 0 || e.id.rfind("s_m_y_swat", 0) == 0 ||
               e.id.find("police") != std::string::npos || e.id.find("security") != std::string::npos ||
               e.id.find("cop") != std::string::npos || e.id.find("marine") != std::string::npos ||
               e.id.find("fib") != std::string::npos || e.id.find("armoured") != std::string::npos) {
        e.category = "Police & Security";
    } else if (e.id.rfind("a_f_", 0) == 0) {
        e.category = "Ambient Women";
    } else if (e.id.rfind("a_m_", 0) == 0) {
        e.category = "Ambient Men";
    } else if (e.id.rfind("g_", 0) == 0) {
        e.category = "Gangs";
    } else if (e.category.empty() || e.category == "Game") {
        e.category = "Other Peds";
    }
}

void RebuildPedClasses() {
    static constexpr const char* kOrder[] = {
        "Add-on Peds", "Story & Lead", "Animals", "Police & Security",
        "Ambient Women", "Ambient Men", "Gangs", "Other Peds"
    };
    g_pedClasses.clear();
    for (const char* cat : kOrder) {
        PedClassGroup grp;
        grp.name = cat;
        for (size_t i = 0; i < g_peds.size(); ++i) {
            if (g_peds[i].category == cat) grp.indices.push_back(i);
        }
        if (!grp.indices.empty()) g_pedClasses.push_back(std::move(grp));
    }
}

void ParseClothingNames(const std::string& json) {
    size_t i = 0;
    while (i < json.size()) {
        const size_t open = json.find('{', i);
        if (open == std::string::npos) break;
        const size_t close = json.find('}', open + 1);
        if (close == std::string::npos) break;
        i = close + 1;

        const std::string obj = json.substr(open, close - open + 1);
        const std::string keyStr = ExtractJsonString(obj, "key");
        const std::string id = ExtractJsonString(obj, "id");
        std::string name = ExtractJsonString(obj, "name");
        if (keyStr.empty()) continue;
        const uint32_t h = static_cast<uint32_t>(ParseHex64(keyStr));
        if (h == 0) continue;
        g_clothingKeys.insert(h);
        if (!id.empty()) g_clothingIds[h] = id;
        if (name.empty()) name = id;
        if (!name.empty()) g_clothingNames[h] = name;
    }
}

void AddDefaultPed(const char* id, const char* name, const char* cat, uint64_t explicitKey = 0) {
    CatalogEntry e;
    e.id = id;
    e.name = name;
    e.category = cat;
    e.key64 = explicitKey ? explicitKey : ModelKey64(id);
    g_squadPeds.push_back(std::move(e));
}

const char* MapVehicleClass(const CatalogEntry& e) {
    if (e.isAddon) return "Add-on Vehicles";
    const std::string& c = e.category;
    if (c == "Cars hyper" || c == "Cars super") return "Super & Hyper";
    if (c == "Cars sport" || c == "Cars sport-classic") return "Sports";
    if (c == "Cars muscle" || c == "Cars custom") return "Muscle & Custom";
    if (c == "Cars coupe" || c == "Cars convertible") return "Coupes & Convertibles";
    if (c == "Cars sedan" || c == "Cars luxury" || c == "Cars electric") return "Sedans & Luxury";
    if (c == "Cars classic" || c == "Cars compact") return "Classics & Compacts";
    if (c == "Cars suv" || c == "Cars off-road" || c == "Quads") return "SUVs & Off-Road";
    if (c == "Cars pickup" || c == "Vans") return "Pickups & Vans";
    if (c == "Motorbikes" || c == "Bicycles-scooters-mobility") return "Motorbikes & Bikes";
    if (c == "Police" || c == "Ambulance" || c == "Fire" || c == "Coastguard" || c == "Security" || c == "Military") {
        return "Emergency & Military";
    }
    if (c == "Flyers") return "Aircraft";
    if (c.rfind("Boats", 0) == 0) return "Boats & Yachts";
    return "Commercial & Utility";
}

void RebuildVehicleClasses() {
    static constexpr const char* kOrder[] = {
        "Super & Hyper",
        "Sports",
        "Muscle & Custom",
        "Coupes & Convertibles",
        "Sedans & Luxury",
        "Classics & Compacts",
        "SUVs & Off-Road",
        "Pickups & Vans",
        "Motorbikes & Bikes",
        "Emergency & Military",
        "Aircraft",
        "Boats & Yachts",
        "Commercial & Utility",
        "Add-on Vehicles"
    };
    g_vehicleClasses.clear();
    for (const char* className : kOrder) {
        VehicleClassGroup grp;
        grp.name = className;
        for (size_t i = 0; i < g_vehicles.size(); ++i) {
            if (std::strcmp(MapVehicleClass(g_vehicles[i]), className) == 0) {
                grp.indices.push_back(i);
            }
        }
        if (!grp.indices.empty()) {
            g_vehicleClasses.push_back(std::move(grp));
        }
    }
}

}  // namespace

bool VerifyHashMath() {
    // Verified against ViceHook SDK docs (cpp-vehicles.md: kBanshee = 0x4892BE1F9E76DE37ull)
    // and cpp-world.md (kPistol = 0x63701876 = Joaat("WEAPONSPEC_PISTOL_SERVICE_DEFAULT")).
    const bool okModel = (ModelKey64("banshee") == 0x4892BE1F9E76DE37ULL);
    const bool okJoaat = (Joaat("WEAPONSPEC_PISTOL_SERVICE_DEFAULT") == 0x63701876U);
    return okModel && okJoaat;
}

void InitDefaults() {
    g_vehicles.clear();
    g_weapons.clear();
    g_squadPeds.clear();
    g_dynVehDone = false;
    g_dynWepDone = false;
    g_dynAddonDone = false;
    g_dynPartsDone = false;
    g_dynAddonPedDone = false;
    g_dynPedDone = false;
    g_dynClothingDone = false;
    g_dynVehRetries = 0;
    g_dynWepRetries = 0;
    g_dynAddonRetries = 0;
    g_dynAddonPedRetries = 0;
    g_dynPartsRetries = 0;
    g_dynPedRetries = 0;
    g_dynClothingRetries = 0;
    g_vehicleParts.clear();
    g_clothingNames.clear();
    g_clothingIds.clear();
    g_clothingKeys.clear();
    ++g_catalogVersion;

    // Put Banshee first as quick default, then load all 325 verified GTA VI vehicles from ViceHook spawnlist.
    AddDefaultVeh("banshee", "Banshee", "Cars sport", 0x4892BE1F9E76DE37ULL);

    for (int gi = 0; gi < vehdata::kVehicles.count; ++gi) {
        const auto& grp = vehdata::kVehicles.groups[gi];
        for (int mi = 0; mi < grp.count; ++mi) {
            const auto& m = grp.models[mi];
            if (m.key == 0x4892BE1F9E76DE37ULL) continue;  // already added first
            std::string pretty = m.name ? m.name : "";
            bool capNext = true;
            for (char& ch : pretty) {
                if (ch == '_' || ch == '-') {
                    ch = ' ';
                    capNext = true;
                } else if (capNext) {
                    ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
                    capNext = false;
                }
            }
            AddDefaultVeh(m.name, pretty.c_str(), grp.title, m.key);
        }
    }
    RebuildVehicleClasses();

    // Load all 117 verified GTA VI weapons across 15 categories from ViceHook weaponlist.h
    g_weaponClasses.clear();
    for (int gi = 0; gi < wepdata::kWeaponGroupCount; ++gi) {
        const auto& grp = wepdata::kWeapons[gi];
        WeaponClassGroup wcg;
        wcg.name = grp.title;
        wcg.combatDefault = grp.every;
        for (int wi = 0; wi < grp.count; ++wi) {
            const auto& w = grp.weapons[wi];
            const size_t idx = g_weapons.size();
            AddDefaultWep(w.name, w.name, grp.title, w.key);
            wcg.indices.push_back(idx);
        }
        if (!wcg.indices.empty()) {
            g_weaponClasses.push_back(std::move(wcg));
        }
    }

    // Load all 149 verified GTA VI landmarks from ViceHook landmarks.h
    g_landmarks.clear();
    g_landmarks.reserve(static_cast<size_t>(landmarkdata::kLandmarkCount));
    for (int i = 0; i < landmarkdata::kLandmarkCount; ++i) {
        const auto& lm = landmarkdata::kLandmarks[i];
        g_landmarks.push_back(LandmarkEntry{lm.name, lm.x, lm.y, lm.z});
    }

    // Verified GTA VI ped model keys (from ped.json: player_story000_00 = Lucia, player_story000_01 = Jason).
    AddDefaultPed("player_story000_01", "Jason",          "Lead", 0xFBF1DAE41545B75DULL);
    AddDefaultPed("player_story000_00", "Lucia",          "Lead", 0x6B13B6B43F959856ULL);
    AddDefaultPed("s_m_y_cop_01",       "Police Officer", "Security");
    AddDefaultPed("s_m_y_swat_01",      "SWAT Tactical",  "Security");
    AddDefaultPed("s_m_m_armoured_01",  "Armored Guard",  "Security");
    AddDefaultPed("s_m_y_marine_01",    "Marine",         "Military");
    AddDefaultPed("s_m_m_bouncer_01",   "Club Bouncer",   "Security");
    AddDefaultPed("s_m_m_fibsec_01",    "Federal Agent",  "Security");

    // Seed Model Changer & Ped Spawner list immediately so it works on frame 1
    g_peds.clear();
    for (const auto& sp : g_squadPeds) {
        CatalogEntry e = sp;
        ClassifyPed(e);
        g_peds.push_back(std::move(e));
    }
    RebuildPedClasses();
}

void PollDynamicCatalogs() {
    // 1. Add-on vehicles (retry up to 30 polls / ~60s because add-ons may finish streaming late).
    if (!g_dynAddonDone) {
        const int sz = catalogGet("addon-vehicle", nullptr, 0);
        if (sz > 2) {
            std::string json(static_cast<size_t>(sz) + 1, '\0');
            if (catalogGet("addon-vehicle", json.data(), sz + 1) > 0) {
                ParseCatalogArray(json, true, g_vehicles);
                RebuildVehicleClasses();
                g_dynAddonDone = true;
                ++g_catalogVersion;
            }
        } else if (sz < 0 || ++g_dynAddonRetries >= 30) {
            g_dynAddonDone = true;
        }
    }

    // 2. Full game vehicle catalogue (when ViceHook / vicerpf cache is ready).
    if (!g_dynVehDone) {
        const int sz = catalogGet("vehicle", nullptr, 0);
        if (sz > 2) {
            std::string json(static_cast<size_t>(sz) + 1, '\0');
            if (catalogGet("vehicle", json.data(), sz + 1) > 0) {
                ParseCatalogArray(json, true, g_vehicles);
                RebuildVehicleClasses();
                g_dynVehDone = true;
                ++g_catalogVersion;
                char msg[96];
                std::snprintf(msg, sizeof(msg), "VItch: loaded %zu vehicles from game catalogue", g_vehicles.size());
                modLog(msg);
            }
        } else if (sz < 0 || ++g_dynVehRetries >= 30) {
            g_dynVehDone = true;
        }
    }

    // 3. Full game weapon catalogue.
    if (!g_dynWepDone) {
        const int sz = catalogGet("weapon", nullptr, 0);
        if (sz > 2) {
            std::string json(static_cast<size_t>(sz) + 1, '\0');
            if (catalogGet("weapon", json.data(), sz + 1) > 0) {
                ParseCatalogArray(json, false, g_weapons);
                g_dynWepDone = true;
                ++g_catalogVersion;
                char msg[96];
                std::snprintf(msg, sizeof(msg), "VItch: loaded %zu weapons from game catalogue", g_weapons.size());
                modLog(msg);
            }
        } else if (sz < 0 || ++g_dynWepRetries >= 30) {
            g_dynWepDone = true;
        }
    }

    // 4. Vehicle parts catalogue (for live Mod Shop).
    if (!g_dynPartsDone) {
        const int sz = catalogGet("part", nullptr, 0);
        if (sz > 2) {
            std::string json(static_cast<size_t>(sz) + 1, '\0');
            if (catalogGet("part", json.data(), sz + 1) > 0) {
                ParsePartsArray(json, g_vehicleParts);
                g_dynPartsDone = true;
                ++g_catalogVersion;
                char msg[96];
                std::snprintf(msg, sizeof(msg), "VItch: loaded %zu vehicle parts from game catalogue", g_vehicleParts.size());
                modLog(msg);
            }
        } else if (sz < 0 || ++g_dynPartsRetries >= 30) {
            g_dynPartsDone = true;
        }
    }
    // 5. Add-on peds (retry up to 30 polls / ~60s).
    if (!g_dynAddonPedDone) {
        const int sz = catalogGet("addon-ped", nullptr, 0);
        if (sz > 2) {
            std::string json(static_cast<size_t>(sz) + 1, '\0');
            if (catalogGet("addon-ped", json.data(), sz + 1) > 0) {
                const size_t before = g_peds.size();
                ParseCatalogArray(json, true, g_peds);
                for (size_t i = before; i < g_peds.size(); ++i) {
                    g_peds[i].isAddon = true;
                    ClassifyPed(g_peds[i]);
                }
                RebuildPedClasses();
                g_dynAddonPedDone = true;
                ++g_catalogVersion;
            }
        } else if (sz < 0 || ++g_dynAddonPedRetries >= 30) {
            g_dynAddonPedDone = true;
        }
    }

    // 6. Full game ped & animal catalogue.
    if (!g_dynPedDone) {
        const int sz = catalogGet("ped", nullptr, 0);
        if (sz > 2) {
            std::string json(static_cast<size_t>(sz) + 1, '\0');
            if (catalogGet("ped", json.data(), sz + 1) > 0) {
                const size_t before = g_peds.size();
                ParseCatalogArray(json, true, g_peds);
                for (size_t i = before; i < g_peds.size(); ++i) {
                    ClassifyPed(g_peds[i]);
                }
                RebuildPedClasses();
                g_dynPedDone = true;
                ++g_catalogVersion;
                char msg[96];
                std::snprintf(msg, sizeof(msg), "VItch: loaded %zu peds & animals from game catalogue", g_peds.size());
                modLog(msg);
            }
        } else if (sz < 0 || ++g_dynPedRetries >= 30) {
            g_dynPedDone = true;
        }
    }

    // 7. Clothing catalogue for Wardrobe piece labels.
    if (!g_dynClothingDone) {
        const int sz = catalogGet("clothing", nullptr, 0);
        if (sz > 2) {
            std::string json(static_cast<size_t>(sz) + 1, '\0');
            if (catalogGet("clothing", json.data(), sz + 1) > 0) {
                ParseClothingNames(json);
                g_dynClothingDone = true;
                ++g_catalogVersion;
            }
        } else if (sz < 0 || ++g_dynClothingRetries >= 30) {
            g_dynClothingDone = true;
        }
    }
}

const std::vector<CatalogEntry>& Vehicles() { return g_vehicles; }
const std::vector<VehicleClassGroup>& VehicleClasses() { return g_vehicleClasses; }
const std::vector<CatalogEntry>& Weapons() { return g_weapons; }
const std::vector<WeaponClassGroup>& WeaponClasses() { return g_weaponClasses; }
const std::vector<LandmarkEntry>& Landmarks() { return g_landmarks; }
const std::vector<CatalogEntry>& SquadPeds() { return g_squadPeds; }
const std::vector<CatalogEntry>& Peds() { return g_peds; }
const std::vector<PedClassGroup>& PedClasses() { return g_pedClasses; }
std::string ClothingName(uint32_t itemHash) {
    auto it = g_clothingNames.find(itemHash);
    return (it != g_clothingNames.end()) ? it->second : std::string{};
}
std::string ClothingId(uint32_t itemHash) {
    auto it = g_clothingIds.find(itemHash);
    return (it != g_clothingIds.end()) ? it->second : std::string{};
}
bool IsClothingCatalogItem(uint32_t itemHash) {
    return itemHash != 0 && g_clothingKeys.find(itemHash) != g_clothingKeys.end();
}
bool ClothingCatalogReady() {
    return g_dynClothingDone && !g_clothingKeys.empty();
}
const std::vector<PartCatalogEntry>& VehicleParts() { return g_vehicleParts; }

const std::vector<SquadWeaponPreset>& SquadWeapons() {
    static const std::vector<SquadWeaponPreset> kW = {
        {"Duke 1922 Pistol",       0x63701876U},
        {"Vom Feuer VF5 SMG",      0x9B877501U},
        {"Duke 556 Assault Rifle", 0x298D4E30U},
        {"Goodwin Comshot 12",     0x8A47693CU},
        {"Fairview FF-50 Sniper",  0xF6F083A9U},
        {"Goodwin LMG 6",          0xF2FB85F4U},
    };
    return kW;
}

const std::vector<const char*>& PlatePresets() {
    static const std::vector<const char*> kPlates = {
        "VITCH 6", "VICE CTY", "LEONIDA", "TEQUILA", "GTA 6", "NONE"
    };
    return kPlates;
}

const std::vector<TimecyclePreset>& Timecycles() {
    static const std::vector<TimecyclePreset> kLooks = {
        {"None (Default)",    "",                     0,                                 0.0f},
        {"Night Vision",      "EquipmentNightVision", Joaat("EquipmentNightVision"),     1.0f},
        {"Cinema",            "cinema",               Joaat("cinema"),                   0.85f},
        {"Dark / Noir",       "BlackOut",             Joaat("BlackOut"),                 0.65f},
        {"Haze",              "DRUG_gas_huffin",      Joaat("DRUG_gas_huffin"),          0.45f},
        {"Underwater",        "underwater",           Joaat("underwater"),               0.75f},
    };
    return kLooks;
}

const std::vector<PaintPreset>& Paints() {
    static const std::vector<PaintPreset> kPaints = {
        {"Obsidian Black",   0x0B0C0E},
        {"Nardo Grey",       0x6E737B},
        {"Porsche Chalk",    0xD6D4CE},
        {"Alabaster White",  0xF2F0EB},
        {"Vice Vermilion",   0xE8453C},
        {"Rosso Corsa",      0xC8102E},
        {"Crimson Wine",     0x6E0D1E},
        {"Sunset Orange",    0xF25C19},
        {"Papaya Spark",     0xFF7B00},
        {"Racing Yellow",    0xF2C12E},
        {"Champagne Gold",   0xC9A96E},
        {"British Racing",   0x0D3B28},
        {"Apex Emerald",     0x18A86B},
        {"Acid Lime",        0x8CE024},
        {"Miami Teal",       0x00B8B8},
        {"Ice Cyan",         0x38D4F5},
        {"Riviera Blue",     0x1D8AE5},
        {"Cobalt Metallic",  0x1A3F9E},
        {"Midnight Navy",    0x0E1B3D},
        {"Ultraviolet",      0x5A2BE2},
        {"Plum Velvet",      0x4D174A},
        {"Flamingo Rose",    0xE05288},
        {"Vice Magenta",     0xFF2A85},
        {"Bronze Satin",     0x6B4B35},
    };
    return kPaints;
}

const std::vector<WeatherPreset>& Weathers() {
    // Verified GTA VI build 1.0.2.1 weather types (from ViceHook weatherlist.h).
    static const std::vector<WeatherPreset> kWeathers = {
        {"Sunny",          "AM_Sunny",             Joaat("AM_Sunny")},
        {"Clear",          "AM_Clear",             Joaat("AM_Clear")},
        {"High Pressure",  "AM_HighPressure",      Joaat("AM_HighPressure")},
        {"Clouds",         "AM_Clouds",            Joaat("AM_Clouds")},
        {"Mixed",          "AM_Mixed",             Joaat("AM_Mixed")},
        {"Overcast",       "AM_Overcast",          Joaat("AM_Overcast")},
        {"Haze",           "AM_Haze",              Joaat("AM_Haze")},
        {"Misty",          "AM_Misty",             Joaat("AM_Misty")},
        {"Fog",            "AM_Fog",               Joaat("AM_Fog")},
        {"Heavy Fog",      "AM_VeryFoggy",         Joaat("AM_VeryFoggy")},
        {"Drizzle",        "AM_Drizzle",           Joaat("AM_Drizzle")},
        {"Rain",           "AM_Rain",              Joaat("AM_Rain")},
        {"Heavy Rain",     "AM_HeavyRain",         Joaat("AM_HeavyRain")},
        {"Thunderstorm",   "AM_Thunder_Storm",     Joaat("AM_Thunder_Storm")},
        {"Lightning",      "AM_Thunder_Lightning", Joaat("AM_Thunder_Lightning")},
        {"Tropical Storm", "AM_Tropical_Storm",    Joaat("AM_Tropical_Storm")},
        {"Hurricane",      "AM_Hurricane",         Joaat("AM_Hurricane")},
        {"Sandstorm",      "SandStorm",            Joaat("SandStorm")},
    };
    return kWeathers;
}

const std::vector<HandlingPreset>& HandlingPresets() {
    static const std::vector<HandlingPreset> kPresets = {
        {"Stock",    "Factory vehicle physics",                   1.00f, 0.45f, 150.0f, 0.735f, 1.00f},
        {"Sport",    "High grip, strong brakes, sharper turn-in", 1.65f, 0.95f, 200.0f, 0.820f, 1.00f},
        {"Drift",    "Low rear grip, wide 60-deg steering lock",  0.54f, 0.65f, 165.0f, 1.080f, 0.95f},
        {"Hyper",    "Track downforce, 280 m/s cap, race brakes", 2.25f, 1.35f, 280.0f, 0.800f, 0.88f},
        {"Heavy",    "2.5x mass juggernaut ramming setup",        1.40f, 0.90f, 160.0f, 0.680f, 2.50f},
        {"Off-Road", "Planted dirt grip & controlled steering",   1.85f, 0.80f, 145.0f, 0.880f, 1.15f},
    };
    return kPresets;
}

bool DynamicVehiclesLoaded() { return g_dynVehDone; }
bool DynamicWeaponsLoaded() { return g_dynWepDone; }
bool DynamicPartsLoaded() { return g_dynPartsDone; }
uint32_t CatalogVersion() noexcept { return g_catalogVersion; }

}  // namespace vitch::catalog

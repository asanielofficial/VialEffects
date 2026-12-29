// Presets and effect packs: a preset never contains a pool slot number for a pack. Controls and modulation destinations
// are written as "<id>.<param id>" ("<id>_<n>.<param id>" for the n-th copy, "<id>.on" for the power switch) and the
// chain says which pack every pack type in it stands for ("effect_packs"). On loading, the names are mapped to the slot
// the pack has now. A pack that is not installed gets a free slot where it is bypassed; what the preset says about it is
// stashed and written back when the preset is saved again. Licensed under GPL-3.0-or-later.
#pragma once

#include <cmath>
#include "pack_registry.h"

#include "json/json.h"

#include <cstdlib>
#include <set>
#include <string>

namespace vial_packs {

  // `first_type`: the effect type of pool slot 0; `instances`: effect copies per type (chain tokens hold 1 + type * instances + copy).
  struct PoolLayout { int first_type; int instances; };

  namespace detail {
    // "packfx3_on", "packfx3_2_p5" -> slot 3, copy (1-based, 0 for the first), parameter "on" or index 5.
    inline bool parseGeneric(const std::string& name, int& slot, int& copy, int& param) {
      const std::string prefix = "packfx";
      if (name.compare(0, prefix.size(), prefix) != 0)
        return false;
      size_t pos = prefix.size();
      size_t end = name.find('_', pos);
      if (end == std::string::npos || end == pos)
        return false;
      slot = std::atoi(name.substr(pos, end - pos).c_str());
      pos = end + 1;
      copy = 0;
      size_t next = name.find('_', pos);
      if (next != std::string::npos && std::isdigit(static_cast<unsigned char>(name[pos]))) {
        copy = std::atoi(name.substr(pos, next - pos).c_str());
        pos = next + 1;
      }
      const std::string rest = name.substr(pos);
      if (rest == "on") {
        param = -1;
        return true;
      }
      if (rest.size() > 1 && rest[0] == 'p' && std::isdigit(static_cast<unsigned char>(rest[1]))) {
        param = std::atoi(rest.c_str() + 1);
        return true;
      }
      return false;
    }

    // "ultracomb.strength", "ultracomb_2.on" -> id, copy, parameter id.
    inline bool parsePortable(const std::string& name, std::string& id, int& copy, std::string& param) {
      size_t dot = name.find('.');
      if (dot == std::string::npos || dot == 0 || name.find("fx_") == 0)
        return false;
      id = name.substr(0, dot);
      param = name.substr(dot + 1);
      copy = 0;
      size_t under = id.rfind('_');
      if (under != std::string::npos && under + 1 < id.size() &&
          id.find_first_not_of("0123456789", under + 1) == std::string::npos) {
        copy = std::atoi(id.c_str() + under + 1);
        id = id.substr(0, under);
      }
      return !param.empty();
    }

    inline std::string genericName(int slot, int copy, const std::string& param_name) {
      return "packfx" + std::to_string(slot) + (copy > 0 ? "_" + std::to_string(copy) : "") + "_" + param_name;
    }

    inline std::string portableName(const std::string& id, int copy, const std::string& param_id) {
      return id + (copy > 0 ? "_" + std::to_string(copy) : "") + "." + param_id;
    }

    inline int paramIndex(const Pack& pack, const std::string& param_id) {
      for (size_t i = 0; i < pack.params.size(); ++i) {
        if (pack.params[i].id == param_id)
          return static_cast<int>(i);
      }
      return -1;
    }

    // Maps a generic name to its portable one; false if it cannot be (no pack in that slot).
    inline bool toPortableName(const std::string& name, std::string& out, std::set<int>* slots_used) {
      int slot, copy, param;
      if (!parseGeneric(name, slot, copy, param))
        return false;
      Registry& registry = Registry::get();
      std::string id;
      const Pack* pack = registry.slot(slot);
      if (pack)
        id = pack->id;
      else
        id = registry.missingId(slot);
      if (id.empty())
        return false;
      std::string param_id = "on";
      if (param >= 0) {
        if (!pack || param >= static_cast<int>(pack->params.size()))
          return false;
        param_id = pack->params[param].id;
      }
      out = portableName(id, copy, param_id);
      if (slots_used)
        slots_used->insert(slot);
      return true;
    }
  }

  // Before a preset is written. `settings` is the "settings" object (controls at the top level).
  inline void toPortable(nlohmann::json& settings, const PoolLayout& layout) {
    using json = nlohmann::json;
    Registry& registry = Registry::get();
    std::set<int> used;

    json controls_out = json::object();
    std::vector<std::string> generic;
    for (auto it = settings.begin(); it != settings.end(); ++it) {
      std::string portable;
      if (detail::toPortableName(it.key(), portable, &used)) {
        controls_out[portable] = it.value();
        generic.push_back(it.key());
      }
      else {
        int slot, copy, param;
        if (detail::parseGeneric(it.key(), slot, copy, param))
          generic.push_back(it.key());   // a pool slot without a pack: nothing to save
      }
    }
    for (const std::string& key : generic)
      settings.erase(key);
    for (auto it = controls_out.begin(); it != controls_out.end(); ++it)
      settings[it.key()] = it.value();

    if (settings.count("modulations") && settings["modulations"].is_array()) {
      json kept = json::array();
      for (json modulation : settings["modulations"]) {
        std::string destination = modulation.value("destination", std::string());
        int slot, copy, param;
        if (detail::parseGeneric(destination, slot, copy, param)) {
          std::string portable;
          if (!detail::toPortableName(destination, portable, &used))
            continue;
          modulation["destination"] = portable;
        }
        kept.push_back(modulation);
      }
      settings["modulations"] = kept;
    }

    // Packs a loaded preset needed but that are not installed: their entries are written back unchanged.
    for (const std::string& id : registry.missingIds()) {
      std::string controls, modulations;
      if (!registry.stashed(id, controls, modulations))
        continue;
      json c = json::parse(controls, nullptr, false), m = json::parse(modulations, nullptr, false);
      if (c.is_object()) {
        for (auto it = c.begin(); it != c.end(); ++it)
          settings[it.key()] = it.value();
      }
      if (m.is_array() && !m.empty()) {
        if (!settings.count("modulations") || !settings["modulations"].is_array())
          settings["modulations"] = json::array();
        for (const json& modulation : m)
          settings["modulations"].push_back(modulation);
      }
    }

    if (settings.count("effect_chain") && settings["effect_chain"].is_array()) {
      json packs = json::object();
      for (const json& token_json : settings["effect_chain"]) {
        int token = token_json.get<int>();
        if (token <= 0 || token >= (1 << 16))
          continue;
        const int id = (token & 0x7FFF) - 1;
        const int type = id / layout.instances;
        const int slot = type - layout.first_type;
        if (slot < 0 || slot >= kPoolSize)
          continue;
        const Pack* pack = registry.slot(slot);
        std::string pack_id = pack ? pack->id : registry.missingId(slot);
        if (!pack_id.empty())
          packs[std::to_string(type)] = pack_id;
      }
      if (!packs.empty())
        settings["effect_packs"] = packs;
    }
  }


  // The built-in Ultracomb had other ranges than the pack: brings a stored value to the pack's knob position that sounds
  // closest (delays longer than the pack's maximum are capped). Modulation amounts are not converted.
  inline void convertBuiltinUltracombValue(const std::string& name, nlohmann::json& value) {
    if (!value.is_number())
      return;
    const float v = value.get<float>();
    if (name == "strength")
      value = 0.5f * std::min(std::max(v, 0.0f), 1.0f);        // the upper half is feedback now
    else if (name == "flanging" || name == "chaos")            // was v^4 * 2.5 s, is v^2 * 50 ms
      value = std::min(std::sqrt(v * v * v * v * 2.5f / 0.05f), 1.0f);
    else if (name == "speed")                                  // was Hz, is +-sqrt(Hz / 200)
      value = std::copysign(std::sqrt(std::min(std::fabs(v), 200.0f) / 200.0f), v);
    else if (name == "phasing") {                              // same all-pass centre frequency
      const float p = std::min(std::max(v, 0.0f), 1.0f) * 100.0f;
      const float hz = p < 10.0f ? 23000.0f - 1300.0f * p : p < 30.0f ? 10000.0f - (p - 10.0f) * 250.0f
                     : p < 80.0f ? 5000.0f - (p - 30.0f) * 70.0f : 1500.0f - (p - 80.0f) * 25.0f;
      value = std::min(std::max(std::log(hz / 16000.0f) / std::log(100.0f / 16000.0f), 0.0f), 1.0f);
    }
  }

  // Presets saved before Ultracomb became a pack (it was a built-in effect, controls "ultracomb_<param>",
  // "ultracomb_<n>_<param>" for copy n, as chain type `layout.first_type`: the type the first pool slot has now). The
  // entries are renamed to the portable names of the "ultracomb" pack, which fromPortable() then maps to its slot (or to a
  // missing-pack slot that keeps them). A preset that already uses the pack as well keeps the pack's entries only.
  inline void migrateBuiltinUltracomb(nlohmann::json& settings, const PoolLayout& layout) {
    using json = nlohmann::json;
    const std::string prefix = "ultracomb_";
    auto renamed = [&](const std::string& name, std::string& out) {
      if (name.compare(0, prefix.size(), prefix) != 0)
        return false;
      std::string rest = name.substr(prefix.size());
      std::string copy;
      size_t digits = rest.find_first_not_of("0123456789");
      if (digits != std::string::npos && digits > 0 && rest[digits] == '_') {
        copy = "_" + rest.substr(0, digits);
        rest = rest.substr(digits + 1);
      }
      static const char* const kParams[] = { "on", "strength", "phasing", "flanging", "chaos", "speed", "multiplier",
                                             "low_cut", "high_cut" };
      for (const char* known : kParams) {
        if (rest == known) {
          out = "ultracomb" + copy + "." + rest;
          return true;
        }
      }
      return false;
    };

    const bool has_chain = settings.count("effect_chain") && settings["effect_chain"].is_array();
    const std::string type_key = std::to_string(layout.first_type);
    json packs = settings.count("effect_packs") && settings["effect_packs"].is_object() ? settings["effect_packs"]
                                                                                       : json::object();
    bool pack_present = false;
    for (auto it = packs.begin(); it != packs.end(); ++it)
      pack_present = pack_present || (it.value().is_string() && it.value().get<std::string>() == "ultracomb");

    bool legacy = false;
    std::vector<std::string> keys;
    for (auto it = settings.begin(); it != settings.end(); ++it) {
      std::string portable;
      if (renamed(it.key(), portable))
        keys.push_back(it.key());
    }
    if (has_chain && !packs.count(type_key)) {
      for (const json& token_json : settings["effect_chain"]) {
        const int token = token_json.is_number_integer() ? token_json.get<int>() : 0;
        if (token > 0 && token < (1 << 16) && ((token & 0x7FFF) - 1) / layout.instances == layout.first_type)
          legacy = true;
      }
    }
    if (keys.empty() && !legacy)
      return;

    for (const std::string& key : keys) {
      std::string portable;
      renamed(key, portable);
      json value = settings[key];
      settings.erase(key);
      convertBuiltinUltracombValue(portable.substr(portable.find('.') + 1), value);
      if (!pack_present)
        settings[portable] = value;
    }
    if (settings.count("modulations") && settings["modulations"].is_array()) {
      json kept = json::array();
      for (json modulation : settings["modulations"]) {
        std::string portable;
        if (modulation.count("destination") && modulation["destination"].is_string() &&
            renamed(modulation["destination"].get<std::string>(), portable)) {
          if (pack_present)
            continue;
          modulation["destination"] = portable;
        }
        kept.push_back(modulation);
      }
      settings["modulations"] = kept;
    }
    if (legacy) {
      if (pack_present) {
        json chain = json::array();   // the built-in copies are dropped: their type is a pack slot now
        for (const json& token_json : settings["effect_chain"]) {
          const int token = token_json.is_number_integer() ? token_json.get<int>() : 0;
          if (token > 0 && token < (1 << 16) && ((token & 0x7FFF) - 1) / layout.instances == layout.first_type)
            continue;
          chain.push_back(token_json);
        }
        settings["effect_chain"] = chain;
      }
      else {
        packs[type_key] = "ultracomb";
        settings["effect_packs"] = packs;
      }
    }
  }

  // After a preset is read, before it is applied.
  inline void fromPortable(nlohmann::json& settings, const PoolLayout& layout) {
    using json = nlohmann::json;
    Registry& registry = Registry::get();
    registry.clearMissing();
    migrateBuiltinUltracomb(settings, layout);

    // 1. Which slot each pack of the preset has now (a free one, marked missing, if it is not installed).
    std::map<std::string, int> slot_of;
    auto resolve = [&](const std::string& id) {
      auto found = slot_of.find(id);
      if (found != slot_of.end())
        return found->second;
      int slot = registry.slotOf(id);
      if (slot < 0)
        slot = registry.addMissing(id);
      slot_of[id] = slot;
      return slot;
    };

    // 2. Entries named by pack id.
    std::vector<std::string> portable_keys;
    for (auto it = settings.begin(); it != settings.end(); ++it) {
      std::string id, param;
      int copy;
      if (detail::parsePortable(it.key(), id, copy, param) && id != "pack")
        portable_keys.push_back(it.key());
    }
    std::map<std::string, json> stash_controls;
    for (const std::string& key : portable_keys) {
      std::string id, param_id;
      int copy;
      detail::parsePortable(key, id, copy, param_id);
      const int slot = resolve(id);
      json value = settings[key];
      settings.erase(key);
      const Pack* pack = slot >= 0 ? registry.slot(slot) : nullptr;
      if (pack) {
        int index = param_id == "on" ? -1 : detail::paramIndex(*pack, param_id);
        if (param_id != "on" && index < 0)
          continue;   // the pack has no such parameter any more
        settings[detail::genericName(slot, copy, param_id == "on" ? "on" : "p" + std::to_string(index))] = value;
      }
      else
        stash_controls[id][key] = value;
    }

    std::map<std::string, json> stash_mods;
    if (settings.count("modulations") && settings["modulations"].is_array()) {
      json kept = json::array();
      for (json modulation : settings["modulations"]) {
        std::string id, param_id;
        int copy;
        const std::string destination = modulation.value("destination", std::string());
        if (!detail::parsePortable(destination, id, copy, param_id) || id == "pack") {
          kept.push_back(modulation);
          continue;
        }
        const int slot = resolve(id);
        const Pack* pack = slot >= 0 ? registry.slot(slot) : nullptr;
        if (pack) {
          int index = param_id == "on" ? -1 : detail::paramIndex(*pack, param_id);
          if (param_id != "on" && index < 0)
            continue;
          modulation["destination"] = detail::genericName(slot, copy, param_id == "on" ? "on" : "p" + std::to_string(index));
          kept.push_back(modulation);
        }
        else
          stash_mods[id].push_back(modulation);
      }
      settings["modulations"] = kept;
    }
    for (const auto& entry : stash_controls) {
      json mods = stash_mods.count(entry.first) ? stash_mods[entry.first] : json::array();
      registry.stashMissing(entry.first, entry.second.dump(), mods.dump());
    }

    // 3. The chain: pack types of the preset become the types of the slots the packs have now.
    if (settings.count("effect_packs") && settings["effect_packs"].is_object() && settings.count("effect_chain") &&
        settings["effect_chain"].is_array()) {
      std::map<int, int> remap;   // saved type -> current type
      for (auto it = settings["effect_packs"].begin(); it != settings["effect_packs"].end(); ++it) {
        const int saved_type = std::atoi(it.key().c_str());
        const int slot = resolve(it.value().get<std::string>());
        remap[saved_type] = slot >= 0 ? layout.first_type + slot : -1;
      }
      json chain = json::array();
      for (const json& token_json : settings["effect_chain"]) {
        int token = token_json.get<int>();
        if (token > 0 && token < (1 << 16)) {
          const int id = (token & 0x7FFF) - 1;
          const int type = id / layout.instances;
          auto found = remap.find(type);
          if (found != remap.end()) {
            if (found->second < 0)
              continue;   // no free slot for a missing pack: the effect is left out
            token = (token & ~0x7FFF) | (1 + found->second * layout.instances + id % layout.instances);
          }
        }
        chain.push_back(token);
      }
      settings["effect_chain"] = chain;
    }
    settings.erase("effect_packs");
  }
}

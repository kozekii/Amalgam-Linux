#pragma once
#include "SkinData.h"
#include "Wearables.h"
#include <vector>

namespace LocalInventory
{
	// A local item is a named copy of one preset, never a Steam inventory ID.
	struct Item
	{
		bool wearable;
		std::string key, record, label;
	};

	inline std::vector<Item> Read(std::string_view text)
	{
		std::vector<Item> result;
		while (!text.empty())
		{
			auto line = text.substr(0, text.find(';'));
			text.remove_prefix(line.size() + (line.size() < text.size()));
			if (line.size() > 192 || line.size() < 5 || (line.front() != 'W' && line.front() != 'H'))
				continue;
			const bool hat = line.front() == 'H';
			line.remove_prefix(1);
			const auto split = line.find('|');
			if (split == line.npos || split == 0 || split > 64)
				continue;
			const std::string label(line.substr(0, split));
			const std::string record(line.substr(split + 1));
			if (record.empty() || record.find_first_not_of("0123456789:-") != record.npos)
				continue;
			auto end = record.find(':');
			if (end == record.npos || end == 0)
				continue;
			if (hat)
			{
				if (Wearables::Parse(record).empty())
					continue;
				end = record.find(':', end + 1);
			}
			else
			{
				int id = 0;
				const auto parsed = std::from_chars(record.data(), record.data() + end, id);
				if (parsed.ec != std::errc{} || parsed.ptr != record.data() + end || !SkinData::WeaponInfo(id))
					continue;
			}
			result.push_back({hat, record.substr(0, end + 1), record, label});
		}
		return result;
	}

	inline std::string Serialize(const std::vector<Item>& items)
	{
		std::string result;
		for (const auto& item : items)
			result += (item.wearable ? "H" : "W") + item.label + "|" + item.record + ";";
		return result;
	}

	inline bool Save(std::string& store, bool hat, const std::string& key, std::string_view config, std::string label)
	{
		for (auto& c : label)
			if (c == ';' || c == '|' || c == '#' || c == '\n' || c == '\r')
				c = ' ';
		if (label.empty() || label.size() > 64)
			return false;
		while (!config.empty())
		{
			const auto record = config.substr(0, config.find(';'));
			config.remove_prefix(record.size() + (record.size() < config.size()));
			if (!record.starts_with(key))
				continue;
			const std::string entry = (hat ? "H" : "W") + label + "|" + std::string(record) + ";";
			if (Read(entry).size() != 1 || store.find(entry) != store.npos)
				return false;
			store += entry;
			return true;
		}
		return false;
	}

	inline std::string Equip(std::string_view config, const Item& item)
	{
		std::string result;
		while (!config.empty())
		{
			const auto record = config.substr(0, config.find(';'));
			config.remove_prefix(record.size() + (record.size() < config.size()));
			if (!record.empty() && !record.starts_with(item.key))
				result += std::string(record) + ';';
		}
		return result + item.record + ';';
	}
}

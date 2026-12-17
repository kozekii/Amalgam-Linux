#pragma once
#include "WearableData.h"
#include <charconv>
#include <map>
#include <string_view>
#include <string>
#include <unordered_map>

namespace Wearables
{
	struct Choice
	{
		int paint = 0, effect = 0, style = -1;
		bool operator==(const Choice&) const = default;
	};
	using Key = std::pair<int, int>; // class, item definition
	using Presets = std::map<Key, Choice>;

	inline const WearableData::Item* Find(Key key)
	{
		if (key.first < 1 || key.first > 9)
			return nullptr;
		static const auto items = [] {
			std::unordered_map<int, const WearableData::Item*> lookup;
			for (const auto& item : WearableData::kItems)
				lookup.emplace(item.id, &item);
			return lookup;
		}();
		auto it = items.find(key.second);
		return it != items.end() && (it->second->classes & (1 << key.first)) ? it->second : nullptr;
	}

	inline bool Valid(Key key, Choice value)
	{
		const auto* item = Find(key);
		if (!item || value == Choice{})
			return false;
		bool paint = !value.paint, effect = !value.effect, style = value.style == -1;
		if (!paint && item->paintable)
			for (auto& entry : WearableData::kPaints)
				paint |= entry.id == value.paint;
		if (!effect)
			for (auto& entry : WearableData::kEffects)
				effect |= entry.id == value.effect;
		if (!style)
			for (auto& entry : WearableData::kStyles)
				style |= entry.item == key.second && entry.id == value.style;
		return paint && effect && style;
	}

	inline Presets Parse(std::string_view text)
	{
		Presets result;
		while (!text.empty())
		{
			auto record = text.substr(0, text.find(';'));
			text.remove_prefix(record.size() + (record.size() < text.size()));
			int fields[5]{};
			bool ok = true;
			for (int i = 0; i < 5; ++i)
			{
				auto part = record.substr(0, record.find(':'));
				const auto end = part.data() + part.size();
				auto parsed = std::from_chars(part.data(), end, fields[i]);
				if (parsed.ec != std::errc{} || parsed.ptr != end || (part.size() == record.size()) != (i == 4))
				{
					ok = false;
					break;
				}
				if (i < 4)
					record.remove_prefix(part.size() + 1);
			}
			Key key{ fields[0], fields[1] };
			Choice value{ fields[2], fields[3], fields[4] };
			if (ok && Valid(key, value))
				result[key] = value;
		}
		return result;
	}

	inline std::string Serialize(const Presets& presets)
	{
		std::string text;
		for (const auto& [key, value] : presets)
			text += std::to_string(key.first) + ':' + std::to_string(key.second) + ':'
				+ std::to_string(value.paint) + ':' + std::to_string(value.effect) + ':' + std::to_string(value.style) + ';';
		return text;
	}
}

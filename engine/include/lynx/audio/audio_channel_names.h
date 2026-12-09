#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace lynx::audio {
    using AudioChannelSlot = uint32_t;

    inline constexpr AudioChannelSlot customAudioChannelCount = 10;
    inline constexpr AudioChannelSlot masterAudioChannel = customAudioChannelCount;
    inline constexpr std::string_view masterAudioChannelName = "Master";

    using AudioChannelNames = std::array<std::string, customAudioChannelCount>;

    inline std::optional<AudioChannelSlot> ResolveAudioChannelName(std::string_view name, const AudioChannelNames& names) {
        if(name == masterAudioChannelName) return masterAudioChannel;
        if(name.empty()) return std::nullopt;

        for(AudioChannelSlot slot = 0; slot < names.size(); slot++) {
            if(names[slot] == name) return slot;
        }

        return std::nullopt;
    }

    inline bool IsAudioChannelConfigured(AudioChannelSlot slot, const AudioChannelNames& names) {
        return slot == masterAudioChannel || (slot < names.size() && !names[slot].empty());
    }
}
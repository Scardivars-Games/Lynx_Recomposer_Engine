#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include <lynx/headers/enumerations.h>

namespace lynx::ecs {
    using CustomTagNames = std::array<std::string, 16>;

    inline std::optional<enumerations::LYNX_TAG_SYSTEM> ResolveTagName(
        std::string_view name, const CustomTagNames& customNames
    ) {
        using Tag = enumerations::LYNX_TAG_SYSTEM;

        struct NameTag {
            std::string_view name;
            Tag tag;
        };

        static constexpr NameTag builtInTags[] = {
            {"None", Tag::None},
            {"Ground", Tag::Ground},
            {"Wall", Tag::Wall},
            {"Ceiling", Tag::Ceiling},
            {"PlatformOneWay", Tag::PlatformOneWay},
            {"PlatformMoving", Tag::PlatformMoving},
            {"Water", Tag::Water},
            {"Hazard", Tag::Hazard},
            {"Bouncy", Tag::Bouncy}
        };

        for(const auto& entry: builtInTags) {
            if(entry.name == name) {
                return entry.tag;
            }
        }

        if (!name.empty()) {
            for (std::size_t slot = 0; slot < customNames.size(); ++slot) {
                if (customNames[slot] == name) {
                    const auto firstBit = static_cast<std::uint32_t>(Tag::UserBit0);
                    return static_cast<Tag>(firstBit << slot);
                }
            }
        }

        return std::nullopt;
    }
}

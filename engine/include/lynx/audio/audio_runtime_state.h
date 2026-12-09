#pragma once

#include <array>
#include <vector>

#include <lynx/audio/audio_channel_names.h>
#include <lynx/core/runtime_configuration.h>
#include <lynx/ecs/types.h>

namespace lynx::audio {
    struct AudioRuntimeState {
        lynx::ecs::Entity listener = lynx::ecs::NULL_ENTITY;
        lynx::ecs::UUID listenerUUID = 0;

        float masterVolume = 1.0f;
        std::array<float, customAudioChannelCount> channelVolumes { 1.0f, 1.0f, 1.0f, 
            1.0f, 1.0f,1.0f, 1.0f, 1.0f, 1.0f, 1.0f};

        std::vector<lynx::resources::AssetID> pendingReleases;
    };
}
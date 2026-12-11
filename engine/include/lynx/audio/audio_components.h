#pragma once

#include <lynx/audio/audio_channel_names.h>
#include <lynx/core/runtime_configuration.h>
#include <lynx/ecs/types.h>
#include <lynx/ecs/components_registry.h>
#include <vector>

namespace lynx::ecs::components {
    
    LYNX_COMPONENT
    struct AudioEmitterComponent {
        LYNX_PROPERTY uint32_t assetID = lynx::resources::InvalidAssetID;
        LYNX_PROPERTY uint32_t channel = lynx::audio::masterAudioChannel;
        LYNX_PROPERTY float volume = 1.0f;
        LYNX_PROPERTY bool preloadClip = false;
        LYNX_PROPERTY bool playOnAwake = false;
        bool playOnAwakePending = false;

        //Variables para permitir streaming
        LYNX_PROPERTY bool streamClip = false;
        LYNX_PROPERTY bool loop = false;

        //Efectos
        LYNX_PROPERTY float pitchSemitones = 0.0f;
        LYNX_PROPERTY float playbackRate = 1.0f;
    };

    LYNX_COMPONENT
    struct AudioListenerComponent {
        LYNX_PROPERTY bool enabled = true;
    };

    enum class AudioOrderType: uint8_t {
        Play,
        Stop,
        SetClip
    };

    struct AudioOrder {
        AudioOrderType type;
        lynx::resources::AssetID assetID = lynx::resources::InvalidAssetID;
        bool retainPreviousClipCached = false;
    };

    struct AudioPendingOrders {
        std::vector<AudioOrder> orders;
    };
}
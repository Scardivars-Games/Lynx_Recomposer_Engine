#pragma once

#include <array>
#include <cstddef>
#include <lynx/audio/audio_components.h>
#include <lynx/ecs/system.h>

namespace lynx::audio {
    class IAudioNative;
    struct AudioRuntimeState;
}

namespace lynx::resources {
    class AssetsManager;

    namespace audio {
        class AudioManager;
    }
}

namespace lynx::ecs {
    template<typename T>
    class ComponentArray;
}

namespace lynx::ecs::systems {
    class AudioSystem final: public ISystem {
        public:
            static constexpr std::size_t voiceCount = 12;

            void Init(const EngineContext* context) override;
            void Update() override;
            void Shutdown();

        private:
            struct Voice {
                Entity emitter = NULL_ENTITY;
                UUID emitterUUID = 0;
                lynx::resources::AssetID assetID = lynx::resources::InvalidAssetID;
                bool streaming = false;
            };

            bool HasListener() const;
            float GainFor(const components::AudioEmitterComponent& emitter) const;
            void ConsumeOrders(Entity entity, components::AudioEmitterComponent& emitter);
            void StartEmitter(Entity entity, const components::AudioEmitterComponent& emitter);
            void StopEmitter(Entity entity);
            void StopVoice(std::size_t index);
            void RefreshVoices();
            void CollectUnusedClips();
            void ResolveListener();
            void ApplyVoiceEffects(std::size_t index, const components::AudioEmitterComponent& emitter);

            const lynx::resources::AssetsManager* p_assetManager = nullptr;
            lynx::resources::audio::AudioManager* p_audioManager = nullptr;
            lynx::audio::IAudioNative* p_audioNative = nullptr;
            lynx::audio::AudioRuntimeState* p_audioState = nullptr;
            const lynx::audio::AudioChannelNames* p_channelNames = nullptr;

            ComponentArray<components::AudioEmitterComponent>* p_emitterArray = nullptr;
            ComponentArray<components::AudioListenerComponent>* p_listenerArray = nullptr;
            ComponentArray<components::AudioPendingOrders>* p_orderArray = nullptr;
            ComponentArray<components::EntityMetadataComponent>* p_metadataArray = nullptr;
            
            std::array<Voice, voiceCount> voices{};
            std::size_t nextVoice = 0;
    };
}
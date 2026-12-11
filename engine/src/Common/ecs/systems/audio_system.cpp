#include <cstddef>
#include <lynx/audio/audio_system.h>
#include <unordered_set>
#include <vector>
#include <lynx/core/engine_context.h>
#include <lynx/ecs/system_registry.h>
#include <lynx/resources/assets_manager.h>
#include <lynx/ecs/ecs.h>
#include "lynx/audio/audio_channel_names.h"
#include "lynx/audio/audio_components.h"
#include "lynx/core/runtime_configuration.h"
#include "lynx/ecs/types.h"
#include "lynx/resources/assets_elements.h"

REGISTER_NATIVE_SYSTEM(lynx::ecs::systems::AudioSystem, lynx::ecs::SystemPhase::VariableUpdate, 20);
REQUIRED_COMPONENTS_FOR_SYSTEM(lynx::ecs::systems::AudioSystem, lynx::ecs::components::AudioEmitterComponent);

namespace lynx::ecs::systems {
    using namespace components;
    using lynx::audio::IsAudioChannelConfigured;
    using lynx::audio::masterAudioChannel;
    using lynx::resources::InvalidAssetID;
    using namespace lynx::ecs::components;

    void AudioSystem::Init(const EngineContext* context) {
        p_coordinator = context->p_coordinator.get();
        p_coordinator->registerComponent<AudioListenerComponent>();
        p_coordinator->registerComponent<AudioPendingOrders>();
        p_coordinator->registerComponent<EntityMetadataComponent>();

        p_emitterArray = p_coordinator->getComponentArray<AudioEmitterComponent>();
        p_listenerArray = p_coordinator->getComponentArray<AudioListenerComponent>();
        p_orderArray = p_coordinator->getComponentArray<AudioPendingOrders>();
        p_metadataArray = p_coordinator->getComponentArray<EntityMetadataComponent>();

        p_assetManager = context->p_assetsManager.get();
        p_audioManager = context->p_audioManager.get();
        p_audioNative = context->p_audioNative.get();
        p_audioState = context->p_audioState.get();
        p_channelNames = &context->runtimeConfiguration->audio.channelNames;
    }

    void AudioSystem::Update() {
        if(!p_audioState) return;
        
        ResolveListener();
        RefreshVoices();

        const bool listenerReady = p_audioNative && HasListener();
        for(Entity entity: entities) {
            auto* emitter = p_emitterArray->getData(entity);
            if(!emitter) continue;

            ConsumeOrders(entity, *emitter);
            if(!listenerReady || !emitter->playOnAwakePending) continue;

            const auto* metadata = p_metadataArray->getData(entity);
            if(!metadata || !metadata->activeStatus) continue;

            emitter->playOnAwakePending = false;
            StartEmitter(entity, *emitter);
        }

        if(p_audioNative) {
            p_audioNative->UpdateStreams();
        }

        for(const auto assetID: p_audioState->pendingReleases) {
            p_audioManager->ReleaseRetainedClip(assetID);
        }
        p_audioState->pendingReleases.clear();

        CollectUnusedClips();
    }

    void AudioSystem::Shutdown() {
        for(std::size_t i = 0; i < voices.size(); i++){
            StopVoice(i);
        }

        p_assetManager = nullptr;
        p_audioManager = nullptr;
        p_audioNative = nullptr;
        p_audioState = nullptr;
        p_channelNames = nullptr;
        p_coordinator = nullptr;
        nextVoice = 0;
    }

    void AudioSystem::ConsumeOrders(Entity entity, AudioEmitterComponent& emitter) {
        auto* pending = p_orderArray->getData(entity);

        if(!pending || pending->orders.empty()) return;

        std::vector<AudioOrder> orders;
        orders.swap(pending->orders);

        for(const auto& order: orders) {
            switch (order.type) {
                case AudioOrderType::Play:
                    emitter.playOnAwakePending = false;
                    StartEmitter(entity, emitter);
                    break;
                case AudioOrderType::Stop:
                    emitter.playOnAwakePending = false;
                    StopEmitter(entity);
                    break;
                case AudioOrderType::SetClip:
                    if(emitter.assetID == order.assetID) break;

                    if(order.assetID != InvalidAssetID) {
                        (void)p_assetManager->getAssetElement<resources::AudioAsset>(order.assetID);
                    }

                    if(order.retainPreviousClipCached) {
                        p_audioManager->RetainClip(emitter.assetID);
                    }
                    StopEmitter(entity);
                    emitter.assetID = order.assetID;
                    break;
            }
        }
    }

    void AudioSystem::StartEmitter(Entity entity, const AudioEmitterComponent& emitter) {
        if(!p_audioNative || !HasListener() ||
        !IsAudioChannelConfigured(emitter.channel, *p_channelNames)) {
            return;
        }

        const auto* metadata = p_metadataArray->getData(entity);
        if(!metadata || !metadata->activeStatus) return;

        std::filesystem::path path;
        lynx::audio::AudioNativeClipPtr clip;

        if(emitter.streamClip) {
            path = p_audioManager->GetStreamPath(emitter.assetID);
            if(path.empty()) return;
            StopEmitter(entity);
        } else {
            clip = p_audioManager->getAudioHandler(emitter.assetID).lock();
            if(!clip) return;
        }

        std::size_t index = voices.size();
        for(std::size_t offset = 0; offset < voices.size(); ++offset) {
            const auto candidate = (nextVoice + offset) % voices.size();
            if(voices[candidate].emitter == NULL_ENTITY) {
                index = candidate;
                break;
            }
            if(index == voices.size() && !voices[candidate].streaming) {
                index = candidate;
            }
        }
        if(index == voices.size()) return;

        StopVoice(index);
        ApplyVoiceEffects(index, emitter);

        const float gain = GainFor(emitter);
        const bool started = emitter.streamClip
            ? p_audioNative->StartStream(index, std::move(path), emitter.loop, gain)
            : p_audioNative->StartVoice(index, clip, gain);

        if(!started) return;

        voices[index] = {entity, metadata->uuid, emitter.assetID, emitter.streamClip};
        nextVoice = (index + 1) % voices.size();
    }

    void AudioSystem::StopEmitter(Entity entity) {
        for(std::size_t i = 0; i < voices.size(); i++) {
            if(voices[i].emitter == entity) StopVoice(i);
        }
    }

    void AudioSystem::StopVoice(std::size_t index) {
        if(p_audioNative && voices[index].emitter != NULL_ENTITY) {
            p_audioNative->StopVoice(index);
        }

        voices[index] = {};
    }

    bool AudioSystem::HasListener() const {
        if(p_audioState->listener == NULL_ENTITY) return false;

        const auto* metadata = p_metadataArray->getData(p_audioState->listener);
        const auto* listener = p_listenerArray->getData(p_audioState->listener);

        return metadata && metadata->uuid == p_audioState->listenerUUID && metadata->activeStatus && listener && listener->enabled;
    }

    float AudioSystem::GainFor(const AudioEmitterComponent& emitter) const {
        const float volume = emitter.volume;
        const float emitterGain = (volume >= 0.0f && volume <= 1.0f) ? volume : 0.0f;
        const float channelGain = emitter.channel == masterAudioChannel ? 1.0f : p_audioState->channelVolumes[emitter.channel];

        return emitterGain * channelGain * p_audioState->masterVolume;
    }

    void AudioSystem::RefreshVoices() {
        if(!p_audioNative) return;

        const bool listening = HasListener();

        for(std::size_t i = 0; i < voices.size(); i++) {
            const auto& voice = voices[i];
            if(voice.emitter == NULL_ENTITY) continue;

            const auto* emitter = p_emitterArray->getData(voice.emitter);
            const auto* metadata = p_metadataArray->getData(voice.emitter);

            if(!listening || !emitter || !metadata || !metadata->activeStatus || 
                metadata->uuid != voice.emitterUUID || emitter->assetID != voice.assetID || 
                !IsAudioChannelConfigured(emitter->channel, *p_channelNames) ||
                !p_audioNative->IsVoicePlaying(i)) {
                    StopVoice(i);
                    continue;
            }

            p_audioNative->SetVoiceGain(i, GainFor(*emitter));
            ApplyVoiceEffects(i, *emitter);
        }
    }

    void AudioSystem::ApplyVoiceEffects(std::size_t index, const AudioEmitterComponent& emitter) {
        const float pitch = emitter.pitchSemitones;
        const float rate = emitter.playbackRate;

        p_audioNative->SetVoiceEffects(index, pitch >= -24.0f && pitch <= 24.0f ? pitch : 0.0f, rate >= 0.5f && rate < 2.0f ? rate : 1.0f);
    }

    void AudioSystem::CollectUnusedClips() {
        std::unordered_set<lynx::resources::AssetID> used;

        for(Entity entity: entities) {
            const auto* emitter = p_emitterArray->getData(entity);
            if(emitter && emitter->assetID != InvalidAssetID){
                used.insert(emitter->assetID);
            }
        }

        for(const auto& voice: voices) {
            if(voice.emitter != NULL_ENTITY)
                used.insert(voice.assetID);
        }

        p_audioManager->CollectUnusedClips(used);
    }

    void AudioSystem::ResolveListener() {
        auto& state = *p_audioState;
        const bool keepCurrent = HasListener();

        if(!keepCurrent) {
            state.listener = NULL_ENTITY;
            state.listenerUUID = 0;
        }

        auto* listeners = p_listenerArray->getRawData();
        const auto count = p_listenerArray->getActiveCount();

        for(std::size_t i = 0; i < count; i++) {
            auto& listener = listeners[i];
            if(!listener.enabled) continue;

            const Entity entity = p_listenerArray->getEntityAt(i);
            if(entity == state.listener) continue;

            if(state.listener != NULL_ENTITY) {
                listener.enabled = false;
                continue;
            }

            const auto* metadata = p_metadataArray->getData(entity);
            if(!metadata || !metadata->activeStatus) continue;

            state.listener = entity;
            state.listenerUUID = metadata->uuid;
        }
    }
}

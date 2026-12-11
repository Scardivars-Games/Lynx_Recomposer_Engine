#include <lynx_public/API/audio_api.h>
#include <lynx/audio/audio_system.h>
#include <lynx/audio/audio_components.h>
#include <lynx/core/engine_context.h>
#include <lynx/core/thread_context.h>
#include <lynx/ecs/ecs.h>
#include <lynx/headers/lynx_logs.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>
#include "lynx/ecs/types.h"

namespace lynx::engine::api {
    using lynx::audio::AudioChannelSlot;
    using namespace lynx::ecs::components;

    namespace {
        template<typename Action>
        void Publish(EngineContext* context, Action action) {
            using namespace lynx::core::threading;

            if(!context) return;

            if(t_IsMainThread) {
                action(*context);
                return;
            }

            if(t_ThreadIndex == UNREGISTERED_THREAD) {
                LYNX_ERROR_P("AUDIO_API", "Orden de audio desde un hilo no registrado.");
                return;
            }

            context->p_commandDispatcher->getBuffer(t_ThreadIndex).push([context, action = std::move(action)] {
                action(*context); 
            });
        }

        void PublishOrder(EngineContext* context, Entity entity, AudioOrder order) {
            if(entity == NULL_ENTITY) return;

            Publish(context, [entity, order](EngineContext& ctx) {
                auto& coordinator = *ctx.p_coordinator;
                if(!coordinator.hasComponent<AudioEmitterComponent>(entity)) return;

                if(auto* pending = coordinator.getComponent<AudioPendingOrders>(entity)) {
                    pending->orders.push_back(order);
                } else {
                    coordinator.setComponent(entity, AudioPendingOrders{{order}});
                }
            });
        }
    }

    void AudioAPI::Init(EngineContext* context) {
        audioContext = context;
    }

    void AudioAPI::Shutdown() {
        audioContext = nullptr;
    }

    bool AudioAPI::IsReady(){
        return audioContext != nullptr;
    }

    void AudioAPI::Play(Entity emitter) {
        PublishOrder(audioContext, emitter, {AudioOrderType::Play});
    }

    void AudioAPI::Stop(Entity emitter) {
        PublishOrder(audioContext, emitter, {AudioOrderType::Stop});
    }

    void AudioAPI::SetClip(Entity emitter, uint32_t assetID, bool retainPreviousClipCached) {
        PublishOrder(audioContext, emitter, {AudioOrderType::SetClip, assetID, retainPreviousClipCached});
    }

    void AudioAPI::ReleaseRetainedClip(uint32_t assetID) {
        Publish(audioContext, [assetID](EngineContext& ctx) {
            ctx.p_audioState->pendingReleases.push_back(assetID);
        });
    }

    void AudioAPI::SetListener(Entity entity) {
        Publish(audioContext, [entity](EngineContext& ctx) {
            auto& state = *ctx.p_audioState;

            if(entity == NULL_ENTITY) {
                state.listener = NULL_ENTITY;
                state.listenerUUID = 0;
                return;
            }

            auto& coordinator = *ctx.p_coordinator;
            const auto* metadata =
                coordinator.getComponent<EntityMetadataComponent>(entity);
            auto* listener = coordinator.getComponent<AudioListenerComponent>(entity);

            if(!metadata || !metadata->activeStatus || !listener) return;

            listener->enabled = true;
            state.listener = entity;
            state.listenerUUID = metadata->uuid;
        });
    }

    void AudioAPI::SetEmitterVolume(Entity emitter, float volume) {
        if(emitter == NULL_ENTITY || !(volume >= 0.0f && volume <= 1.0f)) return;

        Publish(audioContext, [emitter, volume](EngineContext& ctx) {
            if(auto* component = ctx.p_coordinator->getComponent<AudioEmitterComponent>(emitter)) {
                component->volume = volume;
            }
        });
    }

    std::optional<AudioChannelSlot> AudioAPI::FindChannel(std::string_view name) {
        if(!IsReady()) return std::nullopt;

        return lynx::audio::ResolveAudioChannelName(name, audioContext->runtimeConfiguration->audio.channelNames);
    }

    void AudioAPI::SetEmitterChannel(Entity emitter, std::string_view name) {
        if(emitter == NULL_ENTITY) return;

        const auto slot = FindChannel(name);
        if(!slot) return;

        Publish(audioContext, [emitter, slot = *slot](EngineContext& ctx) {
            if(auto* component = ctx.p_coordinator->getComponent<AudioEmitterComponent>(emitter)) {
                component->channel = slot;
            }
        });
    }

    void AudioAPI::SetChannelVolume(std::string_view name, float volume) {
        if(!(volume >= 0.0f && volume <= 1.0f)) return;

        const auto slot = FindChannel(name);
        if(!slot) return;

        Publish(audioContext, [slot = *slot, volume](EngineContext& ctx) {
            auto& state = *ctx.p_audioState;
            if(slot == lynx::audio::masterAudioChannel) {
                state.masterVolume = volume;
            }else {
                state.channelVolumes[slot] = volume;
            }
        });
    }

    void AudioAPI::SetMasterVolume(float volume) {
        if(!(volume >= 0.0f && volume <= 1.0f)) return;
        
        auto& state = audioContext->p_audioState;
        state->masterVolume = volume;
    }

    void AudioAPI::SetEmitterPitch(Entity entity, float semitones) {
        if(entity == NULL_ENTITY || !(semitones >= -24.0f && semitones <= 24.0f)) {
            return;
        }

        Publish(audioContext, [entity, semitones](EngineContext& ctx) {
            if(auto* emitter = ctx.p_coordinator->getComponent<AudioEmitterComponent>(entity)) {
                emitter->pitchSemitones = semitones;
            }
        });
    }

    void AudioAPI::SetEmitterPlaybackRate(Entity entity, float rate) {
        if(entity == NULL_ENTITY || !(rate >= 0.5f && rate <= 2.0f)) return;

        Publish(audioContext, [entity, rate](EngineContext& ctx) {
            if(auto* emitter = ctx.p_coordinator->getComponent<AudioEmitterComponent>(entity)) {
                emitter->playbackRate = rate;
            }
        });
    }
}
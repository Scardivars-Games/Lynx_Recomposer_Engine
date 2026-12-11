#pragma once
#include <cstdint>
#include <lynx/audio/audio_channel_names.h>
#include <lynx/ecs/types.h>
#include <optional>
#include <string>
#include <string_view>

namespace lynx {
    class AppRuntime;
    struct EngineContext;
}


using namespace lynx::ecs;

namespace lynx::engine::api {
    class AudioAPI {
        public:
            static void Play(Entity emitter);
            static void Stop(Entity emitter);

            static void SetClip(Entity emitter, uint32_t assetID, bool retainPreviousClipCached = false);
            static void ReleaseRetainedClip(uint32_t assetID);

            static void SetListener(Entity listener);
            static void SetEmitterVolume(Entity emitter, float volume);
            static void SetEmitterPitch(Entity emitter, float semitones);
            static void SetEmitterPlaybackRate(Entity emitter, float rate);

            static std::optional<lynx::audio::AudioChannelSlot> FindChannel(std::string_view name);
            static void SetEmitterChannel(Entity emitter, std::string_view name);
            static void SetChannelVolume(std::string_view name, float volume);
            static void SetMasterVolume(float volume);

        private:
            friend class lynx::AppRuntime;

            static void Init(EngineContext* context);
            static void Shutdown();
            static bool IsReady();

            inline static lynx::EngineContext* audioContext = nullptr;   
        };
}
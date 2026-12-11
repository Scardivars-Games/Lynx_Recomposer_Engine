#pragma once

#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <filesystem>

#include <lynx/audio/audio_native.h>
#include <lynx/core/runtime_configuration.h>

namespace lynx {
    struct EngineContext;
}

namespace lynx::resources {
    class AssetsManager;
}

namespace lynx::resources::audio {
    class AudioManager {
        public:
            explicit AudioManager(EngineContext* context);

            std::weak_ptr<const lynx::audio::AudioNativeClip> getAudioHandler(AssetID id);
            void RetainClip(AssetID id);
            void ReleaseRetainedClip(AssetID id);
            void CollectUnusedClips(const std::unordered_set<AssetID>& used);
            std::filesystem::path GetStreamPath(AssetID id) const;
        private:
            struct Clip {
                lynx::audio::AudioNativeClipPtr buffer;
                bool retained = false;
            };

            const AssetsManager* assetsManager;
            lynx::audio::IAudioNative* native;
            std::unordered_map<AssetID, Clip> m_audioBufferData;
    };
}
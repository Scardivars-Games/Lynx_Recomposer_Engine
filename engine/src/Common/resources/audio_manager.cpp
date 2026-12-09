#include <lynx/resources/audio_manager.h>
#include <memory>
#include <unordered_set>
#include <utility>
#include <lynx/audio/audio.h>
#include <lynx/core/engine_context.h>
#include <lynx/resources/assets_manager.h>

namespace lynx::resources::audio {
    AudioManager::AudioManager(EngineContext* context) : assetsManager(context->p_assetsManager.get()), 
        native(context->p_audioNative.get()) {}

    std::weak_ptr<const lynx::audio::AudioNativeClip> AudioManager::getAudioHandler(AssetID id) {
        if(!native || id == InvalidAssetID) return {};

        if(const auto it = m_audioBufferData.find(id); it != m_audioBufferData.end()) {
            return it->second.buffer;
        }

        const auto& asset = assetsManager->getAssetElement<AudioAsset>(id);
        const lynx::audio::LynxAudio audio(asset);

        if(audio.samples.empty()) return {};

        auto buffer = native->CreateClip(audio);
        if (!buffer) return {};

        const auto it = m_audioBufferData.emplace(id, Clip{std::move(buffer)}).first;
        return it->second.buffer;
    }

    void AudioManager::RetainClip(AssetID id) {
        if(const auto it = m_audioBufferData.find(id); it != m_audioBufferData.end()) {
            it->second.retained = true;
        }
    }

    void AudioManager::ReleaseRetainedClip(AssetID id) {
        if(const auto it = m_audioBufferData.find(id); it != m_audioBufferData.end()) {
            it->second.retained = false;
        }
    }

    void AudioManager::CollectUnusedClips(const std::unordered_set<AssetID>& used) {
        std::erase_if(m_audioBufferData, [&](const auto& entry) {
            return !entry.second.retained && !used.contains(entry.first);
        });
    }
}
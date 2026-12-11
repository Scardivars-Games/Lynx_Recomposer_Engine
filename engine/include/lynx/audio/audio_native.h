#pragma once

#include <cstddef>
#include <memory>
#include <filesystem>

namespace lynx::job_system {
    class JobSystem;
}

namespace lynx::audio {
    struct LynxAudio;
    
    class AudioNativeClip {
        public:
            virtual ~AudioNativeClip() = default;
    };

    using AudioNativeClipPtr = std::shared_ptr<const AudioNativeClip>;

    class IAudioNative {
        public:
            virtual ~IAudioNative() = default;
            
            virtual AudioNativeClipPtr CreateClip(const LynxAudio& audio) = 0;
            virtual bool StartVoice(std::size_t index, const AudioNativeClipPtr& clip, float gain) = 0;
            virtual void StopVoice(std::size_t index) = 0;
            virtual void SetVoiceGain(std::size_t index, float gain) = 0;
            virtual bool IsVoicePlaying(std::size_t index) const = 0;
            virtual bool StartStream(std::size_t index, std::filesystem::path path, bool loop, float gain) = 0;
            virtual void UpdateStreams() = 0;
            virtual void SetVoiceEffects(std::size_t index, float semitones, float rate) = 0;
            virtual bool PrepareStream(const std::filesystem::path& path, bool loop) = 0;
    };

    std::unique_ptr<IAudioNative> CreateAudioNative(std::size_t voiceCount, lynx::job_system::JobSystem& jobs);
}
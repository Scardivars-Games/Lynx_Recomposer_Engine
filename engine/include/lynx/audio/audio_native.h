#pragma once

#include <cstddef>
#include <memory>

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
    };

    std::unique_ptr<IAudioNative> CreateAudioNative(std::size_t voiceCount);
}
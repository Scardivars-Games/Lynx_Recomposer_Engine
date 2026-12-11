#include <lynx/audio/audio_native.h>
#include <memory>

namespace lynx::audio {
    std::unique_ptr<IAudioNative> CreateAudioNative(std::size_t voiceCount, lynx::job_system::JobSystem& jobs) {
        return nullptr;
    }
}
#include <AVFAudio/AVFAudio.h>
#import <AVFoundation/AVFoundation.h>

#include <atomic>
#include <limits>
#include <vector>

#include <lynx/audio/audio.h>
#include <lynx/audio/audio_native.h>
#include <lynx/headers/lynx_logs.h>

namespace lynx::audio {
    namespace {
        constexpr uint32_t sampleRate = 48000;

        struct AppleClip final: AudioNativeClip {
            explicit AppleClip(AVAudioPCMBuffer* pcm) : buffer(pcm) {}
            AVAudioPCMBuffer* buffer;
        };
    
        struct AppleVoice {
            AVAudioPlayerNode* node = nil;
            AudioNativeClipPtr clip;
            std::shared_ptr<std::atomic_bool> finished;
        };
    
        class AppleAudioNative final: public IAudioNative {
            public:
                explicit AppleAudioNative(std::size_t voiceCount) : engine([[AVAudioEngine alloc] init]), format([[AVAudioFormat alloc] initStandardFormatWithSampleRate:sampleRate channels:2]), voices(voiceCount) {
                    for(auto& voice: voices) {
                        voice.node = [[AVAudioPlayerNode alloc] init];
                        [engine attachNode: voice.node];
                       
                        if(@available(macOS 27.0, iOS 27.0, tvOS 27.0, *)) {
                            NSError* error = nil;
                            if(![engine connect:voice.node to:engine.mainMixerNode format:format error:&error]){
                                const char* message = error.localizedDescription.UTF8String;
                                LYNX_EXECUTE_ERROR_P("AUDIO_NATIVE", "No se pudo crear una voice: %s", message ? message : "error desconocido");
                            }
                            continue;
                        } else{
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
                            [engine connect:voice.node to:engine.mainMixerNode format:format];
#pragma clang diagnostic pop
                        }
                    }
                }
                
                ~AppleAudioNative() override {
                    for(std::size_t i = 0; i < voices.size(); i++) {
                        StopVoice(i);
                    }
                    
                    [engine stop];
                }
                
                AudioNativeClipPtr CreateClip(const LynxAudio& audio) override {
                    if(audio.sampleRate != sampleRate || (audio.channels != 1 && audio.channels != 2) || audio.frameCount == 0 || audio.frameCount > std::numeric_limits<AVAudioFrameCount>::max() || audio.samples.size() != audio.frameCount * audio.channels) {
                        return {};
                    }
                    
                    const auto frames = static_cast<AVAudioFrameCount>(audio.frameCount);
                    AVAudioPCMBuffer* buffer = [[AVAudioPCMBuffer alloc] initWithPCMFormat:format frameCapacity:frames];
                    
                    if(!buffer) return {};
                    
                    buffer.frameLength = frames;
                    auto* left = buffer.floatChannelData[0];
                    auto* right = buffer.floatChannelData[1];
                    
                    for(std::size_t frame = 0; frame < frames; frame++) {
                        const auto i = frame * audio.channels;
                        left[frame] = audio.samples[i] / 32768.0f;
                        right[frame] = audio.channels == 1 ? left[frame] : audio.samples[i + 1] / 32768.0f;
                    }
                    
                    return std::make_shared<AppleClip>(buffer);
                }
                
                bool StartVoice(std::size_t index, const AudioNativeClipPtr& clip, float gain) override {
                    if(index >= voices.size() || !clip) return false;
                    
                    NSError* error = nil;
                    if(!engine.isRunning && ![engine startAndReturnError:&error]) {
                        const char* message = error.localizedDescription.UTF8String;
                        LYNX_ERROR_P("AUDIO_NATIVE", "No se pudo inicializar la salida: %s", message ? message : "Error desconocido");
                        return false;
                    }
                    
                    StopVoice(index);
                    auto& voice = voices[index];
                    const auto& appleClip = static_cast<const AppleClip&>(*clip);
                    voice.clip = clip;
                    voice.finished = std::make_shared<std::atomic_bool>(false);
                    voice.node.volume = gain;
                    
                    const auto finished = voice.finished;
                    [voice.node scheduleBuffer:appleClip.buffer atTime:nil options:0 completionCallbackType:AVAudioPlayerNodeCompletionDataPlayedBack completionHandler:^(AVAudioPlayerNodeCompletionCallbackType) {
                        finished->store(true, std::memory_order_relaxed);
                    }];
                    
                    if(@available(macOS 27.0, iOS 27.0, tvOS 27.0, *)) {
                        NSError* playError = nil;
                        if(![voice.node playAndReturnError:&playError]) {
                            const char* message = error.localizedDescription.UTF8String;
                            LYNX_ERROR_P("AUDIO_NATIVE", "No se pudo crear una voice: %s", message ? message : "error desconocido");
                            StopVoice(index);
                            return false;
                        }
                    }else {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
                        [voice.node play];
#pragma clang diagnostic pop
                    }
                    
                    return true;
                }
                
                void StopVoice(std::size_t index) override {
                    if(index >= voices.size()) return;
                    
                    auto& voice = voices[index];
                    if(voice.clip) [voice.node stop];
                    voice.clip.reset();
                    voice.finished.reset();
                }
                
                void SetVoiceGain(std::size_t index, float gain) override {
                    if(index < voices.size())
                        voices[index].node.volume = gain;
                }
                
                bool IsVoicePlaying(std::size_t index) const override {
                    return index < voices.size() && engine.isRunning && voices[index].finished && !voices[index].finished->load(std::memory_order_relaxed);

                }
                
            private:
                AVAudioEngine* engine;
                AVAudioFormat* format;
                std::vector<AppleVoice> voices;
        };
    }

    std::unique_ptr<IAudioNative> CreateAudioNative(std::size_t voiceCount) {
        return std::make_unique<AppleAudioNative>(voiceCount);
    }
}

#include <AVFAudio/AVFAudio.h>
#import <AVFoundation/AVFoundation.h>
#include <exception>
#include <MacTypes.h>
#include <objc/objc.h>
#include <stdexcept>
#include <filesystem>
#include <utility>
#include <cstddef>
#include <Foundation/Foundation.h>
#include <memory>

#include <atomic>
#include <limits>
#include <vector>
#include <chrono>
#include <future>
#include <map>

#include <lynx/job_system/job_system.h>
#include <lynx/audio/audio.h>
#include <lynx/audio/audio_native.h>
#include <lynx/headers/lynx_logs.h>

namespace lynx::audio {
    namespace {
        constexpr uint32_t sampleRate = 48000;
        constexpr auto framesPerBlock = AudioStreamBlock::frameCapacity;
        constexpr unsigned streamTargetBlocks =
            (3 * sampleRate + framesPerBlock - 1) / framesPerBlock;
        constexpr unsigned streamRefillThreshold =
            (sampleRate + framesPerBlock - 1) / framesPerBlock;

        struct StreamReadState {
            std::filesystem::path path;
            std::unique_ptr<LynxAudioStream> reader;
            std::atomic_bool cancelled{false};
            bool loop = false;
        };

        struct StreamBatch {
            std::vector<AudioStreamBlock> blocks;
            bool eof = false;
        };

        struct AppleStream {
            std::shared_ptr<StreamReadState> source;
            std::shared_ptr<std::atomic_uint> queued = std::make_shared<std::atomic_uint>(0);
            std::future<StreamBatch> pending;
            bool eof = false;
            bool started = false;
        };

        struct AppleClip final: AudioNativeClip {
            explicit AppleClip(AVAudioPCMBuffer* pcm) : buffer(pcm) {}
            AVAudioPCMBuffer* buffer;
        };
    
        struct AppleVoice {
            AVAudioPlayerNode* node = nil;
            AudioNativeClipPtr clip;
            std::shared_ptr<std::atomic_bool> finished;
            AVAudioUnitTimePitch* effects = nil;
            std::unique_ptr<AppleStream> stream;
        };
    
        class AppleAudioNative final: public IAudioNative {
            public:
                explicit AppleAudioNative(std::size_t voiceCount, lynx::job_system::JobSystem& jobSystem) : engine([[AVAudioEngine alloc] init]), format([[AVAudioFormat alloc] initStandardFormatWithSampleRate:sampleRate channels:2]), voices(voiceCount), jobs(jobSystem) {
                    for(auto& voice: voices) {
                        voice.node = [[AVAudioPlayerNode alloc] init];
                        voice.effects = [[AVAudioUnitTimePitch alloc] init];

                        [engine attachNode: voice.node];
                        [engine attachNode: voice.effects];
                       
                        Connect(voice.node, voice.effects);
                        Connect(voice.effects, engine.mainMixerNode);
                    }
                }
                
                ~AppleAudioNative() override {
                    for(std::size_t i = 0; i < voices.size(); i++) {
                        StopVoice(i);
                    }
                    
                    [engine stop];
                }

                void Connect(AVAudioNode* from, AVAudioNode* to) {
                    if(@available(macOS 27.0, iOS 27.0, tvOS 27.0, *)) {
                        NSError* error = nil;
                        if(![engine connect:from to:to format:format error:&error]){
                            const char* message = error.localizedDescription.UTF8String;
                            LYNX_EXECUTE_ERROR_P("AUDIO_NATIVE", "Error al conectar el audio: %s", message ? message : "error desconocido");
                        }
                    } else{
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
                        [engine connect:from to:to format:format];
#pragma clang diagnostic pop
                    }
                }

                bool EnsureEngineRunning() {
                    if(engine.isRunning) return true;

                    NSError* error = nil;
                    if([engine startAndReturnError:&error]) return true;

                    const char* message = error.localizedDescription.UTF8String;
                    LYNX_ERROR_P("AUDIO_NATIVE", "No se pudo iniciar la salida: %s", message ? message : "error desconocido");
                    return false;
                }

                bool PlayNode(AVAudioPlayerNode* node) {
                    if(@available(macOS 27.0, iOS 27.0, tvOS 27.0, *)) {
                        NSError* error = nil;
                        if([node playAndReturnError:&error]) return true;

                        const char* message = error.localizedDescription.UTF8String;
                        LYNX_ERROR_P("AUDIO_NATIVE", "No se pudo reproducir la voz: %s", message ? message : "error desconocido");
                        return false;
                    }

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
                   [node play];        
#pragma clang diagnostic pop
                    return true;
                }

                AVAudioPCMBuffer* CreatePCMBuffer(const int16_t* samples, uint32_t channels, AVAudioFrameCount frames) {
                    auto* buffer = [[AVAudioPCMBuffer alloc] initWithPCMFormat:format frameCapacity:frames];

                    if(!buffer) return nil;

                    buffer.frameLength = frames;
                    auto* left = buffer.floatChannelData[0];
                    auto* right = buffer.floatChannelData[1];

                    for(std::size_t frame = 0; frame < frames; frame++) {
                        const auto i = frame * channels;
                        left[frame] = samples[i] / 32768.0f;
                        right[frame] = channels == 1 ? left[frame] : samples[i + 1] / 32768.0f;
                    }

                    return  buffer;
                }

                void RequestBlocks(AppleStream& stream, unsigned count) {
                    auto source = stream.source;

                    stream.pending = jobs.SubmitStreamingJob([source, count] {
                        StreamBatch batch;

                        if(source->cancelled.load(std::memory_order_relaxed)) return batch;

                        if(!source->reader) {
                            source->reader = std::make_unique<LynxAudioStream>(source->path);
                        }

                        batch.blocks.reserve(count);
                        for(unsigned i = 0; i < count; i++) {
                            if(source->cancelled.load(std::memory_order_relaxed)) break;;

                            AudioStreamBlock block;
                            if(!source->reader->ReadBlock(block, source->loop)) {
                                batch.eof = true;
                                break;
                            }

                            batch.blocks.push_back(std::move(block));
                            if(!source->loop && source->reader->AtEnd()) {
                                batch.eof = true;
                                break;
                            }
                        }

                        return batch;
                    });
                }
                
                AudioNativeClipPtr CreateClip(const LynxAudio& audio) override {
                    if(audio.sampleRate != sampleRate || (audio.channels != 1 && audio.channels != 2) || audio.frameCount == 0 || audio.frameCount > std::numeric_limits<AVAudioFrameCount>::max() || audio.samples.size() != audio.frameCount * audio.channels) {
                        return {};
                    }
                    
                    const auto frames = static_cast<AVAudioFrameCount>(audio.frameCount);
                    AVAudioPCMBuffer* buffer = CreatePCMBuffer(audio.samples.data(), audio.channels, static_cast<AVAudioFrameCount>(audio.frameCount));

                    if(!buffer) return {};
                    return std::make_shared<AppleClip>(buffer); 
                }
                
                bool StartVoice(std::size_t index, const AudioNativeClipPtr& clip, float gain) override {
                    if(index >= voices.size() || !clip) return false;
                    
                    if(!EnsureEngineRunning()) return false;
                    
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
                    
                    if(!PlayNode(voice.node)) {
                        StopVoice(index);
                        return  false;
                    }

                    return true;
                }
                
                void StopVoice(std::size_t index) override {
                    if(index >= voices.size()) return;
                    
                    auto& voice = voices[index];
                    if(voice.stream) {
                        voice.stream->source->cancelled.store(true, std::memory_order_relaxed);
                    }

                    if(voice.clip || voice.stream) [voice.node stop];

                    voice.stream.reset();
                    voice.clip.reset();
                    voice.finished.reset();
                }
                
                void SetVoiceGain(std::size_t index, float gain) override {
                    if(index < voices.size())
                        voices[index].node.volume = gain;
                }
                
                bool IsVoicePlaying(std::size_t index) const override {
                    if(index >= voices.size()) return false;

                    const auto& voice = voices[index];
                    if(voice.stream) return true;

                    return engine.isRunning && voice.finished && !voice.finished->load(std::memory_order_relaxed);
                }

                void SetVoiceEffects(std::size_t index, float semitones, float rate) override {
                    if(index >= voices.size()) return;

                    auto* effects = voices[index].effects;
                    const float cents = semitones * 100.0f;

                    if(effects.pitch != cents) effects.pitch = cents;
                    if(effects.rate != rate) effects.rate = rate;    
                }

                bool StartStream(std::size_t index, std::filesystem::path path, bool loop, float gain) override {
                    if(index >= voices.size() || path.empty()) return false;

                    auto prepared = preparedStreams.extract(StreamKey{path, loop});
                    auto stream = prepared.empty() ? CreateStream(std::move(path), loop) : std::move(prepared.mapped());

                    StopVoice(index);
                    auto& voice = voices[index];
                    voice.node.volume = gain;
                    voice.stream = std::move(stream);
                    return true;
                }

                bool PrepareStream(const std::filesystem::path& path, bool loop) override {
                    const StreamKey key{path, loop};
                    auto it = preparedStreams.find(key);

                    if(it == preparedStreams.end()) {
                        it = preparedStreams.emplace(key, CreateStream(path, loop)).first;
                    }

                    return it->second->pending.wait_for(std::chrono::seconds(0)) ==
                           std::future_status::ready;
                }

                void UpdateStreams() override {
                    using namespace std::chrono_literals;

                    for(std::size_t index = 0; index < voices.size(); index++) {
                        auto& voice = voices[index];
                        if(!voice.stream) continue;

                        auto& stream = *voice.stream;
                        try {
                            if(stream.pending.valid() && stream.pending.wait_for(0ms) == std::future_status::ready) {
                                auto batch = stream.pending.get();
                                stream.eof = batch.eof;

                                for(const auto& block: batch.blocks) {
                                    auto* buffer = CreatePCMBuffer(block.samples.data(), block.channels, block.frames);
                                    if(!buffer) {
                                        throw std::runtime_error("No se pudo reservarle buffer PCM");
                                    }

                                    const auto queued = stream.queued;
                                    queued->fetch_add(1, std::memory_order_relaxed);
                                    [voice.node scheduleBuffer:buffer atTime:nil options:0
                                     completionCallbackType:AVAudioPlayerNodeCompletionDataPlayedBack
                                     completionHandler:^(AVAudioPlayerNodeCompletionCallbackType) {
                                        queued->fetch_sub(1, std::memory_order_relaxed);
                                     }];
                                }
                            }

                            const auto queued = stream.queued->load(std::memory_order_relaxed);

                            if(!stream.started && queued != 0) {
                                if(!EnsureEngineRunning() || !PlayNode(voice.node)) {
                                    StopVoice(index);
                                    continue;
                                }
                                stream.started = true;
                            }

                            if(stream.eof && queued == 0 || (stream.started && !engine.isRunning)) {
                                StopVoice(index);
                                continue;
                            }

                            if(!stream.eof && !stream.pending.valid() && queued <= streamRefillThreshold) {
                                RequestBlocks(stream, streamTargetBlocks - queued);
                            }
                        }catch(const std::exception& error) {
                            LYNX_ERROR_P("AUDIO_NATIVE", "Fallo el sistema de streaming: %s", error.what());
                            StopVoice(index);
                        }
                    }
                }
                
            private:
                AVAudioEngine* engine;
                AVAudioFormat* format;
                std::vector<AppleVoice> voices;
                job_system::JobSystem& jobs;

                using StreamKey = std::pair<std::filesystem::path, bool>;
                std::map<StreamKey, std::unique_ptr<AppleStream>> preparedStreams;
                std::unique_ptr<AppleStream> CreateStream(std::filesystem::path path, bool loop) {
                    auto stream = std::make_unique<AppleStream>();
                    stream->source = std::make_shared<StreamReadState>();
                    stream->source->path = std::move(path);
                    stream->source->loop = loop;

                    RequestBlocks(*stream, streamTargetBlocks);
                    return stream;
                }
        };
    }

    std::unique_ptr<IAudioNative> CreateAudioNative(std::size_t voiceCount, lynx::job_system::JobSystem& jobs) {
        return std::make_unique<AppleAudioNative>(voiceCount, jobs);
    }
}

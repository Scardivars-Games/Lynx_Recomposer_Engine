#include <input/apple_controllers.h>
#include <lynx/input/input_vibration.h>
#include <algorithm>
#include <cmath>

#import <CoreHaptics/CoreHaptics.h>
#import <TargetConditionals.h>

#if TARGET_OS_IOS
#import <AudioToolbox/AudioToolbox.h>
#endif

namespace lynx::input {
namespace {
        struct Playback {
            CHHapticEngine* engine = nil;
            id<CHHapticPatternPlayer> player = nil;
        };

        struct GamepadSlot {
            GCController* controller = nil;
            Playback playback;
#if TARGET_OS_TV
            int verticalDirection = 0;
#endif
        };

        GamepadSlot gamepadSlots[MAX_CONTROLLER];

        constexpr HapticPulse simplePulse[] = {
            {.durationSeconds = 0.12f, .sharpness = 0.2f},
        };

        bool IsGamepadActivity(GCControllerElement* element) {
            if([element isKindOfClass:GCControllerButtonInput.class]){
                auto* button = (GCControllerButtonInput*)element;
                return button.isPressed;
            }
            
            if([element isKindOfClass:GCControllerDirectionPad.class]) {
                auto* pad = (GCControllerDirectionPad*)element;
                return std::abs(pad.xAxis.value) >= 0.25f || std::abs(pad.yAxis.value) >= 0.25f;
            }
            
            return false;
        }

        CHHapticEvent* MakeNativePulse(const HapticPulse& pulse, float intensity) {
            if(!std::isfinite(pulse.delaySeconds) || !std::isfinite(pulse.durationSeconds) || !std::isfinite(pulse.intensity) || !std::isfinite(pulse.sharpness) || pulse.delaySeconds < 0.0f || pulse.durationSeconds < 0.0f) {
                return nil;
            }
            
            CHHapticEventParameter* strenght = [[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticIntensity value:intensity * std::clamp(pulse.intensity, 0.0f, 1.0f)];
            
            CHHapticEventParameter* sharpness = [[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticSharpness value:std::clamp(pulse.sharpness, 0.0f, 1.0f)];
            
            NSArray<CHHapticEventParameter*>* parameters = @[strenght, sharpness];
            
            if(pulse.durationSeconds == 0.0f){
                return [[CHHapticEvent alloc] initWithEventType:CHHapticEventTypeHapticTransient parameters:parameters relativeTime:pulse.delaySeconds];
            }
            
            return [[CHHapticEvent alloc] initWithEventType:CHHapticEventTypeHapticContinuous parameters:parameters relativeTime:pulse.delaySeconds duration:pulse.durationSeconds];
        }

        bool PlayEvent(Playback& playback, float intensity, HapticEvent event) {
            if(!playback.engine || event.pulses.empty()) return false;

            NSMutableArray<CHHapticEvent*>* events = [NSMutableArray arrayWithCapacity:event.pulses.size()];
            
            for(const auto& pulse: event.pulses) {
                CHHapticEvent* nativePulse = MakeNativePulse(pulse, intensity);
                if(!nativePulse) return false;
                [events addObject:nativePulse];
            }
            
            NSError* error = nil;
            CHHapticPattern* pattern = [[CHHapticPattern alloc] initWithEvents:events parameters:@[] error:&error];
            
            if(!pattern || ![playback.engine startAndReturnError:&error]) {
                LYNX_ERROR_P("APPLE_HAPTICS", "Error: %s", error.localizedDescription);
                return false;
            }
            
            id<CHHapticPatternPlayer> player = [playback.engine createPlayerWithPattern:pattern error:&error];
            
            if(!player || ![player startAtTime:CHHapticTimeImmediate error:&error]) {
                LYNX_ERROR_P("APPLE_HAPTICS", "Error: %s", error.localizedDescription);
                return false;
            }
            
            [playback.player stopAtTime:CHHapticTimeImmediate error:nullptr];
            playback.player = player;
            return true;
        }

        bool PlayWithFallback(Playback& playback, float intensity, HapticEvent event) {
            return PlayEvent(playback, intensity, event) || PlayEvent(playback, intensity, HapticEvent{simplePulse});
        }
    }

    GCController* GetAppleGamepad(int slot) {
        if(slot < 0 || slot >= MAX_CONTROLLER) return nil;
        return gamepadSlots[slot].controller;
    }

    void SyncAppleGamepads() {
        NSArray<GCController*>* connected = [GCController controllers];
        auto& input = lynx::input::InputBuffer::Get();

#if TARGET_OS_TV
        static NSUInteger lastControllerCount = NSNotFound;
        if(connected.count != lastControllerCount) {
            lastControllerCount = connected.count;
            LYNX_LOG_P("TVOS_GAMEPAD", "GCController detecta %lu dispositivo(s).",
                       static_cast<unsigned long>(lastControllerCount));
        }
#endif

        for (int i = 0; i < MAX_CONTROLLER; i++) {
            auto& slot = gamepadSlots[i];
            if(!slot.controller || [connected indexOfObjectIdenticalTo:slot.controller] != NSNotFound) {
                continue;
            }
            
#if TARGET_OS_TV
            LYNX_LOG_P("TVOS_GAMEPAD", "Slot %d liberado.", i);
#endif
            slot.controller.physicalInputProfile.valueDidChangeHandler = nil;
            [slot.playback.engine stopWithCompletionHandler:nil];
            slot = GamepadSlot{};
            input.DisconnectGamepad(i);
        }
        
        for(GCController* controller in connected) {
            if(!controller.extendedGamepad) continue;

            int index = -1;
            
            for(int i = 0; i < MAX_CONTROLLER; i++) {
                if(gamepadSlots[i].controller == controller) {
                    index = -1;
                    break;
                }
                if(!gamepadSlots[i].controller && index == -1) index = i;
            }
            
            if(index == -1) continue;
            
            gamepadSlots[index].controller = controller;
            input.GetGamepad(index).connected = true;
            controller.handlerQueue = dispatch_get_main_queue();

#if TARGET_OS_TV
            const char* vendor = controller.vendorName.UTF8String;
            const char* category = controller.productCategory.UTF8String;
            LYNX_LOG_P("TVOS_GAMEPAD",
                       "Slot %d: nombre=%s, categoria=%s, extendedGamepad=%s, microGamepad=%s.",
                       index, vendor ? vendor : "(sin nombre)",
                       category ? category : "(sin categoria)",
                       controller.extendedGamepad ? "si" : "no",
                       controller.microGamepad ? "si" : "no");
#endif
            
            controller.physicalInputProfile.valueDidChangeHandler = ^(GCPhysicalInputProfile* profile, GCControllerElement* element) {
                GCController* current = GetAppleGamepad(index);
                if(current && current.physicalInputProfile == profile && IsGamepadActivity(element
                                                                                           )) {
                    input.RecordGamepadInput(index);
                }
            };
        }

#if TARGET_OS_TV
        for(int index = 0; index < MAX_CONTROLLER; ++index) {
            auto& slot = gamepadSlots[index];
            auto* profile = slot.controller.extendedGamepad;
            if(!profile) continue;

            const float y = profile.leftThumbstick.yAxis.value;
            const int direction = (y > 0.1f) - (y < -0.1f);
            if(direction != slot.verticalDirection) {
                slot.verticalDirection = direction;
                LYNX_LOG_P("TVOS_GAMEPAD", "Slot %d: stick izquierdo Y=%+.3f.", index, y);
            }
        }
#endif
    }

    bool NativeVibration(float intensity, HapticEvent event) {
        auto& input = lynx::input::InputBuffer::Get();
        SyncAppleGamepads();
        
        if(input.GetLastInputType() == InputTypes::Gamepad) {
            const int index = input.GetLastGamepadSlot();
            GCController* controller = GetAppleGamepad(index);
            if(!controller) return false;
            
            auto& playback = gamepadSlots[index].playback;
            if(!playback.engine) {
                playback.engine = [controller.haptics createEngineWithLocality:GCHapticsLocalityDefault];
                playback.engine.autoShutdownEnabled = YES;
            }
            
            return PlayWithFallback(playback, intensity, event);
        }

    #if TARGET_OS_IOS
        if(input.GetLastInputType() == InputTypes::Pointer && input.GetLastPointerType() == PointerType::Touch) {
            static Playback playback;
            
            if(!playback.engine && [CHHapticEngine capabilitiesForHardware].supportsHaptics) {
                NSError* error = nil;
                playback.engine = [[CHHapticEngine alloc] initAndReturnError:&error];
                if(error != nil) {
                    LYNX_ERROR_P("APPLE_HAPTICS", "Error: %s", error.localizedDescription);
                }
                playback.engine.autoShutdownEnabled = YES;
            }
            
            if(PlayWithFallback(playback, intensity, event)) return true;
            
    #if !TARGET_OS_SIMULATOR
        AudioServicesPlaySystemSound(kSystemSoundID_Vibrate);
        return true;
    #endif
        }
    #endif
        
        return false;
    }
}

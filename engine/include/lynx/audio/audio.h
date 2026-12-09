#pragma once

#include <bit>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <ios>
#include <vector>

#include <lynx/core/filemanager.h>
#include <lynx/headers/lynx_logs.h>
#include <lynx/resources/assets_elements.h>
#include <lynx/resources/binary_headers.h>
#include <lynx/headers/enumerations.h>

namespace lynx::audio {
    struct LynxAudio {
        uint32_t sampleRate = 0;
        uint32_t channels = 0;
        uint64_t frameCount = 0;
        std::vector<int16_t> samples;

        explicit LynxAudio(const lynx::resources::AudioAsset& asset){
            using lynx::binary::headers::LynxAudioCodec;
            using lynx::binary::headers::LynxAudioHeader;

            static_assert(std::endian::native == std::endian::little);

            const auto path = lynx::core::FileManager::fileRoute(asset.assetPath, enumerations::LYNX_FILE_TYPE_AUDIO);

            std::ifstream stream(path, std::ios::binary | std::ios::ate);
            const auto fileSize = stream.tellg();
            LynxAudioHeader header{};

            if(fileSize < std::streamoff(sizeof(header)) || !stream.seekg(0) || !stream.read(reinterpret_cast<char*>(&header), sizeof(header))){
                LYNX_ERROR_P("AUDIO", "No se pudo leer la cabecera del archivo %s", path.string().c_str());
                return;
            }

            if(std::memcmp(header.magicNumber, "OIDUA_XNYL", sizeof("OIDUA_XNYL")) != 0 ||
                (header.channels != 1 && header.channels != 2) || header.payloadOffset != sizeof(header) ||
                header.payloadSize == 0 || header.payloadSize != static_cast<uint64_t>(fileSize) - header.payloadOffset) {
                LYNX_ERROR_P("AUDIO", "La cabecera del archivo en %s no corresponde a un archivo de audio del motor", path.string().c_str());
                return;
            }

            const uint64_t bytesPerFrame = header.channels * sizeof(int16_t);
            const uint64_t sampleCount = header.payloadSize / sizeof(int16_t);

            if(header.payloadSize % bytesPerFrame != 0 || header.frameCount != header.payloadSize / bytesPerFrame || sampleCount > samples.max_size()) {
                LYNX_ERROR_P("AUDIO", "Tamaño de PCM inválido en %s.", path.string().c_str());
                return;
            } 

            samples.resize(static_cast<std::size_t>(sampleCount));
            if(!stream.read(reinterpret_cast<char*>(samples.data()), static_cast<std::streamsize>(header.payloadSize))) {
                samples.clear();
                LYNX_ERROR_P("AUDIO", "No se pudo leer el PCM de %s.", path.string().c_str());
                return;
            }

            sampleRate = header.sampleRate;
            channels = header.channels;
            frameCount = header.frameCount;
        }
    };
}
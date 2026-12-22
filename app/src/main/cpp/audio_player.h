#pragma once

#include <cstdint>
#include <vector>

namespace dra2 {

// Lightweight Android OpenSL ES PCM player for decoded PS2 SPU2 `wave` SFX.
class AudioPlayer {
public:
    AudioPlayer() = default;
    ~AudioPlayer();

    bool init(uint32_t sample_rate);
    void shutdown();
    bool playPcm16Mono(const std::vector<int16_t>& pcm, uint32_t sample_rate);

private:
    bool initialized_ = false;
    uint32_t current_rate_ = 0;
    std::vector<int16_t> active_buf_;
    void* engine_obj_ = nullptr;
    void* engine_itf_ = nullptr;
    void* mix_obj_ = nullptr;
    void* player_obj_ = nullptr;
    void* player_itf_ = nullptr;
    void* queue_itf_ = nullptr;
};

} // namespace dra2

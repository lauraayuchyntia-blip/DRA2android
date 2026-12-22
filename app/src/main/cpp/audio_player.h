#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>

namespace dra2 {

// Android OpenSL ES PCM player supporting both one-shot SFX and chunked looping
// streams (ready for SHAREDSO.RES / STREAMS.RES / wave banks).
class AudioPlayer {
public:
    AudioPlayer() = default;
    ~AudioPlayer();

    bool init(uint32_t sample_rate);
    void shutdown();
    bool playPcm16Mono(const std::vector<int16_t>& pcm, uint32_t sample_rate, bool loop = false);
    void stop();
    bool isPlaying() const { return playing_.load(); }

    // Called from OpenSL ES buffer-queue callback thread
    void onBufferComplete();

private:
    bool enqueueNextChunk();

    bool initialized_ = false;
    uint32_t current_rate_ = 0;
    std::atomic<bool> playing_{false};
    bool looping_ = false;

    std::mutex buf_mutex_;
    std::vector<int16_t> stream_pcm_;
    size_t read_cursor_ = 0;
    static constexpr size_t kChunkSamples = 4096;
    int16_t ring_[2][kChunkSamples]{};
    int ring_idx_ = 0;

    void* engine_obj_ = nullptr;
    void* engine_itf_ = nullptr;
    void* mix_obj_ = nullptr;
    void* player_obj_ = nullptr;
    void* player_itf_ = nullptr;
    void* queue_itf_ = nullptr;
};

} // namespace dra2

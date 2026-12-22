#include "audio_player.h"

#include <SLES/OpenSLES.h>
#include <SLES/OpenSLES_Android.h>
#include <android/log.h>
#include <algorithm>
#include <cstring>

#define ALOGE(...) __android_log_print(ANDROID_LOG_ERROR, "DRA2_AUDIO", __VA_ARGS__)

namespace dra2 {

namespace {
void slBufferCallback(SLAndroidSimpleBufferQueueItf /*bq*/, void* context) {
    if (auto* player = static_cast<AudioPlayer*>(context)) {
        player->onBufferComplete();
    }
}
} // namespace

AudioPlayer::~AudioPlayer() {
    shutdown();
}

void AudioPlayer::shutdown() {
    playing_.store(false);
    if (player_obj_) {
        auto obj = static_cast<SLObjectItf>(player_obj_);
        (*obj)->Destroy(obj);
        player_obj_ = nullptr;
        player_itf_ = nullptr;
        queue_itf_ = nullptr;
    }
    if (mix_obj_) {
        auto obj = static_cast<SLObjectItf>(mix_obj_);
        (*obj)->Destroy(obj);
        mix_obj_ = nullptr;
    }
    if (engine_obj_) {
        auto obj = static_cast<SLObjectItf>(engine_obj_);
        (*obj)->Destroy(obj);
        engine_obj_ = nullptr;
        engine_itf_ = nullptr;
    }
    initialized_ = false;
    current_rate_ = 0;
}

bool AudioPlayer::init(uint32_t sample_rate) {
    if (sample_rate == 0) sample_rate = 22050;
    if (initialized_ && current_rate_ == sample_rate) return true;
    shutdown();

    SLObjectItf eng = nullptr;
    if (slCreateEngine(&eng, 0, nullptr, 0, nullptr, nullptr) != SL_RESULT_SUCCESS) {
        ALOGE("slCreateEngine failed");
        return false;
    }
    if ((*eng)->Realize(eng, SL_BOOLEAN_FALSE) != SL_RESULT_SUCCESS) {
        (*eng)->Destroy(eng);
        return false;
    }
    SLEngineItf engItf = nullptr;
    if ((*eng)->GetInterface(eng, SL_IID_ENGINE, &engItf) != SL_RESULT_SUCCESS) {
        (*eng)->Destroy(eng);
        return false;
    }

    SLObjectItf mix = nullptr;
    if ((*engItf)->CreateOutputMix(engItf, &mix, 0, nullptr, nullptr) != SL_RESULT_SUCCESS) {
        (*eng)->Destroy(eng);
        return false;
    }
    if ((*mix)->Realize(mix, SL_BOOLEAN_FALSE) != SL_RESULT_SUCCESS) {
        (*mix)->Destroy(mix);
        (*eng)->Destroy(eng);
        return false;
    }

    SLDataLocator_AndroidSimpleBufferQueue locBufq{SL_DATALOCATOR_ANDROIDSIMPLEBUFFERQUEUE, 2};
    SLDataFormat_PCM fmtPcm{
        SL_DATAFORMAT_PCM,
        1,
        sample_rate * 1000u,
        SL_PCMSAMPLEFORMAT_FIXED_16,
        SL_PCMSAMPLEFORMAT_FIXED_16,
        SL_SPEAKER_FRONT_CENTER,
        SL_BYTEORDER_LITTLEENDIAN
    };
    SLDataSource audioSrc{&locBufq, &fmtPcm};
    SLDataLocator_OutputMix locOutmix{SL_DATALOCATOR_OUTPUTMIX, mix};
    SLDataSink audioSnk{&locOutmix, nullptr};

    const SLInterfaceID ids[1] = {SL_IID_BUFFERQUEUE};
    const SLboolean req[1] = {SL_BOOLEAN_TRUE};

    SLObjectItf player = nullptr;
    if ((*engItf)->CreateAudioPlayer(engItf, &player, &audioSrc, &audioSnk, 1, ids, req) != SL_RESULT_SUCCESS) {
        (*mix)->Destroy(mix);
        (*eng)->Destroy(eng);
        ALOGE("CreateAudioPlayer failed");
        return false;
    }
    if ((*player)->Realize(player, SL_BOOLEAN_FALSE) != SL_RESULT_SUCCESS) {
        (*player)->Destroy(player);
        (*mix)->Destroy(mix);
        (*eng)->Destroy(eng);
        return false;
    }

    SLPlayItf playItf = nullptr;
    SLAndroidSimpleBufferQueueItf queueItf = nullptr;
    if ((*player)->GetInterface(player, SL_IID_PLAY, &playItf) != SL_RESULT_SUCCESS ||
        (*player)->GetInterface(player, SL_IID_BUFFERQUEUE, &queueItf) != SL_RESULT_SUCCESS) {
        (*player)->Destroy(player);
        (*mix)->Destroy(mix);
        (*eng)->Destroy(eng);
        return false;
    }

    (*queueItf)->RegisterCallback(queueItf, slBufferCallback, this);
    (*playItf)->SetPlayState(playItf, SL_PLAYSTATE_PLAYING);

    engine_obj_ = eng;
    engine_itf_ = engItf;
    mix_obj_ = mix;
    player_obj_ = player;
    player_itf_ = playItf;
    queue_itf_ = queueItf;
    current_rate_ = sample_rate;
    initialized_ = true;
    return true;
}

bool AudioPlayer::enqueueNextChunk() {
    if (!queue_itf_ || stream_pcm_.empty()) return false;
    if (read_cursor_ >= stream_pcm_.size()) {
        if (looping_) {
            read_cursor_ = 0;
        } else {
            playing_.store(false);
            return false;
        }
    }

    size_t remaining = stream_pcm_.size() - read_cursor_;
    size_t count = std::min(kChunkSamples, remaining);
    int16_t* dst = ring_[ring_idx_];
    std::memcpy(dst, stream_pcm_.data() + read_cursor_, count * sizeof(int16_t));
    read_cursor_ += count;
    ring_idx_ ^= 1;

    auto queueItf = static_cast<SLAndroidSimpleBufferQueueItf>(queue_itf_);
    SLresult res = (*queueItf)->Enqueue(
        queueItf,
        dst,
        static_cast<SLuint32>(count * sizeof(int16_t))
    );
    return res == SL_RESULT_SUCCESS;
}

void AudioPlayer::onBufferComplete() {
    std::lock_guard<std::mutex> lock(buf_mutex_);
    if (!playing_.load()) return;
    enqueueNextChunk();
}

void AudioPlayer::stop() {
    std::lock_guard<std::mutex> lock(buf_mutex_);
    playing_.store(false);
    read_cursor_ = 0;
    if (queue_itf_) {
        auto queueItf = static_cast<SLAndroidSimpleBufferQueueItf>(queue_itf_);
        (*queueItf)->Clear(queueItf);
    }
}

bool AudioPlayer::playPcm16Mono(const std::vector<int16_t>& pcm, uint32_t sample_rate, bool loop) {
    if (pcm.empty()) return false;
    if (!init(sample_rate)) return false;

    std::lock_guard<std::mutex> lock(buf_mutex_);
    auto queueItf = static_cast<SLAndroidSimpleBufferQueueItf>(queue_itf_);
    (*queueItf)->Clear(queueItf);
    stream_pcm_ = pcm;
    read_cursor_ = 0;
    looping_ = loop;
    ring_idx_ = 0;
    playing_.store(true);

    bool ok = enqueueNextChunk();
    if (ok && (read_cursor_ < stream_pcm_.size() || looping_)) {
        enqueueNextChunk();
    }
    return ok;
}

} // namespace dra2

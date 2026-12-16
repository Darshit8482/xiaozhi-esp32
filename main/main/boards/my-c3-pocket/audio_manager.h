
#pragma once

#include <stdint.h>
#include "offline_voice.h"

class AudioManager {
public:
    enum class Priority : uint8_t {
        IDLE = 0,
        SOUND_EFFECT = 1,
        OFFLINE_VOICE = 2,
        INTERACTION = 3,
        ONLINE_AI = 4
    };

    struct Request {
        OfflineVoice::Phrase phrase;
        Priority priority;
    };

    bool Enqueue(
        OfflineVoice::Phrase phrase,
        Priority priority) {

        // Never interrupt higher-priority audio.
        if (is_playing_ &&
            static_cast<uint8_t>(priority) <
            static_cast<uint8_t>(current_priority_)) {
            return false;
        }

        if (count_ >= QUEUE_SIZE) {
            return false;
        }

        queue_[tail_] = {phrase, priority};
        tail_ = (tail_ + 1) % QUEUE_SIZE;
        count_++;

        return true;
    }

    bool GetNext(Request& request) {
        if (count_ == 0) {
            return false;
        }

        request = queue_[head_];
        head_ = (head_ + 1) % QUEUE_SIZE;
        count_--;

        current_priority_ = request.priority;
        is_playing_ = true;

        return true;
    }

    void OnPlaybackFinished() {
        is_playing_ = false;
        current_priority_ = Priority::IDLE;
    }

    void Stop() {
        head_ = 0;
        tail_ = 0;
        count_ = 0;
        is_playing_ = false;
        current_priority_ = Priority::IDLE;
    }

    bool IsPlaying() const {
        return is_playing_;
    }

private:
    static constexpr uint8_t QUEUE_SIZE = 8;

    Request queue_[QUEUE_SIZE] = {};

    uint8_t head_ = 0;
    uint8_t tail_ = 0;
    uint8_t count_ = 0;

    bool is_playing_ = false;
    Priority current_priority_ = Priority::IDLE;
};

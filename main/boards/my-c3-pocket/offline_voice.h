
#pragma once

#include <stdint.h>

class OfflineVoice {
public:
    enum class Phrase : uint8_t {
        GREETING,
        WELCOME_BACK,
        GIGGLE,
        YAWN,
        SLEEPY,
        CURIOUS,
        PLAYFUL,
        SASSY,
        ANNOYED,
        FOCUS_START,
        FOCUS_COMPLETE,
        GOODNIGHT,
        COUNT
    };

    struct Clip {
        const char* filename;
        const char* text;
    };

    static const Clip& GetClip(Phrase phrase) {
        static const Clip clips[] = {
            {"greeting.wav", "Hey! You're back!"},
            {"welcome.wav", "I missed you!"},
            {"giggle.wav", "Hehe!"},
            {"yawn.wav", "Yaaawn..."},
            {"sleepy.wav", "I'm getting sleepy..."},
            {"curious.wav", "What's that?"},
            {"playful.wav", "Let's play!"},
            {"sassy.wav", "Seriously?"},
            {"annoyed.wav", "Stop bothering me!"},
            {"focus.wav", "Let's focus!"},
            {"complete.wav", "You did it! Take a break!"},
            {"goodnight.wav", "Goodnight! See you tomorrow!"}
        };

        uint8_t index = static_cast<uint8_t>(phrase);

        if (index >= static_cast<uint8_t>(Phrase::COUNT)) {
            index = 0;
        }

        return clips[index];
    }
};

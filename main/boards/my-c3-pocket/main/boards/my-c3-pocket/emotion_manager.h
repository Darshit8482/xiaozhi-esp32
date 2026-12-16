
#pragma once

#include "personality_engine.h"

class EmotionManager {
public:
    static const char* GetDisplayEmotion(
        PersonalityEngine::Mood mood) {

        using Mood = PersonalityEngine::Mood;

        switch (mood) {
            case Mood::HAPPY:
                return "happy";

            case Mood::LOVING:
                return "loving";

            case Mood::CURIOUS:
                return "curious";

            case Mood::PLAYFUL:
                return "wink";

            case Mood::SASSY:
                return "wink";

            case Mood::ANNOYED:
                return "sad";

            case Mood::SLEEPY:
                return "yawning";

            case Mood::SLEEPING:
                return "sleeping";

            case Mood::FOCUSED:
                return "focus";

            case Mood::NEUTRAL:
            default:
                return "neutral";
        }
    }
};

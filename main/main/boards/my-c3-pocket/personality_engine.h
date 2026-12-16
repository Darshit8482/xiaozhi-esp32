
#pragma once

#include <stdint.h>

class PersonalityEngine {
public:
    enum class Mood : uint8_t {
        NEUTRAL,
        HAPPY,
        LOVING,
        CURIOUS,
        PLAYFUL,
        SASSY,
        ANNOYED,
        SLEEPY,
        SLEEPING,
        FOCUSED
    };

    struct State {
        uint8_t affection = 50;
        uint8_t energy = 100;
        uint8_t curiosity = 60;
        uint8_t sassiness = 45;
        uint8_t annoyance = 0;
        Mood mood = Mood::NEUTRAL;
    };

    PersonalityEngine() = default;

    const State& GetState() const {
        return state_;
    }

    Mood GetMood() const {
        return state_.mood;
    }

    void OnInteraction() {
        Increase(state_.affection, 2);
        Increase(state_.energy, 3);
        Increase(state_.curiosity, 1);
        state_.annoyance =
            state_.annoyance > 3 ? state_.annoyance - 3 : 0;
        UpdateMood();
    }

    void OnRepeatedInterruptions() {
        Increase(state_.annoyance, 8);
        UpdateMood();
    }

    void OnLongIdle() {
        Increase(state_.curiosity, 2);
        Decrease(state_.energy, 3);
        UpdateMood();
    }

    void OnWakeUp() {
        Increase(state_.energy, 15);
        state_.annoyance = 0;
        UpdateMood();
    }

    void OnPositiveInteraction() {
        Increase(state_.affection, 5);
        Increase(state_.energy, 2);
        Decrease(state_.annoyance, 5);
        UpdateMood();
    }

    void OnTimePassed() {
        Decrease(state_.annoyance, 1);
        Decrease(state_.energy, 1);
        UpdateMood();
    }

private:
    State state_;

    static void Increase(uint8_t& value, uint8_t amount) {
        value = value > 100 - amount ? 100 : value + amount;
    }

    static void Decrease(uint8_t& value, uint8_t amount) {
        value = value < amount ? 0 : value - amount;
    }

    void UpdateMood() {
        if (state_.energy < 15) {
            state_.mood = Mood::SLEEPY;
        } else if (state_.annoyance > 65) {
            state_.mood = Mood::ANNOYED;
        } else if (state_.affection > 75) {
            state_.mood = Mood::LOVING;
        } else if (state_.curiosity > 80) {
            state_.mood = Mood::CURIOUS;
        } else if (state_.annoyance > 25) {
            state_.mood = Mood::SASSY;
        } else if (state_.affection > 60) {
            state_.mood = Mood::HAPPY;
        } else {
            state_.mood = Mood::NEUTRAL;
        }
    }
};

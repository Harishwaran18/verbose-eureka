#include "hci_sensor.h"

#include <Arduino.h>
#include <Wire.h>
#include <stdlib.h>

namespace hci {
namespace {

void applyStreak(uint8_t& streak, bool& trig, bool hit) {
    if (hit) {
        if (streak < 255) {
            ++streak;
        }
    } else {
        streak = 0;
    }
    if (streak >= HCI_TRIGGER_DEBOUNCE) {
        trig = true;
    } else if (streak == 0) {
        trig = false;
    }
}

}  // namespace

void MotionDetector::begin(uint8_t pin, bool active_high) {
    pin_ = pin;
    active_high_ = active_high;
    pinMode(pin_, INPUT);
    raw_last_ = digitalRead(pin_) == (active_high_ ? HIGH : LOW);
    raw_change_ms_ = millis();
}

bool MotionDetector::update(uint32_t now_ms) {
    const bool raw = digitalRead(pin_) == (active_high_ ? HIGH : LOW);
    if (raw != raw_last_) {
        raw_last_ = raw;
        raw_change_ms_ = now_ms;
    }
    if (now_ms - raw_change_ms_ >= 30) {
        if (raw) {
            motion_ = true;
            last_motion_ms_ = now_ms;
        } else {
            motion_ = false;
        }
    }
    if (raw) {
        last_motion_ms_ = now_ms;
    }
    return motion_;
}

bool CounterSensors::begin() {
#if HCI_SENSOR_TOF
    pinMode(HCI_PIN_TOF_XSHUT_A, OUTPUT);
    pinMode(HCI_PIN_TOF_XSHUT_B, OUTPUT);
    digitalWrite(HCI_PIN_TOF_XSHUT_A, LOW);
    digitalWrite(HCI_PIN_TOF_XSHUT_B, LOW);
    delay(10);

    Wire.begin(HCI_PIN_I2C_SDA, HCI_PIN_I2C_SCL);
    Wire.setClock(400000);

    digitalWrite(HCI_PIN_TOF_XSHUT_A, HIGH);
    delay(10);
    tof_a_.setBus(&Wire);
    tof_a_.setTimeout(500);
    if (!tof_a_.init()) {
        healthy_ = false;
        return false;
    }
    tof_a_.setAddress(0x30);

    digitalWrite(HCI_PIN_TOF_XSHUT_B, HIGH);
    delay(10);
    tof_b_.setBus(&Wire);
    tof_b_.setTimeout(500);
    if (!tof_b_.init()) {
        healthy_ = false;
        return false;
    }
    tof_b_.setAddress(0x31);

    VL53L1X* sensors[2] = {&tof_a_, &tof_b_};
    for (VL53L1X* sensor : sensors) {
        sensor->setDistanceMode(VL53L1X::Short);
        sensor->setMeasurementTimingBudget(50000);
        sensor->startContinuous(50);
    }
    return true;
#else
    analogReadResolution(12);
    pinMode(HCI_PIN_LDR_A, INPUT);
    pinMode(HCI_PIN_LDR_B, INPUT);
    recalibrate();
    return true;
#endif
}

void CounterSensors::update(uint32_t now_ms) {
    (void)now_ms;
#if HCI_SENSOR_TOF
    VL53L1X* sensors[2] = {&tof_a_, &tof_b_};
    for (uint8_t i = 0; i < 2; ++i) {
        if (sensors[i]->dataReady()) {
            const int mm = sensors[i]->read(false);
            if (mm > 0) {
                raw_[i] = mm;
            }
        }
        const bool hit = raw_[i] > 0 && raw_[i] < static_cast<int>(threshold_mm_);
        applyStreak(streak_[i], trig_[i], hit);
    }
#else
    const uint8_t pins[2] = {HCI_PIN_LDR_A, HCI_PIN_LDR_B};
    for (uint8_t i = 0; i < 2; ++i) {
        raw_[i] = analogRead(pins[i]);
        const bool hit = abs(raw_[i] - baseline_[i]) > delta_[i];
        applyStreak(streak_[i], trig_[i], hit);
    }
#endif
}

bool CounterSensors::triggered(uint8_t channel) const {
    return channel < 2 ? trig_[channel] : false;
}

int CounterSensors::raw(uint8_t channel) const {
    return channel < 2 ? raw_[channel] : 0;
}

void CounterSensors::recalibrate() {
    streak_[0] = streak_[1] = 0;
    trig_[0] = trig_[1] = false;
#if HCI_SENSOR_TOF
    // Time-of-flight sensors are self-calibrating; nothing to do here.
#else
    const uint8_t pins[2] = {HCI_PIN_LDR_A, HCI_PIN_LDR_B};
    for (uint8_t i = 0; i < 2; ++i) {
        long sum = 0;
        for (int sample = 0; sample < 20; ++sample) {
            sum += analogRead(pins[i]);
            delay(2);
        }
        baseline_[i] = static_cast<int>(sum / 20);
        delta_[i] = static_cast<int>(baseline_[i] * HCI_LDR_SENSITIVITY);
        if (delta_[i] < 2) {
            delta_[i] = 2;
        }
    }
#endif
}

void DirectionalCounter::update(bool a, bool b, uint32_t now_ms) {
    if (now_ms - last_update_ > 1000) {
        state_ = CounterState::NoMotion;
    }
    last_update_ = now_ms;

    switch (state_) {
        case CounterState::NoMotion:
            if (a && !b) {
                state_ = CounterState::PossibleForward;
                state_since_ = now_ms;
            } else if (!a && b) {
                state_ = CounterState::PossibleBackward;
                state_since_ = now_ms;
            }
            break;

        case CounterState::PossibleForward:
            if (now_ms - state_since_ > HCI_CROSS_WINDOW_MS) {
                state_ = CounterState::NoMotion;
            } else if (b) {
                state_ = CounterState::Forwards;
                state_since_ = now_ms;
            }
            break;

        case CounterState::PossibleBackward:
            if (now_ms - state_since_ > HCI_CROSS_WINDOW_MS) {
                state_ = CounterState::NoMotion;
            } else if (a) {
                state_ = CounterState::Backwards;
                state_since_ = now_ms;
            }
            break;

        case CounterState::Forwards:
            if ((!a && !b) || now_ms - state_since_ > HCI_CROSS_HOLD_MS) {
                if (!a && !b) {
                    ++count_;
                }
                state_ = CounterState::NoMotion;
            }
            break;

        case CounterState::Backwards:
            if ((!a && !b) || now_ms - state_since_ > HCI_CROSS_HOLD_MS) {
                if (!a && !b) {
                    --count_;
                }
                state_ = CounterState::NoMotion;
            }
            break;
    }
}

void DirectionalCounter::reset() {
    count_ = 0;
    state_ = CounterState::NoMotion;
}

const char* DirectionalCounter::stateName(CounterState state) {
    switch (state) {
        case CounterState::NoMotion:
            return "no_motion";
        case CounterState::PossibleForward:
            return "possible_forward";
        case CounterState::PossibleBackward:
            return "possible_backward";
        case CounterState::Forwards:
            return "forwards";
        case CounterState::Backwards:
            return "backwards";
    }
    return "unknown";
}

}  // namespace hci

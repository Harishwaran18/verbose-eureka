#pragma once

#include <stdint.h>

#include "hci_config.h"

#if HCI_SENSOR_TOF
#include <VL53L1X.h>
#endif

namespace hci {

// Debounced digital PIR input.
class MotionDetector {
  public:
    void begin(uint8_t pin, bool active_high = true);
    bool update(uint32_t now_ms);
    bool motion() const { return motion_; }
    uint32_t lastMotionMs() const { return last_motion_ms_; }

  private:
    uint8_t pin_ = 0;
    bool active_high_ = true;
    bool motion_ = false;
    bool raw_last_ = false;
    uint32_t raw_change_ms_ = 0;
    uint32_t last_motion_ms_ = 0;
};

// Two-channel presence sensor. Backend is selected at build time:
//   HCI_SENSOR_TOF=1  two VL53L1X time-of-flight sensors
//   HCI_SENSOR_TOF=0  two LED-as-light-sensor channels (2005 hardware)
class CounterSensors {
  public:
    bool begin();
    void update(uint32_t now_ms);
    bool triggered(uint8_t channel) const;
    int raw(uint8_t channel) const;
    void recalibrate();
    void setThreshold(uint16_t mm) { threshold_mm_ = mm; }
    bool healthy() const { return healthy_; }

  private:
    bool healthy_ = true;
    bool trig_[2] = {false, false};
    int raw_[2] = {0, 0};
    uint8_t streak_[2] = {0, 0};
    uint16_t threshold_mm_ = HCI_TOF_THRESHOLD_MM;

#if HCI_SENSOR_TOF
    VL53L1X tof_a_;
    VL53L1X tof_b_;
#else
    int baseline_[2] = {0, 0};
    int delta_[2] = {0, 0};
#endif
};

enum class CounterState : uint8_t {
    NoMotion = 0,
    PossibleForward,
    PossibleBackward,
    Forwards,
    Backwards,
};

// Directional crossing detector, a direct port of the 2005 ADCStateMachine.
class DirectionalCounter {
  public:
    explicit DirectionalCounter(int32_t initial = 0) : count_(initial) {}

    void update(bool a, bool b, uint32_t now_ms);
    int32_t count() const { return count_; }
    void setCount(int32_t value) { count_ = value; }
    void reset();
    CounterState state() const { return state_; }
    static const char* stateName(CounterState state);

  private:
    int32_t count_ = 0;
    CounterState state_ = CounterState::NoMotion;
    uint32_t state_since_ = 0;
    uint32_t last_update_ = 0;
};

}  // namespace hci

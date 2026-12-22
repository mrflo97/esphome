#pragma once

#include "esphome/components/switch/switch.h"
#include "esphome/core/component.h"
#include "esphome/core/preferences.h"

namespace esphome::thread_wifi_switch {

struct SavedMode {
  bool wifi;
  /// 0: confirmed; otherwise the number of boots in a mode that Home Assistant has not reached yet, plus one
  uint8_t trial;
} __attribute__((packed));

class ThreadWifiSwitch : public switch_::Switch, public Component {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  /// Before Wi-Fi and Thread read their enable_on_boot
  float get_setup_priority() const override { return setup_priority::DATA; }

  void set_timeout_ms(uint32_t timeout) { this->timeout_ = timeout; }
  void set_busy(bool (*busy)()) { this->busy_ = busy; }

 protected:
  void write_state(bool state) override;
  void save_(bool wifi, uint8_t trial);
  void leave_();
  void withdraw_name_();
  void say_goodbye_();
  bool is_busy_() const { return this->busy_ != nullptr && this->busy_(); }

  ESPPreferenceObject pref_;
  bool (*busy_)(){nullptr};
  uint32_t timeout_{0};
  bool wifi_{false};
  bool trial_{false};
  bool rebooting_{false};
  bool goodbye_{false};
};

}  // namespace esphome::thread_wifi_switch

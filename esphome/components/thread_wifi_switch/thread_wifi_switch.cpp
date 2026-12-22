#include "thread_wifi_switch.h"

#include "esphome/components/api/api_server.h"
#include "esphome/components/openthread/openthread.h"
#include "esphome/components/wifi/wifi_component.h"
#include "esphome/core/application.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

#include <mdns.h>

namespace esphome::thread_wifi_switch {

static const char *const TAG = "thread_wifi_switch";
static constexpr uint32_t PREF_KEY = 0x7E57A1F3;
// Boots a new mode gets, in case something else restarts the device before the timeout
static constexpr uint8_t MAX_TRIAL_BOOTS = 3;
static constexpr uint32_t PUBLISH_DELAY_MS = 500;
static constexpr uint32_t GOODBYE_POLL_MS = 50;
static constexpr uint32_t GOODBYE_TIMEOUT_MS = 5000;
static constexpr uint32_t SIGN_OFF_TIMEOUT_MS = 10000;
// mDNS caches drop a withdrawn record after one second
static constexpr uint32_t WITHDRAW_SETTLE_MS = 1500;
static constexpr uint32_t WITHDRAW_ID = 0;
static constexpr uint32_t GOODBYE_ID = 1;

static ThreadWifiSwitch *global_switch;  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static const char *mode_name(bool wifi) { return wifi ? "Wi-Fi" : "Thread"; }

void ThreadWifiSwitch::setup() {
  global_switch = this;
  this->pref_ = global_preferences->make_preference<SavedMode>(PREF_KEY, true);
  SavedMode saved{};
  if (this->pref_.load(&saved)) {
    this->wifi_ = saved.wifi;
    if (saved.trial > MAX_TRIAL_BOOTS) {
      ESP_LOGE(TAG, "%s never reached Home Assistant, going back", mode_name(this->wifi_));
      this->wifi_ = !this->wifi_;
      this->save_(this->wifi_, 0);
    } else if (saved.trial > 0) {
      this->trial_ = true;
      this->save_(this->wifi_, saved.trial + 1);
    }
  }
  wifi::global_wifi_component->set_enable_on_boot(this->wifi_);
  openthread::global_openthread_component->set_enable_on_boot(!this->wifi_);
  this->publish_state(this->wifi_);
}

void ThreadWifiSwitch::loop() {
  if (!this->trial_ || this->rebooting_) {
    this->disable_loop();
    return;
  }
  // Only Home Assistant subscribes to states; a log viewer does not prove that it can connect
  if (api::global_api_server->is_connected_with_state_subscription()) {
    ESP_LOGI(TAG, "%s confirmed by Home Assistant", mode_name(this->wifi_));
    this->trial_ = false;
    this->save_(this->wifi_, 0);
    return;
  }
  if (millis() < this->timeout_ || this->is_busy_())
    return;
  ESP_LOGE(TAG, "No Home Assistant over %s, going back to %s", mode_name(this->wifi_), mode_name(!this->wifi_));
  this->save_(!this->wifi_, 0);
  this->leave_();
}

void ThreadWifiSwitch::write_state(bool state) {
  if (state == this->wifi_ || this->rebooting_ || this->is_busy_()) {
    if (state != this->wifi_)
      ESP_LOGW(TAG, "Not switching: busy");
    this->publish_state(this->rebooting_ ? !this->wifi_ : this->wifi_);
    return;
  }
  ESP_LOGI(TAG, "Switching to %s", mode_name(state));
  this->save_(state, 1);
  this->publish_state(state);
  this->leave_();
}

// Order matters for Home Assistant: while it is connected it ignores address changes, and once it is not, it takes any
// address it finds in its mDNS cache, even one that no longer answers. So: withdraw the name, disconnect, reboot.
void ThreadWifiSwitch::leave_() {
  this->rebooting_ = true;
  // Leave time for the switch state to go out
  this->set_timeout(PUBLISH_DELAY_MS, [this]() { this->withdraw_name_(); });
}

void ThreadWifiSwitch::withdraw_name_() {
  if (this->wifi_) {
    // Renaming withdraws the services with their address records, mdns_free() alone leaves the addresses in the caches
    mdns_hostname_set((App.get_name() + "-off").c_str());
    mdns_free();
    this->set_timeout(WITHDRAW_ID, WITHDRAW_SETTLE_MS, [this]() { this->say_goodbye_(); });
    return;
  }
  auto *thread = openthread::global_openthread_component;
  if (!thread->is_connected()) {
    this->say_goodbye_();
    return;
  }
  // The border router keeps announcing the Thread address until the registration is removed
  this->set_timeout(WITHDRAW_ID, SIGN_OFF_TIMEOUT_MS, [this]() { this->say_goodbye_(); });
  thread->on_factory_reset([]() {
    global_switch->set_timeout(WITHDRAW_ID, WITHDRAW_SETTLE_MS, []() { global_switch->say_goodbye_(); });
  });
}

void ThreadWifiSwitch::say_goodbye_() {
  if (this->goodbye_)
    return;
  this->goodbye_ = true;
  // A reboot tears Thread down before the disconnect request is out, so disconnect while the network still works
  api::global_api_server->on_shutdown();
  const uint32_t start = millis();
  this->set_interval(GOODBYE_ID, GOODBYE_POLL_MS, [start]() {
    if (!api::global_api_server->is_connected() || millis() - start > GOODBYE_TIMEOUT_MS)
      App.safe_reboot();
  });
}

void ThreadWifiSwitch::save_(bool wifi, uint8_t trial) {
  SavedMode saved{wifi, trial};
  if (!this->pref_.save(&saved) || !global_preferences->sync())
    ESP_LOGE(TAG, "Saving the mode failed");
}

void ThreadWifiSwitch::dump_config() {
  LOG_SWITCH("", "Thread/Wi-Fi Switch", this);
  ESP_LOGCONFIG(TAG,
                "  Mode: %s%s\n"
                "  Timeout: %" PRIu32 " s",
                mode_name(this->wifi_), this->trial_ ? " (on trial)" : "", this->timeout_ / 1000);
}

}  // namespace esphome::thread_wifi_switch

#pragma once

#include "esphome/core/component.h"
#include "journal.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include <functional>
#include <string>

namespace esphome::meshcore_storage {

class Storage : public Component {
 public:
  void configure(int clk, int mosi, int miso, int cs, int reserve, int days, int stats, int diagnostics) {
    clk_ = clk;
    mosi_ = mosi;
    miso_ = miso;
    cs_ = cs;
    reserve_ = reserve;
    days_ = days;
    stats_days_ = stats;
    diagnostic_days_ = diagnostics;
  }
  void setup() override;
  void loop() override;
  float get_setup_priority() const override { return setup_priority::LATE; }

  bool save_profile(unsigned slot, const uint8_t *packet, std::function<void(bool)> done);
  bool append(const Record &row);
  bool can_append() const { return requests_ && uxQueueSpacesAvailable(requests_) > 1; }
  bool log_sample(const char *category, const std::string &text, uint32_t ts);
  bool load(const std::string &key, uint32_t offset = 0, uint8_t filter = 0, const std::string &query = {},
            uint32_t channels = UINT32_MAX) {
    return submit_(Op::LOAD, key, offset, filter, query, channels);
  }
  bool mark_read(const std::string &key = "") { return submit_(Op::READ, key); }
  bool save_flags(const std::string &key, uint8_t flags) { return submit_(Op::FLAGS, key, flags); }
  bool export_chat(const std::string &key) { return submit_(Op::EXPORT, key); }
  bool clear_chat(const std::string &key) { return submit_(Op::CLEAR, key); }
  bool rebuild() { return submit_(Op::REBUILD, ""); }
  bool self_test() { return submit_(Op::TEST, ""); }
  bool unmount() { return submit_(Op::UNMOUNT, ""); }
  bool remount() { return submit_(Op::REMOUNT, ""); }
  void on_record(std::function<void(const Record &, bool)> fn) { callback_ = std::move(fn); }

  const char *progress() const { return activity_; }
  const char *take_result() {
    auto result = result_;
    result_ = nullptr;
    return result;
  }
  bool mounted() const { return view_.mounted; }
  uint32_t unread_direct() const { return view_.direct; }
  uint32_t unread_channel() const { return view_.channel; }
  uint32_t alert_direct() const { return view_.alert_direct; }
  uint32_t alert_channel() const { return view_.alert_channel; }
  uint32_t total_mb() const { return view_.total; }
  uint32_t free_mb() const { return view_.free; }
  uint32_t used_mb() const { return view_.total - view_.free; }
  float usage() const { return view_.total ? 100.0f * used_mb() / view_.total : 0; }
  uint32_t errors() const { return view_.errors + dropped_; }
  uint32_t messages() const { return view_.messages; }
  uint32_t contacts() const { return view_.contacts; }
  uint32_t last_write() const { return view_.last; }
  uint32_t stack_min() const { return view_.stack_min; }
  const char *status() const { return view_.status; }
  uint16_t channel_days() const { return days_; }
  uint16_t reserve_mb() const { return reserve_; }

 protected:
  enum class Op : uint8_t { APPEND, LOAD, READ, FLAGS, EXPORT, CLEAR, REBUILD, UNMOUNT, REMOUNT, LOG, TEST, PROFILE_WRITE };
  struct Request { Record row; uint32_t arg; Op op; bool tracked{}; };
  struct Reply { Record row; bool live; bool profile{}; };
  std::function<void(bool)> profile_done_;
  struct Stats {
    bool mounted{};
    uint32_t completed{};
    const char *outcome{};
    uint32_t total{}, free{}, messages{}, contacts{}, direct{}, channel{}, errors{}, last{};
    uint32_t alert_direct{}, alert_channel{}, stack_min{};
    const char *status{"Starting"};
  };
  Stats view_{};
  const char *activity_{}, *result_{};
  uint32_t dropped_{};
  QueueHandle_t requests_{}, replies_{}, snapshots_{};
  uint16_t days_{365}, reserve_{64}, stats_days_{90}, diagnostic_days_{7};
  int clk_{18}, mosi_{23}, miso_{19}, cs_{5};
  std::function<void(const Record &, bool)> callback_;
  bool submit_(Op op, const std::string &key, uint32_t arg = 0, uint8_t filter = 0, const std::string &query = {},
               uint32_t channels = UINT32_MAX);
  void run_();

  // Worker-only state. The ESPHome loop only touches snapshots from the queues.
  Stats state_{};
  Record cache_[4]{};
  bool volatile_[4]{};
  uint8_t slots_{};
  bool paused_{}, fault_{};
  void emit_(const Record &row, bool live);
  void service_(Request &req);
  void remember_(const Record &row, bool unsaved);
  void cached_(Request &req);
  void store_(Record &row);
  void adjust_(const Record &row, int64_t diff);
  void log_(Record &row);
  void test_();
  void modify_(const Request &req, bool contact);
  void page_(bool contacts, uint32_t offset, uint8_t filter, const char *query, bool archive, uint32_t channels);
  void history_(const char *key, uint32_t &offset, bool exporting, const char *query = "", uint8_t filter = 0,
                Record *batch = nullptr);
  bool serve_writes_(Journal *journal = nullptr, const char *path = nullptr);
  void recount_(bool read_all = false);
  void capacity_();
  bool writable_() const { return state_.mounted && state_.free > reserve_; }
  bool persist_(const char *path, Frame &frame);
  void error_(const char *reason, bool detach = false);
};

}  // namespace esphome::meshcore_storage

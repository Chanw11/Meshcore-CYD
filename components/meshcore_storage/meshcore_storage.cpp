#include "profile_file.h"
#include "meshcore_storage.h"
#include "driver/sdspi_host.h"
#include "driver/spi_master.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include "freertos/task.h"
#include <ctime>
#include <fcntl.h>
#include <strings.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

namespace esphome::meshcore_storage {
namespace {
constexpr char ROOT[] = "/sd/meshcore";
const auto &CHATS = archive_paths.chats;
const auto &PEOPLE = archive_paths.people;
const auto &EXPORTS = archive_paths.exports;
const auto &LOGS = archive_paths.logs;

bool is_log(const char *key) {
  return !strcmp(key, "antenna") || !strcmp(key, "statistics") || !strcmp(key, "diagnostics");
}

void filename(char (&path)[64], uint32_t hash, bool contact = false) {
  snprintf(path, sizeof(path), "%s/%08x.mc1", contact ? PEOPLE : CHATS, unsigned(hash));
}

bool directory(const char *dir) {
  if (mkdir(dir, 0755) == 0) return true;
  struct stat info{};
  return errno == EEXIST && !stat(dir, &info) && S_ISDIR(info.st_mode);
}

// Only generated hexadecimal names with a matching, valid journal are owned.
template<typename Fn> bool scan(bool contacts, Fn fn, const uint8_t *remaining = nullptr) {
  DIR *dir = opendir(contacts ? PEOPLE : CHATS);
  if (!dir) return false;
  bool ok = true;
  unsigned int index = 0;
  while (auto *entry = readdir(dir)) {
    if (remaining && !*remaining) break;
    if (++index % 8 == 0) vTaskDelay(1);
    if (strlen(entry->d_name) != 12 || strcasecmp(entry->d_name + 8, ".mc1")) continue;
    unsigned hash;
    if (sscanf(entry->d_name, "%8x", &hash) != 1) continue;
    char path[64];
    filename(path, hash, contacts);
    if (strcasecmp(entry->d_name, strrchr(path, '/') + 1)) continue;
    Frame frame{};
    if (Journal::tail(path, frame) != Result::OK || key_id(frame.row.key) != hash ||
        bool(frame.row.flags & CONTACT) != contacts) {
      ok = false;
      continue;
    }
    fn(path, hash, frame);
  }
  return closedir(dir) == 0 && ok;
}

void quote(FILE *out, const char *value) {
  fputc('"', out);
  while (*value) {
    auto c = static_cast<unsigned char>(*value++);
    if (c < 32)
      fprintf(out, "\\u%04x", unsigned(c));
    else {
      if (c == '"' || c == '\\') fputc('\\', out);
      fputc(c, out);
    }
  }
  fputc('"', out);
}
}  // namespace

void Storage::setup() {
  requests_ = xQueueCreate(4, sizeof(Request));
  replies_ = xQueueCreate(1, sizeof(Reply));
  snapshots_ = xQueueCreate(1, sizeof(Stats));
  if (!requests_ || !replies_ || !snapshots_ ||
      xTaskCreate([](void *arg) { static_cast<Storage *>(arg)->run_(); },
                  "mc_sd", 9216, this, 1, nullptr) != pdPASS) {
    if (requests_) vQueueDelete(requests_);
    if (replies_) vQueueDelete(replies_);
    if (snapshots_) vQueueDelete(snapshots_);
    requests_ = replies_ = snapshots_ = nullptr;
    view_.status = "Insufficient RAM";
    ++view_.errors;
  }
}

void Storage::loop() {
  if (!requests_) return;
  auto previous = view_.completed;
  if (xQueueReceive(snapshots_, &view_, 0) && previous != view_.completed) {
    activity_ = nullptr;
    result_ = view_.outcome;
  }
  Reply result;
  if (xQueueReceive(replies_, &result, 0)) {
    if (result.profile) {
      auto done = std::move(profile_done_);
      if (done) done(result.live);
    } else if (callback_) callback_(result.row, result.live);
  }
}

bool Storage::append(const Record &row) {
  if (!row.valid() || is_log(row.key) || !strcmp(row.key, "contacts") ||
      !strcmp(row.key, "graph") || !strcmp(row.key, "archive")) return false;
  Request req{row, 0, Op::APPEND};
  if (requests_ && xQueueSend(requests_, &req, 0)) return true;
  ++dropped_;
  return false;
}

bool Storage::log_sample(const char *category, const std::string &text, uint32_t ts) {
  Request req{};
  if (!category || !is_log(category) || !mounted() || usage() >= 90 ||
      free_mb() <= reserve_ || text.empty() || text.size() >= sizeof(req.row.text) ||
      !requests_ || uxQueueSpacesAvailable(requests_) < 2) return false;
  req.op = Op::LOG;
  strcpy(req.row.key, category);
  memcpy(req.row.text, text.c_str(), text.size() + 1);
  req.row.ts = ts;
  req.row.flags = HISTORICAL;
  return xQueueSend(requests_, &req, 0);
}

void Storage::log_(Record &row) {
  if (!writable_() || state_.free * 10 <= state_.total || !is_log(row.key)) return;
  char path[64];
  snprintf(path, sizeof(path), "%s/%.12s.mc1", LOGS, row.key);
  Frame frame{};
  auto result = Journal::tail(path, frame, row.key);
  if (result != Result::OK && result != Result::ABSENT) {
    error_("Log unavailable", result == Result::IO);
    return;
  }
  frame.push(row);
  persist_(path, frame);
}

void Storage::test_() {
  constexpr auto path = "/sd/meshcore/verify.tmp";
  if (!writable_()) {
    error_("SD not writable");
    return;
  }
  // Never touch an existing file, even one left by an interrupted test.
  int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);
  if (fd < 0) {
    error_("Cannot create test file");
    return;
  }
  Frame sample{};
  strcpy(sample.row.key, "self-test");
  sample.count = 1;
  sample.magic = 0x3144434d;
  sample.checksum = crc32(&sample, sizeof(sample) - 4);
  bool ok = write(fd, &sample, sizeof(sample)) == sizeof(sample);
  ok = (close(fd) == 0) && ok;
  sample = {};
  ok = ok && Journal::tail(path, sample, "self-test") == Result::OK;
  if (ok && unlink(path) == 0) {
    state_.last = ::time(nullptr);
    state_.status = "SD test passed";
  } else {
    error_("SD test failed");
  }
}

bool Storage::submit_(Op op, const std::string &key, uint32_t arg, uint8_t filter, const std::string &query,
                      uint32_t channels) {
  Request req{};
  if (key.size() >= sizeof(req.row.key) || key.find('\0') != std::string::npos) return false;
  if (query.size() >= sizeof(req.row.text) || query.find('\0') != std::string::npos) return false;
  memcpy(req.row.key, key.c_str(), key.size() + 1);
  memcpy(req.row.text, query.c_str(), query.size() + 1);
  req.arg = arg;
  req.row.flags = filter;
  if (op == Op::LOAD) req.row.id = channels;
  req.op = op;
  const char *label = nullptr;
  switch (op) {
    case Op::EXPORT: label = "Exporting chat"; break;
    case Op::CLEAR: label = "Clearing history"; break;
    case Op::FLAGS: label = "Saving options"; break;
    case Op::READ: if (key.empty()) label = "Marking read"; break;
    case Op::REBUILD: label = "Indexing SD"; break;
    case Op::UNMOUNT: label = "Unmounting SD"; break;
    case Op::REMOUNT: label = "Mounting SD"; break;
    case Op::TEST: label = "Testing SD"; break;
    default: break;
  }
  if (label && activity_) return false;
  req.tracked = label != nullptr;
  if (requests_ && xQueueSend(requests_, &req, 0)) {
    if (label) activity_ = label;
    return true;
  }
  ++dropped_;
  return false;
}

void Storage::emit_(const Record &row, bool live) {
  if (!live && row.key[0]) {
    if (!slots_) return;
    --slots_;
  }
  Reply result{row, live};
  xQueueOverwrite(snapshots_, &state_);
  xQueueSend(replies_, &result, portMAX_DELAY);
}

void Storage::error_(const char *reason, bool detach) {
  ++state_.errors;
  state_.status = reason;
  fault_ |= detach;
}

void Storage::capacity_() {
  uint64_t total = 0, free_bytes = 0;
  if (esp_vfs_fat_info("/sd", &total, &free_bytes) != ESP_OK || !total || total < free_bytes) {
    error_("Capacity error", true);
    return;
  }
  state_.total = total >> 20;
  state_.free = free_bytes >> 20;
  state_.status = state_.free <= reserve_ ? "Reserve reached" :
                  free_bytes <= total / 10 ? "90% full" :
                  free_bytes <= total / 5 ? "80% full" : "Ready";
}

void Storage::run_() {
  sdmmc_card_t *card = nullptr;
  spi_bus_config_t bus{};
  bus.mosi_io_num = mosi_;
  bus.miso_io_num = miso_;
  bus.sclk_io_num = clk_;
  bus.quadwp_io_num = bus.quadhd_io_num = -1;
  bool bus_ready = spi_bus_initialize(SPI3_HOST, &bus, SPI_DMA_CH_AUTO) == ESP_OK;
  if (!bus_ready) error_("SPI3 unavailable");
  sdmmc_host_t host = SDSPI_HOST_DEFAULT();
  host.slot = SPI3_HOST;
  host.max_freq_khz = 10000;
  sdspi_device_config_t pins = SDSPI_DEVICE_CONFIG_DEFAULT();
  pins.host_id = SPI3_HOST;
  pins.gpio_cs = static_cast<gpio_num_t>(cs_);
  esp_vfs_fat_mount_config_t cfg{};
  cfg.max_files = 3;
  cfg.format_if_mount_failed = false;
  TickType_t checked = 0;
  bool immediate = true;
  uint32_t prior_errors = 0;
  bool report = false;
  Request req{};
  while (true) {
    const auto now = xTaskGetTickCount();
    if (card && (paused_ || fault_ || immediate)) {
      if (esp_vfs_fat_sdcard_unmount("/sd", card) != ESP_OK) {
        error_("Unmount failed");
        // IDF may release the card before unregistering the VFS fails.
        // Never retry an unmount with a potentially freed card pointer.
        bus_ready = false;
      }
      card = nullptr;
      state_.mounted = false;
      state_.total = state_.free = 0;
      state_.direct = state_.channel = state_.alert_direct = state_.alert_channel = 0;
      for (const auto &row : cache_)
        if (row.flags & UNREAD) adjust_(row, 1);
      checked = now;
      fault_ = false;
    }
    if (paused_ && bus_ready) {
      state_.status = "Unmounted";
    } else if (bus_ready && (immediate || now - checked >= pdMS_TO_TICKS(card ? 15000 : 30000))) {
      checked = now;
      if (!card) {
        sdmmc_card_t *found = nullptr;
        if (esp_vfs_fat_sdspi_mount("/sd", &host, &pins, &cfg, &found) == ESP_OK) {
          card = found;
          if (directory(ROOT) && directory(archive_paths.root) && directory(CHATS) &&
              directory(PEOPLE) && directory(EXPORTS) && directory(LOGS)) {
            state_.mounted = true;
            capacity_();
            recount_();
          } else {
            error_("Directory error", true);
          }
        } else {
          error_("No card or FAT error");
        }
      } else if (sdmmc_get_status(card) != ESP_OK) {
        error_("Card removed", true);
      } else {
        capacity_();
      }
    }
    immediate = false;
    // Report after the worker actually finishes, including mount transitions.
    if (report) {
      report = false;
      ++state_.completed;
      if (state_.errors != prior_errors) state_.outcome = state_.status;
      else switch (req.op) {
        case Op::EXPORT: state_.outcome = "Chat exported"; break;
        case Op::CLEAR: state_.outcome = "History cleared"; break;
        case Op::FLAGS: state_.outcome = state_.mounted ? "Settings saved" : "Updated in RAM"; break;
        case Op::READ: state_.outcome = "Marked read"; break;
        case Op::REBUILD: state_.outcome = state_.mounted ? "Index rebuilt" : "SD offline"; break;
        case Op::UNMOUNT: state_.outcome = "SD unmounted"; break;
        case Op::REMOUNT: state_.outcome = state_.mounted ? "SD mounted" : "SD offline"; break;
        default: state_.outcome = state_.status; break;
      }
    }
    state_.stack_min = uxTaskGetStackHighWaterMark(nullptr);
    xQueueOverwrite(snapshots_, &state_);
    if (fault_ && card) continue;
    if (xQueueReceive(requests_, &req, pdMS_TO_TICKS(500))) {
      report = req.tracked;
      prior_errors = state_.errors;
      if (req.op == Op::UNMOUNT || req.op == Op::REMOUNT) {
        paused_ = req.op == Op::UNMOUNT;
        immediate = true;
      } else {
        service_(req);
      }
    }
  }
}

bool Storage::persist_(const char *path, Frame &frame) {
  if (!writable_()) {
    error_("Reserve reached");
    return false;
  }
  if (!Journal::append(path, frame)) {
    error_("Write failed", true);
    return false;
  }
  state_.last = ::time(nullptr);
  return true;
}

void Storage::remember_(const Record &row, bool unsaved) {
  if ((!state_.mounted || volatile_[3]) && (cache_[3].flags & UNREAD)) adjust_(cache_[3], -1);
  memmove(volatile_ + 1, volatile_, sizeof(bool) * 3);
  volatile_[0] = unsaved;
  memmove(cache_ + 1, cache_, sizeof(Record) * 3);
  cache_[0] = row;
}

void Storage::adjust_(const Record &row, int64_t diff) {
  auto &total = (row.flags & DIRECT) ? state_.direct : state_.channel;
  auto &alerts = (row.flags & DIRECT) ? state_.alert_direct : state_.alert_channel;
  total = diff + total < 0 ? 0 : total + diff;
  if (!(row.flags & MUTED)) alerts = diff + alerts < 0 ? 0 : alerts + diff;
}

// Direct BLE messages carry only a six-byte key prefix. Resolve it against
// verified local contacts before choosing a journal. Leave ambiguous prefixes
// alone and never associate an unknown sender by display name.
static void resolve_direct(Record &row) {
  if (!(row.flags & DIRECT) || (row.flags & CONTACT) || strlen(row.key) != 12) return;
  char key[sizeof(row.key)]{}, name[sizeof(row.name)]{};
  unsigned matches = 0;
  bool valid = scan(true, [&](const char *, uint32_t, const Frame &f) {
    if (strlen(f.row.key) == 64 && !strncasecmp(row.key, f.row.key, 12)) {
      ++matches;
      memcpy(key, f.row.key, sizeof(key));
      memcpy(name, f.row.name, sizeof(name));
    }
  });
  if (valid && matches == 1) {
    if (name[0] && !strcmp(row.key, row.sender)) memcpy(row.sender, name, sizeof(name));
    if (name[0] && !strcmp(row.key, row.name)) memcpy(row.name, name, sizeof(name));
    memcpy(row.key, key, sizeof(key));
  }
}

void Storage::store_(Record &row) {
  if (state_.mounted) resolve_direct(row);
  const bool contact = row.flags & CONTACT;
  if (row.flags & (CONTACT | HISTORICAL | OUTGOING)) row.flags &= ~UNREAD;
  bool found_flags = false;
  for (const auto &old : cache_) {
    if (strcmp(row.key, old.key)) continue;
    if (row.id && old.id == row.id && !((old.flags ^ row.flags) & CONTACT)) return;
    if (!found_flags) row.flags = (row.flags & ~PREFERENCES) | (old.flags & PREFERENCES);
    found_flags = true;
  }
  bool stored = false;
  if (state_.mounted) {
    char path[64];
    filename(path, key_id(row.key), contact);
    Frame f{};
    auto result = Journal::tail(path, f, row.key);
    if (result == Result::ABSENT || result == Result::OK) {
      if (contact ? row.id && row.id == f.row.id : f.duplicate(row.id)) return;
      if (result == Result::ABSENT) {
        char other[64];
        filename(other, key_id(row.key), !contact);
        if (Journal::tail(other, f, row.key) == Result::OK)
          row.flags = (row.flags & ~PREFERENCES) | (f.row.flags & PREFERENCES);
        f = {};
      }
      f.push(row);
      row = f.row;
      stored = persist_(path, f);
      if (stored) {
        if (!contact) ++state_.messages;
        else if (result == Result::ABSENT) ++state_.contacts;
      }
    } else {
      error_("Archive read error", result == Result::IO);
    }
  }
  remember_(row, !stored);
  if (row.flags & UNREAD) adjust_(row, 1);
  emit_(row, true);
}

void Storage::recount_(bool read_all) {
  state_.contacts = state_.messages = state_.direct = state_.channel = 0;
  state_.alert_direct = state_.alert_channel = 0;
  for (int i = 0; i < 4; ++i)
    if (volatile_[i] && (cache_[i].flags & UNREAD)) adjust_(cache_[i], 1);
  if (!scan(true, [&](const char *, uint32_t, Frame &) { ++state_.contacts; }))
    error_("Damaged contact index");
  if (!scan(false, [&](const char *path, uint32_t, Frame &frame) {
        state_.messages += frame.count;
        if (read_all && frame.unread && !fault_) {
          auto saved = frame.unread;
          frame.mark_read();
          if (!persist_(path, frame)) frame.unread = saved;
        }
        adjust_(frame.row, frame.unread);
      }))
    error_("Damaged chat index");
}

void Storage::modify_(const Request &req, bool contact) {
  char path[64];
  filename(path, key_id(req.row.key), contact);
  Frame frame{};
  auto result = Journal::tail(path, frame, req.row.key);
  if (result == Result::ABSENT) return;
  if (result != Result::OK) {
    error_("Archive mismatch", result == Result::IO);
    return;
  }
  const auto count = frame.unread;
  if (req.op == Op::CLEAR && !contact) {
    if (unlink(path) == 0) {
      state_.messages -= frame.count;
      adjust_(frame.row, -int64_t(count));
    } else {
      error_("Clear failed");
    }
  } else if (req.op == Op::READ && count) {
    frame.mark_read();
    if (persist_(path, frame)) adjust_(frame.row, -int64_t(count));
  } else if (req.op == Op::FLAGS && ((frame.row.flags ^ req.arg) & PREFERENCES)) {
    auto old = frame.row.flags;
    frame.preferences(req.arg);
    if (persist_(path, frame)) {
      adjust_(frame.row, count);
      frame.row.flags = old;
      adjust_(frame.row, -int64_t(count));
    }
  }
}

// A long search must not monopolize the worker during a radio burst. Never
// reorder the FIFO or run another navigation request inside this one. Close
// the journal before writes, since FatFs may lock an open reader.
bool Storage::serve_writes_(Journal *journal, const char *path) {
  if (fault_) return false;
  if (!uxQueueMessagesWaiting(requests_)) return true;
  Request next;
  bool paused = false;
  for (int n = 0; n < 4 && xQueuePeek(requests_, &next, 0); ++n) {
    if (next.op != Op::APPEND && next.op != Op::LOG) break;
    if (journal && !paused) {
      journal->close();
      paused = true;
    }
    if (!xQueueReceive(requests_, &next, 0)) break;
    if (next.op == Op::APPEND) store_(next.row);
    else log_(next.row);
    if (fault_) return false;
  }
  if (paused && !journal->resume(path)) {
    error_("Search interrupted", true);
    return false;
  }
  return true;
}

void Storage::page_(bool contacts, uint32_t offset, uint8_t filter, const char *query, bool archive, uint32_t channels) {
  // Keep only four ranked references. Later pages trade extra directory
  // scans for a constant footprint even on cards with thousands of contacts.
  struct Rank {
    bool pinned;
    uint32_t ts, hash;
    bool before(const Rank &b) const {
      if (pinned != b.pinned) return pinned;
      return ts != b.ts ? ts > b.ts : hash > b.hash;
    }
  };
  Rank cursor{};
  bool has_cursor = false;
  const auto now = uint32_t(::time(nullptr));
  while (slots_) {
    Rank best[4]{};
    unsigned size = 0;
    if (!scan(contacts, [&](const char *path, uint32_t hash, Frame &frame) {
          if (!serve_writes_()) return;
          if (frame.unread) frame.row.flags |= UNREAD;
          if (!archive && !directory_visible(frame.row, contacts, filter, channels)) return;
          if (!matches(frame.row, filter)) return;
          if (contacts && filter == 6 ? !channel_match(frame.row, channels, query) : !search_match(frame.row, query))
            return;
          if (!archive && !frame.unread && expired(frame.row, now, days_)) return;
          for (int i = 0; i < 4; ++i)
            if (!archive && volatile_[i] && !strcmp(cache_[i].key, frame.row.key) &&
                bool(cache_[i].flags & CONTACT) == contacts) return;
          Rank item{bool(frame.row.flags & PINNED), frame.row.ts, hash};
          if (archive) {
            struct stat info{};
            if (stat(path, &info) || info.st_size < 0) {
              error_("Journal size unavailable");
              return;
            }
            item = {false, uint32_t(info.st_size), hash};
          }
          if (has_cursor && !cursor.before(item)) return;
          unsigned pos = 0;
          while (pos < size && best[pos].before(item)) ++pos;
          if (pos == 4) return;
          if (size < 4) ++size;
          for (unsigned i = size - 1; i > pos; --i) best[i] = best[i - 1];
          best[pos] = item;
        }))
      error_("Index skipped errors");
    if (fault_) return;
    for (unsigned i = 0; i < size && slots_; ++i) {
      cursor = best[i];
      has_cursor = true;
      if (offset) {
        --offset;
        continue;
      }
      char path[64];
      filename(path, cursor.hash, contacts);
      Frame item{};
      if (Journal::tail(path, item) != Result::OK) {
        error_("Page read error", true);
        return;
      }
      if (item.unread) item.row.flags |= UNREAD;
      if (contacts && filter == 6) {
        // Join the selected channel page to its latest message without
        // changing the stored contact or opening the conversation.
        Frame last{};
        filename(path, cursor.hash, false);
        item.row.ts = 0;
        item.row.text[0] = 0;
        item.row.meta[0] = 0;
        if (Journal::tail(path, last, item.row.key) == Result::OK) {
          item.row.ts = last.row.ts;
          snprintf(item.row.text, sizeof(item.row.text), "%.34s: %.148s",
                   last.row.flags & OUTGOING ? "You" : last.row.sender, last.row.text);
          if (last.unread) item.row.flags |= UNREAD;
          snprintf(item.row.meta, sizeof(item.row.meta), "%u new", unsigned(last.unread));
        }
      }
      if (archive) {
        item.row.id = cursor.ts;
        snprintf(item.row.text, sizeof(item.row.text), "%u messages / %u unread", unsigned(item.count),
                 unsigned(item.unread));
      }
      emit_(item.row, false);
    }
    if (size < 4) break;
  }
}

void Storage::history_(const char *key, uint32_t &offset, bool exporting, const char *query, uint8_t filter,
                       Record *batch) {
  char path[64];
  uint16_t days = days_;
  if (is_log(key)) {
    snprintf(path, sizeof(path), "%s/%.12s.mc1", LOGS, key);
    days = !strcmp(key, "statistics") ? stats_days_ : !strcmp(key, "diagnostics") ? diagnostic_days_ : 0;
  } else {
    filename(path, key_id(key));
  }
  Journal journal;
  auto result = journal.open(path);
  if (result == Result::ABSENT) {
    if (exporting) error_("No saved history");
    return;
  }
  if (result != Result::OK) {
    error_("History unavailable", true);
    return;
  }
  FILE *out = nullptr;
  if (exporting) {
    snprintf(path, sizeof(path), "%s/%08x-%08x.jsonl", EXPORTS, unsigned(key_id(key)), unsigned(::time(nullptr)));
    if (!writable_() || !(out = fopen(path, "wx"))) {
      error_("Export unavailable");
      return;
    }
  }
  Frame frame{};
  DeliveryWindow delivery;
  uint32_t read_to = 0, written = 0, visited = 0;
  uint8_t prefs = 0;
  const auto now = uint32_t(::time(nullptr));
  while ((result = journal.previous(frame, key)) == Result::OK) {
    if (!visited) {
      read_to = frame.read_to;
      prefs = frame.row.flags & PREFERENCES;
    }
    if (++visited % 32 == 0) vTaskDelay(1);
    if (!out && visited % 8 == 0 && !serve_writes_(&journal, path)) return;
    if (frame.control) continue;
    auto &r = frame.row;
    if (frame.count <= read_to) r.flags &= ~UNREAD;
    if (out) {
      fprintf(out, "{\"ts\":%u,\"id\":%u,\"flags\":%u,\"key\":", unsigned(r.ts), unsigned(r.id), unsigned(r.flags));
      quote(out, r.key);
      fputs(",\"name\":", out);
      quote(out, r.name);
      fputs(",\"sender\":", out);
      quote(out, r.sender);
      fputs(",\"text\":", out);
      quote(out, r.text);
      fputs(",\"meta\":", out);
      quote(out, r.meta);
      fputs("}\n", out);
      if (++written % 128 == 0) capacity_();
      if (!writable_() || ferror(out) || fault_) {
        error_("Export interrupted");
        break;
      }
    } else {
      if (!(r.flags & UNREAD) && expired(r, now, days)) continue;
      r.flags = (r.flags & ~PREFERENCES) | prefs;
      if (!matches(r, filter) || !search_match(r, query)) continue;
      if (delivery.superseded(r)) continue;
      SignalPoint point{};
      if (batch && !parse_signal(r, point)) continue;
      if (offset) {
        --offset;
        continue;
      }
      if (batch) {
        add_point(*batch, point);
        if (batch->id < 6) continue;
        emit_(*batch, false);
        *batch = {};
      } else {
        emit_(r, false);
      }
      if (!slots_) break;
    }
  }
  if (batch && batch->id) emit_(*batch, false);
  if (out && fclose(out)) error_("Export close failed");
  if (journal.damaged()) error_("Damaged sector skipped");
  if (result == Result::IO || result == Result::FOREIGN) error_("Read failed", result == Result::IO);
}

void Storage::cached_(Request &req) {
  const char *key = req.row.key;
  bool contacts = !strcmp(key, "contacts");
  DeliveryWindow delivery;
  bool searching = !*key && req.row.text[0];
  auto &offset = req.arg;
  for (unsigned i = 0; i < 4; ++i) {
    Record &r = cache_[i];
    if (!r.key[0]) continue;
    const bool in_memory = !state_.mounted || volatile_[i];
    if (req.op == Op::LOAD && !in_memory) continue;
    if (req.op == Op::LOAD && !searching && (*key == 0 || contacts)) {
      if (!directory_visible(r, contacts, req.row.flags, req.row.id)) continue;
      if (bool(r.flags & CONTACT) != contacts || !matches(r,req.row.flags)) continue;
      bool seen = false;
      for (unsigned j = 0; j < i; ++j)
        if ((!state_.mounted || volatile_[j]) && !strcmp(r.key, cache_[j].key) &&
            !((r.flags ^ cache_[j].flags) & CONTACT)) seen = true;
      if (seen) continue;
    } else if (*key && strcmp(key, r.key)) {
      continue;
    }
    if (req.op == Op::LOAD) {
      if (!contacts && (r.flags & CONTACT)) continue;
      if (searching && !matches(r, req.row.flags)) continue;
      if (contacts && req.row.flags == 6 ? !channel_match(r, req.row.id, req.row.text)
                                         : !search_match(r, req.row.text)) continue;
      if (delivery.superseded(r)) continue;
      if (offset) --offset;
      else emit_(r, false);
    } else if (req.op == Op::FLAGS) {
      if (in_memory && (r.flags & UNREAD)) adjust_(r, -1);
      r.flags = (r.flags & ~PREFERENCES) | (req.arg & PREFERENCES);
      if (in_memory && (r.flags & UNREAD)) adjust_(r, 1);
    } else if (req.op == Op::READ || (req.op == Op::CLEAR && !(r.flags & CONTACT))) {
      if (in_memory && (r.flags & UNREAD)) {
        adjust_(r, -1);
      }
      r.flags &= ~UNREAD;
      if (req.op == Op::CLEAR) r = {};
    }
  }
}

bool Storage::save_profile(unsigned slot, const uint8_t *packet, std::function<void(bool)> done) {
  if (!requests_ || slot > 7 || profile_done_) return false;
  Request req{};
  req.op = Op::PROFILE_WRITE;
  req.arg = slot;
  memcpy(req.row.text, "MC20", 4);
  memcpy(req.row.text + 4, packet, 44);
  if (!xQueueSend(requests_, &req, 0)) return false;
  profile_done_ = std::move(done);
  return true;
}

void Storage::service_(Request &req) {
  auto key = req.row.key;
  switch (req.op) {
    case Op::PROFILE_WRITE: {
      Reply result{};
      result.profile = true;
      char path[] = "/sd/meshcore/radio0.bin";
      path[sizeof(path) - 6] = char('0' + req.arg);
      result.live = writable_() && write_profile(path, req.row.text);
      xQueueSend(replies_, &result, portMAX_DELAY);
      break;
    }
    case Op::TEST:
      test_();
      break;
    case Op::LOG:
      log_(req.row);
      break;
    case Op::APPEND:
      store_(req.row);
      break;
    case Op::LOAD:
      slots_ = 4;
      cached_(req);
      if (state_.mounted && slots_) {
        if (!*key && req.row.text[0]) {
          // Directory order across conversations, newest first within each.
          // Share the skip count across journals and cap output at four rows.
          if (!scan(false, [&](const char *, uint32_t, Frame &tail) {
                if (!serve_writes_()) return;
                history_(tail.row.key, req.arg, false, req.row.text, req.row.flags);
              }, &slots_))
            error_("Search skipped damaged journals");
        } else if (!*key || !strcmp(key, "contacts") || !strcmp(key, "archive")) {
          page_(!strcmp(key, "contacts"), req.arg, req.row.flags, req.row.text, !strcmp(key, "archive"), req.row.id);
        } else if (!strcmp(key, "graph")) {
          // The request is no longer needed. Reuse its payload for graph data.
          req.row = {};
          history_("statistics", req.arg, false, "", 0, &req.row);
        } else {
          history_(key, req.arg, false, req.row.text);
        }
      }
      emit_({}, false);
      break;
    case Op::EXPORT:
      if (state_.mounted && *key) history_(key, req.arg, true);
      else error_("No export source");
      break;
    case Op::REBUILD:
      if (state_.mounted) recount_();
      break;
    case Op::READ:
    case Op::FLAGS:
    case Op::CLEAR:
      if (req.op == Op::CLEAR && !state_.mounted) {
        error_("Mount SD to clear");
        break;
      }
      if (!*key && req.op != Op::READ) break;
      cached_(req);
      if (state_.mounted) {
        if (!*key) recount_(true);
        else {
          modify_(req, false);
          if (req.op == Op::FLAGS) modify_(req, true);
        }
      }
      break;
    default:
      break;
  }
}

}  // namespace esphome::meshcore_storage

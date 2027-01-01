#pragma once

// Kept independent of ESPHome so tests exercise the exact on-card codec.
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <cerrno>

namespace esphome::meshcore_storage {

enum Flag : uint8_t {
  DIRECT = 1, OUTGOING = 2, UNREAD = 4, MUTED = 8, FAVORITE = 16,
  PINNED = 32, CONTACT = 64, HISTORICAL = 128, PREFERENCES = MUTED | FAVORITE | PINNED
};

struct Record {
  char key[68], sender[40], text[192], meta[96], name[40];
  uint32_t ts, id;
  uint8_t flags;
  bool valid() const {
    return key[0] && memchr(key, 0, sizeof(key)) && memchr(sender, 0, sizeof(sender)) &&
           memchr(text, 0, sizeof(text)) && memchr(meta, 0, sizeof(meta)) && memchr(name, 0, sizeof(name));
  }
};

inline uint32_t crc32(const void *src, size_t len) {
  auto bytes = static_cast<const uint8_t *>(src);
  uint32_t val = 0xffffffffu;
  while (len--) {
    val ^= *bytes++;
    for (int bit = 0; bit < 8; ++bit)
      val = (val >> 1) ^ ((val & 1) ? 0xedb88320u : 0u);
  }
  return ~val;
}

inline uint32_t key_id(const char *key) { return crc32(key, strlen(key)); }

// A send and its receipts have distinct archive IDs, but share a bubble.
inline bool same_send(const Record &a, const Record &b) {
  return (a.flags & b.flags & OUTGOING) && a.ts == b.ts && !strcmp(a.key, b.key) &&
         !strcmp(a.text, b.text);
}

inline bool replaces_preview(const Record &preview, const Record &row) {
  if (!preview.key[0] || !strncmp(preview.meta, "queued ", 7)) return false;
  return same_send(preview, row);
}

inline bool is_receipt(const Record &row) {
  return (row.flags & OUTGOING) &&
         (!strncmp(row.meta, "repeated ", 9) || !strncmp(row.meta, "delivered ", 10) ||
          !strncmp(row.meta, "unconfirmed ", 12) || !strncmp(row.meta, "ack ", 4));
}

// Scan newest first, before applying pagination. Track only terminal receipts
// and scope this bounded window to a single journal (or the four RAM rows).
struct DeliveryWindow {
  struct Receipt { uint32_t ts, key, body; };
  Receipt recent[8]{};
  unsigned count{}, next{};

  bool superseded(const Record &row) {
    if (!(row.flags & OUTGOING) || !row.ts) return false;
    Receipt r{row.ts, key_id(row.key), key_id(row.text)};
    if (is_receipt(row)) {
      recent[next] = r;
      next = (next + 1) % 8;
      if (count < 8) ++count;
    } else if (!strncmp(row.meta, "accepted ", 9) || !strncmp(row.meta, "submitted ", 10) ||
               !strncmp(row.meta, "sent ", 5)) {
      for (unsigned i = 0; i < count; ++i)
        if (recent[i].ts == r.ts && recent[i].key == r.key && recent[i].body == r.body) return true;
    }
    return false;
  }
};

// Each sector has a self-contained checkpoint. A settings change appends
// a snapshot of the last message, excluded from history by the control bit.
struct Frame {
  Record row;
  uint32_t magic, control, count, unread, read_to, recent[10], checksum;

  bool valid() const {
    return magic == 0x3144434d && control <= 1 && count && unread <= count &&
           read_to <= count && row.valid() && checksum == crc32(this, sizeof(Frame) - 4);
  }
  bool duplicate(uint32_t id) const {
    if (id)
      for (auto previous : recent)
        if (previous == id) return true;
    return false;
  }
  void push(const Record &next) {
    const auto prefs = row.flags & PREFERENCES;
    row = next;
    if (count) row.flags = (row.flags & ~PREFERENCES) | prefs;
    if (row.flags & (OUTGOING | HISTORICAL | CONTACT)) row.flags &= ~UNREAD;
    recent[count % 10] = row.id;
    ++count;
    if (row.flags & UNREAD) ++unread;
    control = 0;
  }
  void preferences(uint8_t flags) {
    row.flags = (row.flags & ~PREFERENCES) | (flags & PREFERENCES);
    control = 1;
  }
  void mark_read() {
    read_to = count;
    unread = 0;
    row.flags &= ~UNREAD;
    control = 1;
  }
  Record summary() const {
    auto copy = row;
    if (unread) copy.flags |= UNREAD;
    return copy;
  }
};
static_assert(sizeof(Frame) == 512);

enum class Result { OK, ABSENT, DAMAGED, IO, FOREIGN };

// Reverse cursor ignores partial sectors and skips corrupt frames. Keys are
// checked after lookup, so a hash collision can never merge conversations.
class Journal {
 public:
  Journal() = default;
  Journal(const Journal &) = delete;
  Journal &operator=(const Journal &) = delete;
  ~Journal() { close(); }
  void close() {
    if (fp_) fclose(fp_);
    fp_ = nullptr;
  }
  // Keep the reverse cursor when temporarily closing a read handle so the
  // FAT worker can append to that same file. New entries belong to later queries.
  bool resume(const char *path) {
    if (fp_) return false;
    fp_ = fopen(path, "rb");
    return fp_ != nullptr;
  }
  Result open(const char *path) {
    close();
    fp_ = fopen(path, "rb");
    if (!fp_) return errno == ENOENT ? Result::ABSENT : Result::IO;
    if (fseek(fp_, 0, SEEK_END) || (pos_ = ftell(fp_)) < 0) return Result::IO;
    damaged_ = pos_ % 512 != 0;
    pos_ -= pos_ % 512;
    return Result::OK;
  }
  Result previous(Frame &out, const char *key = nullptr) {
    while (pos_ >= 512) {
      pos_ -= 512;
      if (fseek(fp_, pos_, SEEK_SET) || fread(&out, 1, 512, fp_) != 512) return Result::IO;
      if (out.valid()) {
        if (key && strcmp(out.row.key, key)) return Result::FOREIGN;
        return Result::OK;
      }
      damaged_ = true;
    }
    return Result::ABSENT;
  }
  bool damaged() const { return damaged_; }
  static Result tail(const char *path, Frame &out, const char *key = nullptr) {
    Journal j;
    auto result = j.open(path);
    if (result != Result::OK) return result;
    result = j.previous(out, key);
    return result == Result::ABSENT ? Result::DAMAGED : result;
  }
  static bool append(const char *path, Frame &frame) {
    frame.magic = 0x3144434d;
    frame.checksum = crc32(&frame, sizeof(frame) - 4);
    FILE *fp = fopen(path, "ab");
    if (!fp) return false;
    bool ok = !fseek(fp, 0, SEEK_END);
    const long end = ftell(fp);
    if (end < 0) ok = false;
    // Preserve interrupted bytes and resume on the next sector boundary.
    for (long i = end; ok && i % 512; i++) ok = fputc(0, fp) != EOF;
    if (ok) ok = fwrite(&frame, 1, 512, fp) == 512 && !fflush(fp);
    return fclose(fp) == 0 && ok;
  }

 private:
  FILE *fp_{};
  long pos_{};
  bool damaged_{};
};

// Filter before ranking so a sparse category still fills a page.
inline bool matches(const Record &row, uint8_t filter) {
  if (!filter) return true;
  if (filter==1) return row.flags & FAVORITE;
  if (!(row.flags & CONTACT)) {
    switch (filter) {
      case 2: return row.flags & DIRECT;
      case 3: return !(row.flags & DIRECT);
      case 4: return row.flags & UNREAD;
      case 5: return row.flags & PINNED;
      case 6: return row.flags & MUTED;
      default: return false;
    }
  }
  if (filter==7) return strncmp(row.text,"Discovered",10)==0;
  constexpr const char *kinds[] = {"companion","repeater","room","sensor","channel"};
  return filter>=2 && filter<=6 && !strcmp(row.sender,kinds[filter-2]);
}

inline char fold_ascii(char c) { return c >= 'A' && c <= 'Z' ? char(c + ('a' - 'A')) : c; }

inline bool contains_text(const char *text, const char *query) {
  if (!*query) return true;
  for (; *text; ++text) {
    size_t i = 0;
    while (query[i] && fold_ascii(text[i]) == fold_ascii(query[i])) ++i;
    if (!query[i]) return true;
  }
  return false;
}

// Apply the live slot mask before pagination, leaving past conversations intact.
inline bool channel_match(const Record &row, uint32_t channels, const char *query) {
  if (row.key[0] != 'c' || !row.key[1]) return false;
  char *end;
  unsigned long slot = strtoul(row.key + 1, &end, 10);
  return !*end && slot < 32 && (channels & (1u << slot)) && contains_text(row.name, query);
}

// Channel records share the contact journal, but never belong in the
// Contacts tab. Keep absent slots out of Chats without erasing the archive.
inline bool directory_visible(const Record &row, bool contacts, uint8_t filter, uint32_t channels) {
  if (contacts) return filter == 6 ? !(row.flags & DIRECT) : (row.flags & DIRECT);
  return (row.flags & DIRECT) || channel_match(row, channels, "");
}

inline bool search_match(const Record &row, const char *query) {
  return contains_text(row.text, query) || contains_text(row.sender, query) || contains_text(row.name, query);
}

// Preserve the on-card schema. Only graph replies in the RAM queue use
// packed points, extracted from the original human-readable statistics.
struct SignalPoint {
  uint32_t ts;
  int16_t rssi;
  float snr;
};
static_assert(sizeof(SignalPoint) * 6 < sizeof(Record::text));

inline bool parse_signal(const Record &row, SignalPoint &point) {
  if (strncmp(row.text, "RSSI ", 5)) return false;
  char *end;
  long rssi = strtol(row.text + 5, &end, 10);
  if (rssi >= 0 || rssi < -200 || (*end && *end != ' ')) return false;
  float snr = -100;
  if (const char *field = strstr(end, " SNR ")) {
    auto value = strtof(field + 5, &end);
    if (end != field + 5 && (!*end || *end == ' ') && value >= -99 && value <= 99) snr = value;
  }
  point = {row.ts, int16_t(rssi), snr};
  return true;
}

inline bool add_point(Record &batch, const SignalPoint &point) {
  if (batch.id >= 6) return false;
  strcpy(batch.key, "graph");
  memcpy(batch.text + batch.id * sizeof(point), &point, sizeof(point));
  ++batch.id;
  return true;
}

inline unsigned unpack_points(const Record &batch, SignalPoint (&points)[6]) {
  if (strcmp(batch.key, "graph") || batch.id > 6) return 0;
  memcpy(points, batch.text, batch.id * sizeof(SignalPoint));
  return batch.id;
}

inline bool expired(const Record &row, uint32_t now, uint16_t channel_days) {
  return !(row.flags & (DIRECT | CONTACT)) && channel_days && row.ts && now > row.ts &&
         (now - row.ts) / 86400u >= channel_days;
}

}  // namespace esphome::meshcore_storage

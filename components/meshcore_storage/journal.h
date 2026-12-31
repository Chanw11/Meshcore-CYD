#pragma once

// Kept independent of ESPHome so tests exercise the exact on-card codec.
#include <cstdint>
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
  if (!(row.flags & CONTACT)) return filter==2 ? bool(row.flags & DIRECT) : !(row.flags & DIRECT);
  if (filter==7) return strncmp(row.text,"Discovered",10)==0;
  constexpr const char *kinds[] = {"companion","repeater","room","sensor","channel"};
  return filter>=2 && filter<=6 && !strcmp(row.sender,kinds[filter-2]);
}

inline bool expired(const Record &row, uint32_t now, uint16_t channel_days) {
  return !(row.flags & (DIRECT | CONTACT)) && channel_days && row.ts && now > row.ts &&
         (now - row.ts) / 86400u >= channel_days;
}

}  // namespace esphome::meshcore_storage

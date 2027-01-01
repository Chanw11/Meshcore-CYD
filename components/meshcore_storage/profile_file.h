#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace esphome::meshcore_storage {

// The bridge selects these once at setup, before the storage worker starts.
// A profile slot may be reused, so derive paths from identity, never slot number.
struct ArchivePaths {
  char root[30]{}, chats[39]{}, people[39]{}, exports[38]{}, logs[35]{};
  ArchivePaths() { select(0, 0); }
  void select(uint64_t id, uint64_t legacy_id) {
    if (!id) snprintf(root, sizeof(root), "/sd/meshcore/unpaired");
    else if (id == legacy_id) snprintf(root, sizeof(root), "/sd/meshcore");
    else snprintf(root, sizeof(root), "/sd/meshcore/%08x%08x", unsigned(id >> 32), unsigned(id));
    snprintf(chats, sizeof(chats), "%s/messages", root);
    snprintf(people, sizeof(people), "%s/contacts", root);
    snprintf(exports, sizeof(exports), "%s/exports", root);
    snprintf(logs, sizeof(logs), "%s/logs", root);
  }
};

inline ArchivePaths archive_paths;

// Only replace a recognized profile in the inactive slot. Verify after close.
inline bool write_profile(const char *path, const char *data) {
  char check[48];
  FILE *file = fopen(path, "rb");
  if (file) {
    bool ours = fread(check, 1, 4, file) == 4 && !memcmp(check, "MC20", 4);
    fclose(file);
    if (!ours) return false;
    file = fopen(path, "wb");
  } else file = fopen(path, "wx");
  if (!file) return false;
  bool ok = fwrite(data, 1, sizeof(check), file) == sizeof(check);
  if (fclose(file) || !ok) return false;
  file = fopen(path, "rb");
  if (!file) return false;
  ok = fread(check, 1, sizeof(check), file) == sizeof(check) && !memcmp(check, data, sizeof(check));
  fclose(file);
  return ok;
}

}  // namespace esphome::meshcore_storage

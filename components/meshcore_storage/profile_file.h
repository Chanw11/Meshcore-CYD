#pragma once
#include <cstdio>
#include <cstring>

namespace esphome::meshcore_storage {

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

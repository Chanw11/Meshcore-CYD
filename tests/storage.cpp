#include "../components/meshcore_storage/journal.h"
#include <cassert>
#include <cstdlib>

using namespace esphome::meshcore_storage;

int main(int argc, char **argv) {
  assert(argc == 2);
  const char *file = argv[1];  // Use a new file inside a temporary directory.
  Frame frame{};
  assert(Journal::tail(file, frame) == Result::ABSENT);
  Record row{"d:012345", "Ada", "hello", "2 hops", "Ada", 100, 42, DIRECT | UNREAD};
  assert(row.valid());
  assert(matches(row,2) && !matches(row,3) && !matches(row,1));
  Record repeater = row;
  repeater.flags = CONTACT | FAVORITE;
  strcpy(repeater.sender,"repeater");
  strcpy(repeater.text,"Discovered | 2 hops");
  assert(matches(repeater,3) && matches(repeater,1) && matches(repeater,7));
  assert(!matches(repeater,4) && !matches(repeater,255));
  assert(!expired(row, 99999999, 1));
  row.flags = UNREAD;
  assert(expired(row, 86500, 1));
  assert(!expired(row, 86499, 1));
  assert(!expired(row, 99999999, 0));
  frame.push(row);
  assert(frame.duplicate(42) && !frame.duplicate(43));
  assert(Journal::append(file, frame));
  frame.preferences(FAVORITE | MUTED);
  assert(Journal::append(file, frame));
  frame.mark_read();
  assert(Journal::append(file, frame));
  FILE *fp = fopen(file, "ab");
  assert(fp && fwrite(&frame, 1, 153, fp) == 153 && !fclose(fp));
  assert(Journal::tail(file, frame, "other") == Result::FOREIGN);
  assert(Journal::tail(file, frame, row.key) == Result::OK);
  assert(!frame.unread && frame.count == 1 && frame.row.flags == (FAVORITE | MUTED));
  for (int i = 0; i < 80; ++i) {
    row.id++;
    row.flags = (i % 2 ? HISTORICAL : 0) | UNREAD;
    frame.push(row);
    assert(Journal::append(file, frame));
  }
  assert(frame.unread == 40 && frame.count == 81 && (frame.summary().flags & UNREAD));
  assert(frame.duplicate(row.id - 9) && !frame.duplicate(row.id - 10));
  fp = fopen(file, "r+b");
  assert(fp && !fseek(fp, -4, SEEK_END) && fwrite("oops", 1, 4, fp) == 4 && !fclose(fp));
  Journal cursor;
  assert(cursor.open(file) == Result::OK);
  int count = 0;
  while (cursor.previous(frame, row.key) == Result::OK) {
    if (frame.control) continue;
    if (count == 0) assert(frame.row.id == row.id - 1);
    ++count;
  }
  assert(count == 80 && cursor.damaged() && frame.row.id == 42);
  puts("Storage codec, history, duplicate window and interruption checks passed");
}

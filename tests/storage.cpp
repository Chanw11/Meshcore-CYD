#include "../components/meshcore_storage/journal.h"
#include "../components/meshcore_storage/profile_file.h"
#include <cassert>
#include <cstdlib>
#include <string>

using namespace esphome::meshcore_storage;

void test_delivery() {
  Record accepted{"c1", "Me", "Hello", "accepted ", "#test", 123, 1, OUTGOING};
  auto repeat = accepted;
  repeat.id = 2;
  strcpy(repeat.meta, "repeated 1 hops");
  DeliveryWindow view;
  assert(!view.superseded(repeat));
  assert(replaces_preview(accepted, repeat) && replaces_preview(accepted, accepted));
  auto queued = accepted;
  strcpy(queued.meta, "queued ");
  assert(!replaces_preview(queued, repeat));
  auto other = accepted;
  other.ts++;
  assert(!view.superseded(other) && !replaces_preview(accepted, other));
  other = accepted;
  strcpy(other.key, "c2");
  assert(!view.superseded(other) && !replaces_preview(accepted, other));
  other = accepted;
  other.flags = UNREAD;
  assert(!view.superseded(other) && !replaces_preview(accepted, other));
  // A previous page of intervening messages must not expose the old status.
  for (int i = 0; i < 4; ++i) assert(!view.superseded(other));
  assert(view.superseded(accepted));
  strcpy(repeat.meta, "delivered 20 ms");
  DeliveryWindow direct;
  assert(!direct.superseded(repeat) && direct.superseded(accepted));
  strcpy(repeat.meta, "unconfirmed ");
  DeliveryWindow timed_out;
  assert(is_receipt(repeat) && !is_receipt(accepted));
  assert(!timed_out.superseded(repeat) && timed_out.superseded(accepted));
}

void test_search_and_graph() {
  Record tag{"c1", "channel", "Slot 1", "", "#Test", 0, 1, CONTACT};
  assert(!directory_visible(tag, true, 0, 2));
  assert(!directory_visible(tag, true, 1, 2));
  assert(directory_visible(tag, true, 6, 2));
  tag.flags = OUTGOING;
  assert(!directory_visible(tag, false, 0, 1));
  assert(directory_visible(tag, false, 0, 2));
  tag.flags = CONTACT;
  assert(channel_match(tag, 2u, "#test") && !channel_match(tag, 2u, "Slot"));
  assert(!channel_match(tag, 1u, "#test") && !channel_match(tag, 2u, "#1"));
  Record row{"c:1", "Ada", "Testing 123", "3 hops", "#test", 100, 42, PINNED | MUTED | UNREAD};
  assert(search_match(row, "tiNg 123") && search_match(row, "adA") && search_match(row, "#TEST"));
  assert(search_match(row, "") && !search_match(row, "3 hops") && !search_match(row, "1234"));
  assert(matches(row, 4) && matches(row, 5) && matches(row, 6) && !matches(row, 7));
  row.flags = 0;
  assert(!matches(row, 4) && !matches(row, 5) && !matches(row, 6));
  Frame frame{};
  row.flags = UNREAD;
  frame.push(row);
  row.flags = OUTGOING;
  frame.push(row);
  assert(matches(frame.summary(), 4));

  Record batch{};
  SignalPoint point{};
  assert(!parse_signal(row, point));
  strcpy(row.text, "RSSI -112  SNR -5.25  Battery 72%");
  assert(parse_signal(row, point) && point.rssi == -112 && point.snr == -5.25f && point.ts == 100);
  assert(add_point(batch, point));
  strcpy(row.text, "RSSI -92  Battery 99%");
  assert(parse_signal(row, point) && point.rssi == -92 && point.snr == -100);
  for (int i = 1; i < 6; ++i) assert(add_point(batch, point));
  assert(!add_point(batch, point));
  SignalPoint points[6]{};
  assert(unpack_points(batch, points) == 6 && points[0].snr == -5.25f && points[5].rssi == -92);
  batch.id = 100;
  assert(!unpack_points(batch, points));
  strcpy(row.text, "RSSI -900");
  assert(!parse_signal(row, point));
  strcpy(row.text, "RSSI -70  SNR NaN");
  assert(parse_signal(row, point) && point.snr == -100);
}

int main(int argc, char **argv) {
  assert(argc == 2);
  test_delivery();
  test_search_and_graph();
  const char *file = argv[1];  // Use a new file inside a temporary directory.
  ArchivePaths paths;
  assert(!strcmp(paths.chats, "/sd/meshcore/unpaired/messages"));
  paths.select(11, 11);
  assert(!strcmp(paths.chats, "/sd/meshcore/messages"));
  paths.select(22, 11);
  assert(!strcmp(paths.chats, "/sd/meshcore/0000000000000016/messages"));
  std::string other_radio = paths.chats;
  paths.select(33, 11);
  assert(other_radio != paths.chats);
  paths.select(22, 11);
  assert(other_radio == paths.chats);
  assert(strlen(paths.exports) + strlen("/12345678-12345678.jsonl") < 64);
  std::string profile = std::string(file) + ".bin";
  char bytes[48] = "MC20";
  assert(write_profile(profile.c_str(), bytes));
  bytes[47] = 42;
  assert(write_profile(profile.c_str(), bytes));
  Frame frame{};
  assert(Journal::tail(file, frame) == Result::ABSENT);
  Record row{"d:012345", "Ada", "hello", "2 hops", "Ada", 100, 42, DIRECT | UNREAD};
  assert(row.valid());
  auto *other = fopen(file, "wx");
  assert(other && fwrite("test", 1, 4, other) == 4 && !fclose(other));
  assert(!write_profile(file, bytes));
  assert(!remove(file));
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
    if (count == 0) {
      assert(frame.row.id == row.id - 1);
      cursor.close();
      Frame next = frame;
      ++row.id;
      next.push(row);
      assert(Journal::append(file, next));
      assert(cursor.resume(file));
    }
    ++count;
  }
  assert(count == 80 && cursor.damaged() && frame.row.id == 42);
  puts("Storage codec, search, signal batches, history, duplicate window and interruption checks passed");
}

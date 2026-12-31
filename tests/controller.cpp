#include "../components/meshcore_controller/policy.h"
#include <cassert>
using namespace esphome::meshcore_controller;

int main() {
  assert(budget("c0", "A\xc3\xa9") == 155);
  assert(!budget("c0", ""));
  assert(budget(std::string(64,'c'), "") == 160);
  assert(destination("c123456789ab"));
  assert(channel_key("c255"));
  for (auto key : {"c256","c00","../","/contacts","c-1","c","c1x","zzzzzzzzzzzz"})
    assert(!destination(key));
  char preview[3]{};
  copy_text(preview, "A\xc3\xa9");
  assert(std::string(preview) == "A");
  assert(quiet_time(23,22,7) && quiet_time(0,22,7) && !quiet_time(7,22,7));
  assert(quiet_time(8,8,10) && !quiet_time(10,8,10));
  Pulse p;
  uint32_t now = 0xffffff00;
  p.start(DIRECT_MSG, now, 400);
  p.start(CHANNEL, now+100, 400);
  assert(p.current(now+100)==DIRECT_MSG && p.lit(now+100));
  assert(!p.lit(now+250) && p.lit(now+400) && p.lit(now+800));
  assert(p.current(now+1200)==NONE);
  p.start(FAILURE, now+1201, 400);
  assert(p.current(now+1801)==NONE);
  p.start(STAR, now+2000, 300, 4);
  assert(p.lit(now+2900) && !p.lit(now+3050) && p.current(now+3200)==NONE);
  Signal s;
  for(int i=0;i<30;i++) s.add(-110+i);
  assert(s.low==-110 && s.high==-81 && s.count==30 && s.samples[5]==-81);
}

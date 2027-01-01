#pragma once
#include <array>
#include <algorithm>

namespace esphome::meshcore_controller {

enum Page {
  CHATS,
  CONTACTS,
  MESH,
  STATS,
  SETTINGS,
  THREAD,
  DETAIL,
  PROFILE,
  OPTIONS,
  QUICK,
  COMPOSE,
  NETWORK,
  CARD,
  DISPLAY,
  LIGHTS,
  PHONE,
  CONFIRM,
  ANTENNA,
  PACKETS,
  LOCKED,
  RADIO,
  EDIT_REPLY,
  LOG_STATS,
  LOG_TESTS,
  HARDWARE,
  SEARCH_EDIT, RESULTS, ARCHIVE_LIST, GRAPH, ACTIVITY, RENAME_EDIT, ROUTE, POWER_EDIT,
  CHANNELS, SYSTEM_MENU, DATA_MENU, TIPS, COMPANION, MAC_EDIT, PIN_EDIT, IP_EDIT, DISCOVER, PROFILES, CALIBRATE
};

struct Visit {
  Page page;
  int offset, filter, scroll;
};

// Keep small page snapshots only. The selected chat itself is shared, so
// discard dependent pages whenever a different record replaces it.
class Navigation {
 public:
  void visit(Visit from, Page to) {
    if (to == CHATS || to == LOCKED || to == CALIBRATE) {
      depth_ = 0;
    } else if (depth_ && trail_[depth_ - 1].page == to) {
      --depth_;
    } else if (from.page != CONFIRM && from.page != LOCKED && from.page != CALIBRATE &&
               from.page != DISCOVER && from.page != COMPOSE && from.page != EDIT_REPLY &&
               from.page != MAC_EDIT && from.page != PIN_EDIT && from.page != IP_EDIT &&
               from.page != SEARCH_EDIT && from.page != RENAME_EDIT) {
      if (depth_ == trail_.size()) {
        std::move(trail_.begin() + 1, trail_.end(), trail_.begin());
        --depth_;
      }
      trail_[depth_++] = from;
    }
  }
  Visit back() {
    return depth_ ? trail_[--depth_] : Visit{CHATS, 0, 0, 0};
  }
  void changed_chat() {
    unsigned keep = 0;
    for (unsigned i = 0; i < depth_; ++i) {
      const Page p = trail_[i].page;
      if (p != THREAD && p != OPTIONS && p != DETAIL && p != QUICK && p != PROFILE && p != ROUTE)
        trail_[keep++] = trail_[i];
    }
    depth_ = keep;
  }

 private:
  std::array<Visit, 12> trail_{};
  unsigned depth_{};
};

}  // namespace esphome::meshcore_controller

#include "esp_heap_caps.h"
#include "esphome/components/esp32_ble/ble.h"
#include "esphome/components/meshcore_ble_bridge/discovery.h"
#include "esphome/components/network/util.h"
#include "esphome/components/wifi/wifi_component.h"
#include "esphome/core/application.h"
#include "meshcore_controller.h"
#include "display_text.h"

namespace esphome::meshcore_controller {
using namespace meshcore_storage;
using std::to_string;

namespace {
// Original 8x10 monochrome glyphs, in display_text() order.
const lv_font_t *chat_font(bool small, unsigned size = 1) {
  static const uint8_t pixels[][10] = {
      {60, 66, 129, 165, 129, 165, 153, 129, 66, 60},  // smile
      {60, 66, 129, 219, 129, 189, 189, 153, 66, 60},  // laugh
      {60, 66, 129, 173, 129, 165, 153, 129, 66, 60},  // wink
      {60, 66, 129, 165, 129, 153, 165, 129, 66, 60},  // sad
      {0, 102, 255, 255, 255, 126, 60, 24, 0, 0},     // heart
      {8, 12, 12, 24, 222, 223, 222, 222, 220, 0},    // thumbs up
      {0, 220, 222, 222, 223, 222, 24, 12, 12, 8},    // thumbs down
      {16, 24, 56, 58, 126, 255, 239, 195, 102, 60},  // flame
      {2, 5, 18, 72, 36, 146, 129, 66, 60, 24},       // dish
      {0, 0, 1, 3, 6, 140, 216, 112, 32, 0},          // check
  };
  static const lv_font_fmt_txt_glyph_dsc_t glyphs[] = {
      {}, {0, 160, 8, 10, 1, 0}, {10, 160, 8, 10, 1, 0}, {20, 160, 8, 10, 1, 0},
      {30, 160, 8, 10, 1, 0}, {40, 160, 8, 10, 1, 0}, {50, 160, 8, 10, 1, 0},
      {60, 160, 8, 10, 1, 0}, {70, 160, 8, 10, 1, 0}, {80, 160, 8, 10, 1, 0},
      {90, 160, 8, 10, 1, 0}};
  static const lv_font_fmt_txt_cmap_t map = [] {
    lv_font_fmt_txt_cmap_t m{};
    m.range_start = 0xe000;
    m.range_length = 10;
    m.glyph_id_start = 1;
    m.type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY;
    return m;
  }();
  static const lv_font_fmt_txt_dsc_t data = [] {
    lv_font_fmt_txt_dsc_t d{};
    d.glyph_bitmap = pixels[0];
    d.glyph_dsc = glyphs;
    d.cmaps = &map;
    d.cmap_num = d.bpp = 1;
    return d;
  }();
  static const lv_font_t icons = [] {
    auto f = lv_font_montserrat_14;
    f.dsc = &data;
    return f;
  }();
  static const auto regular = [] { auto f = lv_font_montserrat_14; f.fallback = &icons; return f; }();
  static const auto compact = [] { auto f = lv_font_montserrat_12; f.fallback = &icons; return f; }();
  static const auto large = [] { auto f = lv_font_montserrat_16; f.fallback = &icons; return f; }();
  return small || !size ? &compact : size == 2 ? &large : &regular;
}

constexpr uint32_t TILE = 0x15191F, GREEN = 0x00594B, RED = 0x792B32;
enum Action {
  BACK = 1,
  PREV,
  NEXT,
  FILTER,
  LATEST,
  ENTER,
  SUBMIT,
  REFRESH,
  ADVERT,
  FLOOD,
  TRACE,
  TELEMETRY,
  DISCOVER_PATH,
  STATUS,
  READ_ALL,
  UPDATE,
  TEST,
  REMOUNT,
  UNMOUNT,
  REBUILD,
  EXPORT,
  ERASE,
  RESTART,
  RUN,
  RESET,
  OK,
  MUTE,
  STARRED,
  PIN,
  UNLOCK,
  RECONNECT,
  CHANNEL_TEST,
  ALL_TEST,
  CHECK_RED,
  CHECK_GREEN,
  CHECK_BLUE,
  CHECK_SD,
  SCROLL_UP,
  SCROLL_DOWN,
  CAL_START,
  MODE, RENAME, UNDO_NAME, SYNC_REPEATERS, IMPORT_HISTORY,
  POWER_UP, POWER_DOWN, APPLY_POWER, RESTORE_POWER,
  ITEM = 100,
  JOIN_CHANNEL = 104, RELOAD_CHANNELS, OPEN_PREVIEW, CLOSE_PREVIEW, LEAVE_CHANNEL, HIDE_ACTIONS,
  REPLY = 150,
  TAKE = 170,
  PANEL_OPEN = 180, PANEL_SETTINGS, PANEL_DONE, WIFI_POWER, BLE_POWER, HANDOFF, PANEL_DARK, PANEL_QUIET, PANEL_RADIO,
  PAIR_SAVE, PAIR_RESET, TEXT_SIZE, START_SCAN, STOP_SCAN, FORGET, USE_PROFILE,
  PICK_PROFILE = 200, PICK_SCAN = 210
};
constexpr int NAV = 50, SWITCH = 110, NUMBER = 130;
static_assert(HIDE_ACTIONS < SWITCH && RESTORE_POWER < NAV && NAV + CALIBRATE < ITEM);
const int minutes[] = {5, 15, 30, 60, -1};
const char *groups[] = {"All", "Favorites", "companion", "repeater", "room", "sensor", "channel", "New"};
const char *chat_types[] = {"All", "Favorites", "Direct", "Channels", "Unread", "Pinned", "Muted"};
const char *toggle_names[] = {"Screen",       "Auto brightness", "Message LED", "Persistent unread",
                              "Link warning", "Error alert",     "Wake direct", "Wake mention",
                              "Quiet hours",  "Wake channel", "Dark mode", "Invert colors"};
const char *number_names[] = {"Brightness", "Timeout (s)", "LED brightness", "Night brightness", "Minimum",
                              "Maximum",    "Quiet start", "Quiet end",      "Pulse (ms)"};
Str stamp(uint32_t ts) {
  if (!ts) return "--:--";
  return ESPTime::from_epoch_local(ts).strftime("%m/%d %I:%M %p");
}
Str display_name(const Record &r) { return r.name[0] ? r.name : r.key; }
Str db(float f) { return std::isfinite(f) ? to_string(int(f)) + " dBm" : "--"; }
bool paged(Page p) { return p == CHATS || p == CONTACTS || p == THREAD || p == LOG_STATS || p == LOG_TESTS ||
                               p == CHANNELS || p == RESULTS || p == ARCHIVE_LIST || p == GRAPH; }
}  // namespace

void Controller::back_page_() {
  if (page_ == COMPOSE && editor_) draft_ = lv_textarea_get_text(editor_);
  if (page_ == SEARCH_EDIT || page_ == RESULTS) joining_ = false;
  going_back_ = true;
  const Visit previous = history_.back();
  restore_scroll_ = previous.scroll;
  filter_ = previous.filter;
  go_(previous.page, previous.offset);
  going_back_ = false;
}

void Controller::go_(Page page, int offset) {
  if (page_ != page) {
    if (page_ == DISCOVER) meshcore_ble_bridge::discovery.stop();
    if (!going_back_) {
      history_.visit({page_, offset_, filter_, list_ ? int(lv_obj_get_scroll_y(list_)) : 0}, page);
      restore_scroll_ = -1;
    }
    if (page == COMPANION && !pair_mac_ && page_ != MAC_EDIT) {
      pair_mac_ = link_->companion_address();
      pair_ip_ = link_->host();
    }
    if ((page_ == COMPANION || page_ == DISCOVER || page_ == PROFILES || pairing_editor_() || page_ == CONFIRM) &&
        page != DISCOVER && page != PROFILES && page != COMPANION && page != MAC_EDIT && page != PIN_EDIT && page != IP_EDIT && page != CONFIRM) {
      pair_mac_ = pair_pin_ = 0;
      pin_changed_ = false;
    }
    if (!going_back_) filter_ = 0;
    list_ = nullptr;
  }
  page_ = page;
  offset_ = offset;
  changed_ = false;
  refresh_();
}

void Controller::refresh_() {
  revealed_ = -1;
  pending_ = false;
  paint_ = true;
  reload_ = loading_;
  if (loading_ || !paged(page_)) return;
  count_ = 0;
  load_at_ = millis();
  const char *key = page_ == THREAD      ? chat_.key
                    : page_ == CONTACTS  ? "contacts"
                    : page_ == LOG_STATS ? "statistics"
                    : page_ == LOG_TESTS ? "antenna"
                                         : "";
  if (page_ == RESULTS) key = search_from_ == THREAD ? chat_.key : "";
  if (page_ == ARCHIVE_LIST) key = "archive";
  if (page_ == GRAPH) key = "graph";
  if (page_ == CHANNELS)
    loading_ = sd_->load("contacts", offset_, 6, channel_search_ ? channel_query_ : "", link_->visible_channels());
  else
    loading_ = sd_->load(key, offset_, filter_, page_ == RESULTS ? query_ : "", link_->visible_channels());
  if (!loading_) {
    pending_ = true;
    notice_("Archive busy");
  }
}

void Controller::button_(lv_obj_t *parent, int x, int y, int w, int h, const Str &label, int action,
                         uint32_t fill) {
  auto *b = lv_button_create(parent);
  lv_obj_remove_style_all(b);
  lv_obj_set_pos(b, x, y);
  lv_obj_set_size(b, w, h);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  const bool neutral = fill == TILE || fill == 0x192D30 || fill == 0x101418;
  const bool dark = on(DARK_MODE);
  if (neutral) {
    fill = dark ? 0x000000 : 0xFFFFFF;
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(dark ? 0x444444 : 0xABB3BA), 0);
  }
  if (dark && !neutral) fill = fill == GREEN ? 0xFFFFFF : 0x333333;
  const uint32_t ink = dark ? (fill == 0xFFFFFF ? 0 : 0xFFFFFF) : (neutral ? 0x101820 : 0xFFFFFF);
  lv_obj_set_style_bg_color(b, lv_color_hex(fill), 0);
  // Rows retain their normal color when a press becomes a drag.
  if (parent != list_) lv_obj_set_style_bg_color(b, lv_color_hex(dark ? 0x888888 : 0x23855F), LV_STATE_PRESSED);
  lv_obj_set_style_radius(b, 8, 0);
  lv_obj_set_style_text_color(b, lv_color_hex(ink), 0);
  if (parent != list_) lv_obj_set_style_text_color(b, lv_color_hex(0xFFFFFF), LV_STATE_PRESSED);
  lv_obj_set_scrollable(b, false);
  auto *l = lv_label_create(b);
  lv_obj_set_style_text_color(l, lv_color_hex(ink), 0);
  const auto *font = chat_font(w < 100 && label.size() >= 5, parent == list_ ? font_size_ : 1);
  lv_obj_set_style_text_font(l, font, 0);
  const auto visible = display_text(label);
  lv_label_set_text(l, visible.c_str());
  lv_obj_set_width(l, w - (w < 100 ? 4 : 10));
  lv_obj_set_style_text_align(l, parent != list_ && w < 200 ? LV_TEXT_ALIGN_CENTER : LV_TEXT_ALIGN_LEFT, 0);
  lv_obj_set_style_text_line_space(l, 1, 0);
  if (h) {
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(l, h > 40 ? 36 : 18);
  } else {
    lv_point_t measured{};
    lv_text_get_size(&measured, visible.c_str(), font, 0, 1, w - (w < 100 ? 4 : 10), LV_TEXT_FLAG_NONE);
    h = std::max(38, int(measured.y) + 12);
    lv_obj_set_height(b, h);
  }
  row_height_ = h;
  lv_obj_center(l);
  if (action == NAV + NETWORK && parent == root_) bar_ = l;
  if (!action) {
    lv_obj_set_clickable(b, false);
    return;
  }
  lv_obj_set_user_data(b, reinterpret_cast<void *>(intptr_t(action)));
  lv_obj_add_event_cb(
      b,
      [](lv_event_t *e) {
        auto *self = static_cast<Controller *>(lv_event_get_user_data(e));
        auto *button = lv_event_get_target_obj(e);
        if (self->bar_ && !self->list_ && !self->controls_) return;
        if (self->list_) {
          lv_area_t area;
          lv_obj_get_coords(button, &area);
          if (!self->tap_.take(area.x1, area.y1, area.x2, area.y2)) return;
        }
        if (!self->action_ && !self->asleep_)
          self->action_ = intptr_t(lv_obj_get_user_data(button));
      },
      LV_EVENT_CLICKED, this);
}

// Name and time have separate columns so long messages never hide activity.
void Controller::conversation_row_(const Record &r, int action) {
  const int w = width_() - 50;
  if (revealed_ == action - ITEM) {
    const bool leave = page_ == CHANNELS && strcmp(r.key, "c0") && meshcore_ble_bridge::Companion::hashtag(r.name);
    button_(list_, 3, y_, 39, 54, "X", HIDE_ACTIONS);
    button_(list_, 45, y_, w - 106, 54, "Settings", NAV + OPTIONS, GREEN);
    button_(list_, w - 58, y_, 61, 54, leave ? "Leave" : "Clear", leave ? LEAVE_CHANNEL : ERASE, RED);
    y_ += 58;
    return;
  }
  const bool dark = on(DARK_MODE);
  const uint32_t ink = dark ? 0xFFFFFF : 0x142336;
  const uint32_t muted = dark ? 0xBBBBBB : 0x485B71;
  const uint32_t accent = dark ? 0xFFFFFF : 0x00634B;
  button_(list_, 3, y_, w, 54, "", action, TILE);
  auto *row = lv_obj_get_child(list_, -1);
  lv_obj_set_hidden(lv_obj_get_child(row, 0), true);
  lv_obj_set_style_border_width(row, 0, 0);
  lv_obj_set_style_bg_color(row, lv_color_hex(dark ? 0x141414 : 0xFFFFFF), 0);
  auto line = [&](int x, int y, int width, Str text, uint32_t color, bool small) {
    auto *l = lv_label_create(row);
    lv_obj_set_pos(l, x, y);
    lv_obj_set_size(l, width, 18);
    lv_obj_set_clickable(l, false);
    lv_obj_set_style_text_font(l, chat_font(small, font_size_), 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
    for (auto &ch : text) if (ch == '\n' || ch == '\r') ch = ' ';
    lv_label_set_text(l, display_text(text).c_str());
  };
  const bool unread = r.flags & UNREAD;
  Str title = display_name(r);
  if (r.flags & PINNED) title = "^ " + title;
  if (r.flags & FAVORITE) title = "* " + title;
  line(8, 7, w - 84, title, unread ? accent : ink, false);
  if (r.ts) line(w - 73, 8, 72, stamp(r.ts).substr(6), muted, true);
  Str subtitle = page_ == CHANNELS ? (r.ts ? Str(r.text) : "No messages yet") :
                 Str(r.flags & OUTGOING ? "You" : r.sender) + ": " + r.text;
  if (r.flags & MUTED) subtitle = "Muted  " + subtitle;
  line(8, 30, w - (unread ? 69 : 15), subtitle, muted, true);
  if (unread) line(w - 59, 30, 57, page_ == CHANNELS && r.meta[0] ? r.meta : "NEW", accent, true);
  y_ += 58;
}

void Controller::swipe_(int x, int y) {
  if ((page_ != CHANNELS && page_ != CHATS) || !list_ || loading_ || preview_ || asleep_ || paint_) return;
  lv_area_t bounds;
  lv_obj_get_coords(list_, &bounds);
  if (x < bounds.x1 + 3 || x >= bounds.x2 - 4 || y < bounds.y1 || y > bounds.y2) return;
  const int local = y - bounds.y1 + lv_obj_get_scroll_y(list_);
  if (local < 0 || local % 58 >= 54 || local / 58 >= count_) return;
  revealed_ = local / 58;
  chat_ = rows_[revealed_];
  paint_ = true;
}

void Controller::close_preview_() {
  if (preview_) lv_obj_delete(preview_);
  preview_ = nullptr;
}

void Controller::show_preview_(const Record &r) {
  if (!root_ || !preview_allowed(page_ == LOCKED, page_ == CALIBRATE, preview_ != nullptr)) return;
  incoming_ = r;
  preview_at_ = millis();
  const int w = width_() - 12;
  preview_ = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(preview_);
  lv_obj_set_pos(preview_, 6, 6);
  lv_obj_set_size(preview_, w, 161);
  lv_obj_set_scrollable(preview_, false);
  lv_obj_set_style_radius(preview_, 13, 0);
  lv_obj_set_style_bg_opa(preview_, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(preview_, lv_color_hex(0x111111), 0);
  auto line = [&](int y, int h, const Str &text, uint32_t color) {
    auto *l = lv_label_create(preview_);
    lv_obj_set_pos(l, 11, y);
    lv_obj_set_size(l, w - 22, h);
    lv_obj_set_style_text_font(l, chat_font(false), 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
    lv_label_set_text(l, display_text(text).c_str());
  };
  line(10, 18, r.flags & DIRECT ? "DM   " + display_name(r) : display_name(r) + "   " + r.sender, 0xFFFFFF);
  line(36, 68, r.text, 0xFFFFFF);
  if (!editor_) button_(preview_, 6, 114, w / 2 - 9, 40, "Open", OPEN_PREVIEW, GREEN);
  button_(preview_, editor_ ? 6 : w / 2 + 2, 114, editor_ ? w - 12 : w / 2 - 8, 40, "Dismiss", CLOSE_PREVIEW, 0x354858);
}

void Controller::message_bubble_(const Record &record, int action) {
  const bool outgoing = record.flags & OUTGOING;
  const int edge = width_() - 46;  // Reserve the scroll controls on the right.
  const int max_width = edge - 22;
  const auto align = outgoing ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_LEFT;
  const uint32_t muted = on(DARK_MODE) ? 0xBBBBBB : 0x425064;
  const uint32_t accent = on(DARK_MODE) ? 0xFFFFFF : 0x00624B;

  // Metadata wraps independently of the bubble, including long radio names.
  auto caption = [&](const Str &text, uint32_t color) {
    auto *label = lv_label_create(list_);
    lv_obj_set_pos(label, 4, y_);
    lv_obj_set_width(label, edge - 4);
    lv_obj_set_style_text_font(label, chat_font(true), 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(label, align, 0);
    lv_obj_set_clickable(label, false);
    lv_label_set_text(label, display_text(text).c_str());
    lv_obj_update_layout(label);
    y_ += lv_obj_get_height(label) + 3;
  };
  caption(Str(outgoing ? "You" : record.sender) + "   " + stamp(record.ts), muted);

  // Size short replies to their text, retaining the existing touch target height.
  lv_point_t size{};
  lv_text_get_size(&size, display_text(record.text).c_str(), chat_font(false, font_size_), 0, 1, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  const int width = std::clamp(int(size.x) + 18, 56, max_width);
  button_(list_, outgoing ? edge - width : 4, y_, width, 0, record.text, action, outgoing ? GREEN : TILE);
  y_ += row_height_ + 3;
  if (outgoing) {
    const Str meta = record.meta;
    const Str state = meta.substr(0, meta.find(' '));
    const bool repeated = state == "repeated" || (state == "sent" && meta.find("Copies heard ") != Str::npos &&
                          meta.find("Copies heard 0") == Str::npos);
    const bool confirmed = repeated || state == "accepted" || state == "sent" || state == "delivered" || state == "ack";
    Str label = repeated ? LV_SYMBOL_OK " Sent  " LV_SYMBOL_OK " Repeated" : Str(delivery(state));
    if (state == "failed" && meta.size() > 7) label += " - " + meta.substr(7);
    if (confirmed && !repeated) label = LV_SYMBOL_OK " " + label;
    caption(label, confirmed ? accent : state == "failed" ? (on(DARK_MODE) ? 0xFFFFFF : 0xA31929) : muted);
  }
  y_ += 6;
}

void Controller::row_(const Str &s, int action, uint32_t color) {
  button_(list_, 3, y_, width_() - 50, 0, s, action, color);
  y_ += row_height_ + 5;
}

void Controller::chart_(const int *values, int count, int low, int high, uint32_t color) {
  // Align samples on the right so consecutive pages share a common scale.
  int width = (width_() - 50) / (page_ == ACTIVITY ? 12 : 24);
  for (int i = 0; i < count; ++i) {
    const int height = std::clamp((values[i] - low) * 58 / (high - low), 0, 58);
    auto *bar = lv_obj_create(list_);
    lv_obj_remove_style_all(bar);
    lv_obj_set_clickable(bar, false);
    lv_obj_set_scrollable(bar, false);
    lv_obj_set_pos(bar, width_() - 50 - (count - i) * width, y_ + 60 - height);
    lv_obj_set_size(bar, width - 2, height + 2);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(bar, lv_color_hex(on(DARK_MODE) ? (height ? 0xFFFFFF : 0x333333) : (height ? color : TILE)), 0);
  }
  y_ += 68;
}

void Controller::open_controls_() {
  if (!bar_ || controls_ || preview_ || asleep_ || saving_profile_) return;
  const int w = width_(), h = height_();
  panel_from_ = panel_y_ = -h;
  closing_panel_ = false;
  opened_at_ = millis();
  controls_at_ = opened_at_ - 300;
  status_.clear();
  controls_ = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(controls_);
  lv_obj_set_size(controls_, w, h);
  lv_obj_set_pos(controls_, 0, -h);
  lv_obj_set_scrollable(controls_, false);
  lv_obj_set_style_bg_opa(controls_, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(controls_, lv_color_hex(on(DARK_MODE) ? 0x000000 : 0xDFE8F1), 0);
  control_title_ = lv_label_create(controls_);
  lv_obj_set_pos(control_title_, 4, 8);
  lv_obj_set_width(control_title_, w - 54);
  lv_obj_set_style_text_align(control_title_, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(control_title_, chat_font(false), 0);
  lv_obj_set_style_text_color(control_title_, lv_color_hex(on(DARK_MODE) ? 0xFFFFFF : 0x152538), 0);
  const char *names[] = {"Wi-Fi", "Bluetooth", "Phone handoff", "Dark mode", "Quiet hours", "Companion"};
  button_(controls_, w - 47, 1, 44, 36, "", PANEL_SETTINGS, TILE);
  lv_label_set_text(lv_obj_get_child(lv_obj_get_child(controls_, -1), 0), LV_SYMBOL_SETTINGS);
  const int step = (h - 83) / 3;
  for (int i = 0; i < 6; ++i) {
    const int height = step - 5;
    button_(controls_, 5 + (i % 2) * (w / 2), 39 + (i / 2) * step, w / 2 - 9, height,
            names[i], WIFI_POWER + i, 0x203142);
    auto *tile = lv_obj_get_child(controls_, -1);
    auto *title = lv_obj_get_child(tile, 0);
    lv_obj_set_height(title, 18);
    lv_obj_align(title, LV_ALIGN_CENTER, 0, -9);
    auto *sub = captions_[i] = lv_label_create(tile);
    lv_obj_set_style_text_font(sub, chat_font(true), 0);
    lv_obj_set_style_text_color(sub, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_clickable(sub, false);
    lv_obj_align(sub, LV_ALIGN_CENTER, 0, 10);
  }
  footer_(controls_);
  update_controls_(opened_at_);
}

void Controller::close_controls_() {
  if (controls_) lv_obj_delete(controls_);
  controls_ = nullptr;
  dragging_panel_ = closing_panel_ = false;
}

void Controller::panel_gesture_(uint32_t now) {
  const bool pull = tap_.take_pull();
  if (!bar_ || preview_ || asleep_ || saving_profile_) return;
  if (!controls_ && (tap_.pull_distance() >= TapGuard::PULL_PX || pull)) {
    open_controls_();
    drag_base_ = -height_();
    dragging_panel_ = tap_.active();
  } else if (controls_ && !dragging_panel_ && tap_.active() && tap_.vertical() <= -TapGuard::DRAG_PX) {
    drag_base_ = panel_y_;
    dragging_panel_ = true;
  }
  if (!controls_ || !dragging_panel_) return;
  panel_y_ = std::clamp(drag_base_ + tap_.vertical(), -height_(), 0);
  lv_obj_set_y(controls_, panel_y_);
  if (tap_.active()) return;
  dragging_panel_ = false;
  closing_panel_ = drag_base_ == -height_() ? !pull : panel_y_ <= -36;
  panel_from_ = panel_y_;
  opened_at_ = now;
}

void Controller::update_power_(uint32_t now) {
  for (unsigned i = 0; i < 2; ++i) {
    if (!power_at_[i]) continue;
    const uint32_t elapsed = now - power_at_[i];
    const bool enable = power_target_[i];
    auto *wifi = wifi::global_wifi_component;
    if (!power_started_[i]) {
      if (elapsed < 100) continue;  // Give LVGL a frame to acknowledge the tap.
      power_started_[i] = true;
      if ((!enable && link_->in_flight()) || (i && !link_->set_bluetooth(enable))) {
        power_at_[i] = 0;
        notice_("Radio busy - retry");
      } else if (!i) {
        if (enable) wifi->enable();
        else wifi->disable();
      }
      continue;
    }
    const bool done = i ? esp32_ble::global_ble->is_active() == enable :
                         enable ? wifi->is_connected() : wifi->is_disabled();
    if (elapsed >= 430 && (done || elapsed > 15000)) {
      power_at_[i] = 0;
      controls_at_ = now - 300;
      notice_(!done ? "Still waiting / check link" : i ? (enable ? "Bluetooth on" : "Bluetooth off") :
              (enable ? "Wi-Fi connected" : "Wi-Fi off / HA offline"));
    }
  }
}

void Controller::update_controls_(uint32_t now) {
  if (!dragging_panel_) {
    const int end = closing_panel_ ? -height_() : 0;
    const int left = 165 - int(std::min<uint32_t>(now - opened_at_, 165));
    const int y = end + (panel_from_ - end) * left * left / (165 * 165);
    if (panel_y_ != y) lv_obj_set_y(controls_, panel_y_ = y);
    if (!left && closing_panel_) return close_controls_();
  }
  if (now - controls_at_ < 240) return;
  controls_at_ = now;
  auto *wifi = wifi::global_wifi_component;
  const bool wifi_on = !wifi->is_disabled(), ble = link_->bluetooth_on();
  const int phone = link_->remaining_seconds();
  auto tile = [&](int i, bool active, const Str &text) {
    auto *sub = captions_[i];
    if (i < 2 && power_at_[i]) {
      Str pending = Str(power_target_[i] ? "Starting" : "Stopping") + Str(1 + now / 240 % 3, '.');
      if (pending != lv_label_get_text(sub)) lv_label_set_text(sub, pending.c_str());
      lv_obj_set_style_bg_color(lv_obj_get_parent(sub), lv_color_hex(0x555555), 0);
      return;
    }
    if (text == lv_label_get_text(sub)) return;
    lv_label_set_text(sub, text.c_str());
    lv_obj_set_style_bg_color(lv_obj_get_parent(sub), lv_color_hex(on(DARK_MODE) ? (active ? 0x404040 : 0) : (active ? GREEN : 0x203142)), 0);
  };
  tile(0, wifi_on, !wifi_on ? "Off / No OTA" : wifi->is_connected() ? "On / HA + OTA" : "Connecting...");
  tile(1, ble, !ble ? "Off" : phone ? "On / Released" : link_->ble_ready() ? "Connected" : "On / Waiting");
  tile(2, phone != 0, phone < 0 ? "On / Released" : phone ? "On / " + to_string(phone) + "s" : "Off / Tap for app");
  tile(3, on(DARK_MODE), on(DARK_MODE) ? "On / Dark" : "Off / Light");
  tile(4, on(QUIET), on(QUIET) ? "Schedule on" : "Schedule off");
  tile(5, false, "MAC / PIN / HA IP");
  Str title = !status_.empty() && now - notice_at_ < 3200 ? status_ : "Quick controls";
  const auto progress = link_->progress();
  if (!progress.empty() && title == "Quick controls") title = progress + Str(1 + now / 300 % 3, '.');
  if (title != lv_label_get_text(control_title_)) lv_label_set_text(control_title_, display_text(title).c_str());
}

void Controller::control_action_(int a) {
  if (a == PANEL_OPEN) return open_controls_();
  if (!controls_) return;
  if (a == PANEL_SETTINGS) {
    close_controls_();
    return go_(SETTINGS);
  }
  if (a == PANEL_DONE) return close_controls_();
  if (a == PANEL_RADIO) {
    close_controls_();
    pair_ip_ = link_->host();
    pair_mac_ = link_->companion_address();
    pin_changed_ = false;
    go_(COMPANION);
    return;
  }
  controls_at_ = millis() - 300;
  if (a == WIFI_POWER || a == BLE_POWER) {
    const int i = a == BLE_POWER;
    if (power_at_[i]) return;
    if (meshcore_ble_bridge::discovery.active()) return notice_("Finish scan first");
    power_target_[i] = i ? !link_->bluetooth_on() : wifi::global_wifi_component->is_disabled();
    power_started_[i] = false;
    power_at_[i] = millis();
    update_controls_(power_at_[i]);
  } else if (a == HANDOFF) {
    if (link_->in_flight()) return notice_("Radio busy - retry");
    const bool resume = link_->remaining_seconds() != 0;
    link_->takeover(resume ? 0 : -1);
    notice_(!resume ? "Connect with phone" : link_->bluetooth_on() ? "Reconnecting..." : "Enable Bluetooth");
  } else if (a == PANEL_DARK || a == PANEL_QUIET) {
    toggles_[a == PANEL_DARK ? DARK_MODE : QUIET]->toggle();
    if (a == PANEL_DARK) {
      close_controls_();
      open_controls_();
    }
  }
}

void Controller::footer_(lv_obj_t *parent) {
  const int w = width_();
  const int edges[] = {0, w / 5, w / 2, w - w / 5, w};
  const char *tabs[] = {"Back", "Channels", "Contacts", ""};
  const int actions[] = {parent == controls_ ? PANEL_DONE : BACK, NAV + CHANNELS, NAV + CONTACTS, NAV + CHATS};
  for (int i = 0; i < 4; ++i) {
    const bool current = i && actions[i] == NAV + page_;
    button_(parent, edges[i], height_() - 38, edges[i + 1] - edges[i] - 2, 38, tabs[i],
            actions[i], current ? GREEN : TILE);
    auto *key = lv_obj_get_child(parent, -1);
    auto *label = lv_obj_get_child(key, 0);
    lv_obj_set_style_text_font(label, chat_font(true), 0);
    if (i == 3) {
      auto *home = lv_obj_create(key);
      lv_obj_remove_style_all(home);
      lv_obj_set_size(home, 19, 19);
      lv_obj_center(home);
      lv_obj_set_style_radius(home, 6, 0);
      lv_obj_set_style_border_width(home, 3, 0);
      lv_obj_set_style_border_color(home, lv_obj_get_style_text_color(label, LV_PART_MAIN), 0);
      lv_obj_set_clickable(home, false);
    }
    if (parent == root_ && (i == 1 || i == 3)) {
      auto *badge = badges_[i == 1 ? 1 : 0] = lv_label_create(key);
      lv_obj_set_clickable(badge, false);
      lv_obj_set_style_text_font(badge, chat_font(true), 0);
      lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
      lv_obj_set_style_bg_color(badge, lv_obj_get_style_text_color(label, LV_PART_MAIN), 0);
      lv_obj_set_style_text_color(badge, lv_obj_get_style_bg_color(key, LV_PART_MAIN), 0);
      lv_obj_set_style_pad_hor(badge, 3, 0);
      lv_obj_set_style_radius(badge, 6, 0);
      lv_obj_align(badge, LV_ALIGN_TOP_RIGHT, -1, 0);
    }
  }
  if (parent == root_) update_badges_();
}

void Controller::update_badges_() {
  for (unsigned i = 0; i < 2; ++i) {
    auto *badge = badges_[i];
    if (!badge) continue;
    auto n = sd_->unread_channel() + (i ? 0 : sd_->unread_direct());
    const Str value = n > 99 ? "99+" : to_string(n);
    if (value == lv_label_get_text(badge)) continue;
    lv_label_set_text(badge, value.c_str());
    lv_obj_set_hidden(badge, !n);
    auto *key = lv_obj_get_parent(badge);
    auto *content = lv_obj_get_child(key, i ? 0 : 1);
    lv_obj_align(content, LV_ALIGN_CENTER, 0, n ? 6 : 0);
  }
}

// Draw in one non-interactive layer so every icon shares the status tap target.
static void draw_status(lv_event_t *event) {
  const int bits = *static_cast<int *>(lv_event_get_user_data(event));
  auto *layer = lv_event_get_layer(event);
  lv_area_t area;
  lv_obj_get_coords(lv_event_get_target_obj(event), &area);
  lv_draw_line_dsc_t pen;
  lv_draw_line_dsc_init(&pen);
  pen.width = 2;
  pen.round_start = pen.round_end = true;
  for (int i = 0; i < 4; ++i) {
    const bool active = bits & (1 << i);
    const int x = area.x1 + i * 24 + 2, y = area.y1 + 2;
    auto line = [&](int a, int b, int c, int d) {
      pen.p1.x = x + a;
      pen.p1.y = y + b;
      pen.p2.x = x + c;
      pen.p2.y = y + d;
      lv_draw_line(layer, &pen);
    };
    pen.color = lv_color_hex(!active ? 0x888888 : i == 2 ? 0x22AAFF : i == 3 ? 0x35DF73 : 0xFFFFFF);
    if (i == 0) {
      line(8, 0, 8, 16); line(8, 0, 13, 5); line(13, 5, 3, 13);
      line(8, 16, 13, 11); line(13, 11, 3, 3);
    } else if (i == 1) {
      for (int r : {8, 5, 2}) {
        line(8 - r, 13 - r, 8, 11 - r);
        line(8, 11 - r, 8 + r, 13 - r);
      }
      line(8, 14, 8, 15);
    } else if (i == 2) {
      for (int r = 0; r <= 8; ++r) line(8 - r, r + 1, 8 + r, r + 1);
      for (int r = 9; r <= 15; ++r) line(3, r, 13, r);
    } else {
      line(8, 5, 4, 16); line(8, 5, 12, 16); line(6, 12, 10, 12);
      for (int side : {-1, 1}) {
        line(8 + 5 * side, 1, 8 + 7 * side, 5);
        line(8 + 7 * side, 5, 8 + 5 * side, 9);
      }
    }
    if (!active) {
      pen.color = lv_color_hex(0);
      line(0, 1, 15, 16);
      pen.color = lv_color_hex(0xBBBBBB);
      line(1, 0, 16, 15);
    }
  }
}

void Controller::header_() {
  update_badges_();
  const int percent = link_->battery_percent();
  const Str battery = !link_->ble_ready() ? "" : percent >= 0 ? "~" + to_string(percent) + "%" :
                      battery_ >= 0 && fresh_() ? to_string(battery_) + "%" : "";
  if (battery != lv_label_get_text(battery_label_)) lv_label_set_text(battery_label_, battery.c_str());
  auto t = clock_->now();
  Str clock = t.is_valid() ? t.strftime("%I:%M %p") : "--:--";
  if (clock != lv_label_get_text(bar_)) lv_label_set_text(bar_, clock.c_str());
  const int bits = (link_->bluetooth_on() ? 1 : 0) | (!wifi::global_wifi_component->is_disabled() ? 2 : 0) |
                   (online() ? 4 : 0) | (link_->ble_ready() ? 8 : 0);
  if (bits != icon_state_) {
    icon_state_ = bits;
    lv_obj_invalidate(icons_);
  }
  Str text;
  if (!status_.empty() && millis() - notice_at_ < 3200)
    text = status_;
  else if (changed_)
    text = "New message / Tap Latest";
  // Progress is tied to live state. The moving line indicates activity,
  // never a fabricated completion percentage.
  Str busy = saving_profile_ ? "Saving to SD" : link_->progress();
  auto &scan = meshcore_ble_bridge::discovery;
  if (page_ == DISCOVER) {
    if (scan_running_ != scan.active() || scan_count_ != scan.count()) {
      scan_running_ = scan.active();
      scan_count_ = scan.count();
      paint_ = true;
      if (!scan_running_) {
        notice_at_ = millis();
        status_ = text = "Scan finished / " + to_string(scan_count_) + " found";
      }
    }
    if (scan.active()) busy = "Scanning " + to_string(scan.seconds()) + "s";
  }
  if (busy.empty() && sd_->progress()) busy = sd_->progress();
  if (busy.empty()) busy = waiting_;
  if (busy.empty() && loading_ && paged(page_))
    busy = page_ == THREAD ? "Loading messages" : page_ == CHANNELS ? "Loading channels" :
           page_ == RESULTS ? "Searching history" : page_ == CONTACTS ? "Loading contacts" :
           page_ == CHATS ? "Loading chats" : "Reading archive";
  if (indicator_) {
    lv_obj_set_hidden(indicator_, busy.empty());
    if (!busy.empty()) {
      const int range = width_() - 48;
      const int step = (millis() / 10) % (range * 2);
      lv_obj_set_x(indicator_, step < range ? step : 2 * range - step);
      text = busy + "...";
    }
  }
  text = display_text(text);
  if (text != lv_label_get_text(feedback_)) {
    lv_label_set_text(feedback_, text.c_str());
    lv_obj_set_hidden(feedback_, text.empty());
  }
}

void Controller::draw_() {
  const int w = width_(), h = height_();
  int scroll = list_ && (!paged(page_) || page_ == CHATS || page_ == CHANNELS) ? lv_obj_get_scroll_y(list_) : 0;
  if (restore_scroll_ >= 0 && !loading_) scroll = restore_scroll_;
  const bool returning = restore_scroll_ >= 0 && !loading_;
  if (returning) restore_scroll_ = -1;
  const bool normal = page_ != HARDWARE && page_ != CALIBRATE && page_ != TIPS && page_ != LOCKED &&
                      !pairing_editor_() && page_ != COMPOSE && page_ != EDIT_REPLY &&
                      page_ != SEARCH_EDIT && page_ != RENAME_EDIT;
  const Page tab = page_ == CHATS || page_ == CHANNELS || page_ == CONTACTS ? page_ : SETTINGS;
  const bool reuse = normal && bar_ && drawn_dark_ == on(DARK_MODE) && tab == drawn_tab_;
  drawn_tab_ = tab;
  if (reuse) {
    // Retain the clock, icons, badges and navigation during content updates.
    lv_obj_move_to_index(feedback_, 1);
    while (lv_obj_get_child_count(root_) > fixed_children_) lv_obj_delete(lv_obj_get_child(root_, -1));
  } else {
    lv_obj_clean(root_);
    badges_[0] = badges_[1] = battery_label_ = nullptr;
    drawn_dark_ = on(DARK_MODE);
    lv_obj_set_style_bg_opa(root_, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(root_, lv_color_hex(drawn_dark_ ? 0 : 0xE7EDF2), 0);
    bar_ = indicator_ = nullptr;
  }
  list_ = editor_ = counter_ = readout_ = nullptr;
  if (page_ == CALIBRATE) {
    const int x = (calibration_step_ & 1) ? w - 25 : CAL_X0;
    const int y = (calibration_step_ & 2) ? h - 27 : CAL_Y0;
    button_(root_, 6, h / 2 - 36, w - 12, 72,
            (calibration_retry_ ? Str("Try again  ") : Str("Touch calibration  ")) +
                to_string(calibration_step_ + 1) + "/4\nTap the + and lift",
            0, TILE);
    button_(root_, x - 14, y - 14, 28, 28, "+", 0, GREEN);
    return;
  }
  if (page_ == HARDWARE) {
    button_(root_, 4, 3, w - 8, 35, "CYD hardware check", 0, GREEN);
    readout_ = lv_label_create(root_);
    lv_obj_set_pos(readout_, 10, 46);
    lv_obj_set_width(readout_, w - 20);
    lv_obj_set_style_text_line_space(readout_, 4, 0);
    lv_obj_set_style_text_color(readout_, lv_color_hex(drawn_dark_ ? 0xFFFFFF : 0x101820), 0);
    lv_label_set_text(readout_, "Reading sensors...");
    button_(root_, 4, h - 129, w / 3 - 6, 38, "Red", CHECK_RED, 0xB02139);
    button_(root_, w / 3 + 2, h - 129, w / 3 - 6, 38, "Green", CHECK_GREEN, 0x008A44);
    button_(root_, 2 * w / 3 + 2, h - 129, w / 3 - 6, 38, "Blue", CHECK_BLUE, 0x155ECB);
    button_(root_, 4, h - 86, w / 2 - 6, 38, "SD write test", CHECK_SD);
    button_(root_, w / 2 + 1, h - 86, w / 2 - 6, 38, "Keyboard", NAV + EDIT_REPLY);
    footer_(root_);
    return;
  }
  if (pairing_editor_() || page_ == COMPOSE || page_ == EDIT_REPLY || page_ == SEARCH_EDIT || page_ == RENAME_EDIT) {
    compose_();
    return;
  }
  if (page_ == TIPS) {
    const int step = (h - 84) / 3;
    button_(root_, 4, 2, w - 8, 34, "Quick guide", 0, GREEN);
    button_(root_, 4, 38, w - 8, step - 3, "Pull down for quick controls.\nChannels > + Join for #1", 0, TILE);
    button_(root_, 4, 38 + step, w - 8, step - 3, "Swipe left on a chat for\nsettings or clear history.", 0, TILE);
    button_(root_, 4, 38 + 2 * step, w - 8, step - 3, "Chat options: find, pin, mute.\n" LV_SYMBOL_OK " Sent    " LV_SYMBOL_OK " Repeated", 0, TILE);
    footer_(root_);
    return;
  }
  if (page_ == LOCKED) {
    button_(root_, (w - 200) / 2, h / 2 - 28, 200, 56, "Unlock terminal", UNLOCK, GREEN);
    return;
  }
  if (!reuse) {
    button_(root_, 0, 0, w, 29, "", NAV + NETWORK, 0x101418);
    auto *strip = lv_obj_get_parent(bar_);
    lv_obj_set_style_bg_color(strip, lv_color_hex(0), 0);
    lv_obj_set_style_text_color(bar_, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(bar_, chat_font(true), 0);
    lv_obj_set_width(bar_, 65);
    battery_label_ = lv_label_create(strip);
    lv_obj_set_style_text_font(battery_label_, chat_font(true), 0);
    lv_obj_set_style_text_color(battery_label_, lv_color_hex(0xFFFFFF), 0);
    lv_label_set_text(battery_label_, "");
    lv_obj_align(battery_label_, LV_ALIGN_LEFT_MID, 70, 0);
    lv_obj_align(bar_, LV_ALIGN_LEFT_MID, 5, 0);
    for (int i = -1; i <= 1; ++i) {
      auto *dot = lv_obj_create(strip);
      lv_obj_remove_style_all(dot);
      lv_obj_set_clickable(dot, false);
      lv_obj_set_size(dot, 4, 4);
      lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
      lv_obj_set_style_bg_color(dot, lv_color_hex(0xFFFFFF), 0);
      lv_obj_set_style_bg_opa(dot, LV_OPA_40, 0);
      lv_obj_align(dot, LV_ALIGN_CENTER, 6 + 7 * i, 0);
    }
    icons_ = lv_obj_create(strip);
    lv_obj_remove_style_all(icons_);
    lv_obj_set_clickable(icons_, false);
    lv_obj_set_size(icons_, 96, 22);
    lv_obj_align(icons_, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_add_event_cb(icons_, draw_status, LV_EVENT_DRAW_MAIN, &icon_state_);
    feedback_ = lv_label_create(root_);
    lv_obj_set_size(feedback_, w - 42, 22);
    lv_obj_set_style_text_font(feedback_, chat_font(true), 0);
    lv_obj_set_style_text_align(feedback_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(feedback_, lv_color_hex(0), 0);
    lv_obj_set_style_bg_opa(feedback_, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(feedback_, lv_color_hex(0xFFFFFF), 0);
    lv_label_set_long_mode(feedback_, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    lv_label_set_text(feedback_, "");
    lv_obj_set_hidden(feedback_, true);
    indicator_ = lv_obj_create(root_);
    lv_obj_remove_style_all(indicator_);
    lv_obj_set_clickable(indicator_, false);
    lv_obj_set_scrollable(indicator_, false);
    lv_obj_set_size(indicator_, 48, 3);
    lv_obj_set_y(indicator_, 26);
    lv_obj_set_style_bg_opa(indicator_, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(indicator_, lv_color_hex(0xFFFFFF), 0);
    footer_(root_);
    fixed_children_ = lv_obj_get_child_count(root_);
  }
  const bool has_actions = page_ == CHANNELS || (page_ == THREAD && !offset_);
  lv_obj_set_pos(feedback_, 0, h - (has_actions ? 102 : 61));
  header_();
  list_ = lv_obj_create(root_);
  lv_obj_move_foreground(feedback_);
  lv_obj_remove_style_all(list_);
  lv_obj_set_pos(list_, 0, 31);
  lv_obj_set_size(list_, w - 42, h - 71);
  lv_obj_set_scroll_elastic(list_, false);
  lv_obj_set_scroll_momentum(list_, false);
  lv_obj_set_scroll_dir(list_, LV_DIR_VER);
  lv_obj_add_event_cb(
      list_, [](lv_event_t *e) {
        static_cast<Controller *>(lv_event_get_user_data(e))->tap_.scrolled();
      }, LV_EVENT_SCROLL_BEGIN, this);
  lv_obj_set_scrollbar_mode(list_, LV_SCROLLBAR_MODE_AUTO);
  y_ = 0;
  auto tool = [&](int slot, const Str &s, int a, uint32_t color = TILE) {
    button_(root_, slot * (w / 4) + 1, 31, w / 4 - 2, 35, s, a, color);
  };
  auto arrows = [&]() {
    lv_obj_update_layout(list_);
    if (lv_obj_get_scroll_y(list_) + lv_obj_get_scroll_bottom(list_) <= 0) return;
    int y = lv_obj_get_y(list_);
    button_(root_, w - 40, y, 38, 38, LV_SYMBOL_UP, SCROLL_UP);
    button_(root_, w - 40, y + lv_obj_get_height(list_) - 38, 38, 38, LV_SYMBOL_DOWN, SCROLL_DOWN);
  };
  if (paged(page_)) {
    if (page_ == CHANNELS) {
      tool(0, channel_search_ ? "All" : "Search", channel_search_ ? FILTER : NAV + SEARCH_EDIT);
      tool(1, "+ Join", JOIN_CHANNEL, GREEN);
    } else if (page_ == CHATS) tool(0, "Search", NAV + SEARCH_EDIT);
    else if (page_ == CONTACTS) tool(0, "Sync", REFRESH);
    else if (page_ == THREAD) tool(0, display_name(chat_), NAV + OPTIONS);
    else tool(0, "Back", BACK);
    if (page_ == THREAD) {
      const int start = w / 4;
      const int step = (w - start) / (offset_ ? 3 : 2);
      button_(root_, start + 1, 31, step - 2, 35, offset_ || changed_ ? "Latest" : "Chat options",
              offset_ || changed_ ? LATEST : NAV + OPTIONS, GREEN);
      if (offset_) button_(root_, start + step + 1, 31, step - 2, 35, "Newer", PREV);
      if (count_ == 4) button_(root_, w - step + 1, 31, step - 2, 35, "Older", NEXT);
    }
    else if (page_ <= CONTACTS)
      tool(1, page_ == CHATS ? chat_types[filter_] : groups[filter_], FILTER, GREEN);
    else if (page_ == RESULTS)
      tool(1, "Search", NAV + SEARCH_EDIT, GREEN);
    else if (page_ == LOG_STATS)
      tool(1, "Graph", NAV + GRAPH, GREEN);
    else if (page_ == GRAPH)
      tool(1, "Values", NAV + LOG_STATS);
    if (page_ != THREAD) {
      const bool history = page_ == LOG_STATS || page_ == LOG_TESTS || page_ == GRAPH;
      if (offset_) tool(2, history ? "Newer" : "Prev", PREV);
      if (count_ == 4) tool(3, history ? "Older" : "Next", NEXT);
    }
    lv_obj_set_y(list_, 70);
    lv_obj_set_height(list_, h - 110);
    if (page_ == CHANNELS) {
      lv_obj_set_height(list_, h - 150);
      button_(root_, 3, h - 78, w - 6, 37, "Refresh channels", RELOAD_CHANNELS);
    }
    if (page_ == THREAD) {
      if (!offset_) {
        lv_obj_set_height(list_, h - 151);
        button_(root_, 3, h - 78, w / 2 - 5, 37, "Quick reply", NAV + QUICK);
        button_(root_, w / 2, h - 78, w / 2 - 3, 37, "Write", NAV + COMPOSE, GREEN);
      }
    }
    if (page_ == GRAPH && !loading_ && count_) {
      int rssi[24]{}, snr[24]{};
      uint32_t first = 0, last = 0;
      int n = 0;
      for (int i = 0; i < count_; ++i) {
        SignalPoint sample[6]{};
        unsigned size = unpack_points(rows_[i], sample);
        for (unsigned j = 0; j < size && n < 24; ++j) {
          if (!n) last = sample[j].ts;
          first = sample[j].ts;
          rssi[n] = sample[j].rssi;
          snr[n++] = int(sample[j].snr);
        }
      }
      std::reverse(rssi, rssi + n);
      std::reverse(snr, snr + n);
      row_(stamp(first) + " to " + stamp(last) + "\nRSSI   -140 to -30 dBm");
      chart_(rssi, n, -140, -30, 0x42D8AC);
      row_("SNR   -25 to +25 dB");
      chart_(snr, n, -25, 25, 0x77B9F7);
      arrows();
      return;
    }
    int shown = 0;
    if (!loading_)
      for (int j = 0; j < count_; j++) {
        int i = page_ == THREAD ? count_ - j - 1 : j;
        auto &r = rows_[i];
        if (page_ == THREAD && (r.flags & OUTGOING)) {
          bool updated = false;
          for (int newer = 0; newer < i; ++newer) {
            const auto &next = rows_[newer];
            if (same_send(next, r) && strcmp(next.meta, r.meta)) updated = true;
          }
          if (updated) continue;
        }
        ++shown;
        if (page_ == THREAD) {
          message_bubble_(r, ITEM + i);
        } else if (page_ == CHANNELS || page_ == CHATS) {
          conversation_row_(r, ITEM + i);
        } else if (page_ == RESULTS) {
          row_(display_name(r) + "   " + stamp(r.ts) + "\n" + r.sender + ": " + r.text, ITEM + i);
        } else if (page_ == ARCHIVE_LIST) {
          row_(display_name(r) + "   " + to_string((r.id + 1023ull) / 1024) + " KiB\n" + r.text, ITEM + i);
        } else if (page_ >= LOG_STATS)
          row_(stamp(r.ts) + "\n" + r.text);
        else {
          Str s = r.flags & UNREAD ? "NEW  " : "";
          if (r.flags & PINNED) s += "^ ";
          if (r.flags & FAVORITE) s += "* ";
          if (r.flags & MUTED) s += "[M] ";
          s += display_name(r) + "  " + r.sender;
          button_(list_, 3, y_, width_() - 50, 46, s, ITEM + i, r.flags & UNREAD ? GREEN : TILE);
          y_ += 50;
        }
      }
    if (page_ == THREAD && !offset_ && sending_.key[0] && !strcmp(sending_.key, chat_.key)) {
      message_bubble_(sending_, 0);
      ++shown;
    }
    if (!shown && !loading_ && page_ == CHANNELS && channel_search_) {
      row_("No saved match for " + channel_query_);
      row_("Join a hashtag", JOIN_CHANNEL, GREEN);
      ++shown;
    }
    if (!shown)
      row_(loading_         ? "Loading..."
           : filter_        ? "No more matching entries"
           : offset_        ? "End of history"
           : page_ == CHANNELS ? "No channels yet. Tap Refresh channels."
           : page_ == RESULTS ? "No matching messages"
           : page_ == CHATS ? "Open Channels to start a chat."
                            : "No saved records");
    if ((returning || page_ == CHATS || page_ == CHANNELS) && scroll > 0 && !loading_) {
      lv_obj_update_layout(list_);
      lv_obj_scroll_to_y(list_, scroll, LV_ANIM_OFF);
    }
    if (page_ == THREAD && shown && !returning) {
      lv_obj_update_layout(list_);
      lv_obj_scroll_to_y(list_, lv_obj_get_scroll_bottom(list_), LV_ANIM_OFF);
    }
    arrows();
    return;
  }
  auto toggle = [&](Toggle t) {
    row_(Str(toggle_names[t]) + (on(t) ? "    ON" : "    OFF"), SWITCH + t, on(t) ? GREEN : TILE);
  };
  auto number = [&](Setting n) {
    row_(Str(number_names[n]) + "    " + to_string(int(value(n))) + "    +", NUMBER + n);
  };
  auto section = [&](const char *title) {
    auto *line = lv_obj_create(list_);
    lv_obj_remove_style_all(line);
    lv_obj_set_size(line, w - 54, 1);
    lv_obj_set_pos(line, 5, y_ + 3);
    lv_obj_set_style_bg_color(line, lv_color_hex(drawn_dark_ ? 0x666666 : 0xAAAAAA), 0);
    lv_obj_set_style_bg_opa(line, LV_OPA_COVER, 0);
    lv_obj_set_clickable(line, false);
    auto *l = lv_label_create(list_);
    lv_obj_set_pos(l, 6, y_ + 8);
    lv_obj_set_style_text_font(l, chat_font(true), 0);
    lv_obj_set_style_text_color(l, lv_color_hex(drawn_dark_ ? 0xCCCCCC : 0x333333), 0);
    lv_label_set_text(l, title);
    y_ += 28;
  };
  switch (page_) {
    case SETTINGS:
      section("RADIO & NETWORK");
      row_("Companion & radio", NAV + RADIO);
      row_("Connections", NAV + NETWORK);
      row_("Mesh settings", NAV + MESH);
      row_("Signal & activity", NAV + STATS);
      section("HARDWARE");
      row_("Display & touch", NAV + DISPLAY);
      row_("Hardware check", NAV + HARDWARE);
      section("MESSAGES");
      row_("Notifications", NAV + LIGHTS);
      row_("Messages & storage", NAV + DATA_MENU);
      section("SYSTEM");
      row_("System & help", NAV + SYSTEM_MENU);
      break;
    case SYSTEM_MENU:
      row_("Quick guide", NAV + TIPS);
      row_("Lock screen", NAV + LOCKED);
      row_("Restart terminal", RESTART, RED);
      break;
    case DATA_MENU:
      row_("SD archive", NAV + CARD);
      row_("Custom quick reply", NAV + EDIT_REPLY);
      row_("Mark all as read", READ_ALL);
      break;
    case DISPLAY:
      row_(Str("Text size   ") + (font_size_ == 0 ? "Small" : font_size_ == 1 ? "Normal" : "Large"), TEXT_SIZE);
      toggle(DARK_MODE);
      toggle(INVERT_PANEL);
      row_("Calibrate touch", CAL_START, GREEN);
      toggle(AUTO_LIGHT);
      number(BRIGHT);
      number(MINIMUM);
      number(MAXIMUM);
      number(TIMEOUT_S);
      toggle(SCREEN);
      break;
    case LIGHTS:
      toggle(QUIET);
      number(START_HOUR);
      number(END_HOUR);
      number(NIGHT);
      toggle(WAKE_DM);
      toggle(WAKE_CH);
      toggle(WAKE_MENTION);
      row_("Test purple pulse", TEST, GREEN);
      toggle(LED);
      number(LED_LEVEL);
      number(SPEED);
      toggle(PERSIST);
      toggle(LINK_ALERT);
      toggle(ERRORS);
      break;
    case PHONE: {
      int s = link_->remaining_seconds();
      row_(s < 0 ? "Released until resumed" : s ? to_string(s) + " seconds left" : "Bridge enabled");
      row_("Resume / reconnect", RECONNECT, GREEN);
      for (int i = 0; i < 5; ++i)
        row_(i == 4 ? "Release until resumed" : to_string(minutes[i]) + " minutes", TAKE + i);
      break;
    }
    case NETWORK: {
#ifdef ESPHOME_PROJECT_VERSION
      row_("CYD " ESPHOME_PROJECT_VERSION);
#endif
      char address[64]{};
      row_(Str(link_->ble_ready() ? "BLE connected  " : "BLE offline  ") + db(in_[2]->state) +
           (link_->tcp_connected() ? "\nTCP client connected" : link_->host() ? "\nTCP waiting" : "\nTCP off / Set HA IP"));
      row_(Str(online() ? "HA API active" : "HA API offline") + "  /  " + db(in_[1]->state) + "\n" +
           network::get_ip_addresses()[0].str_to(address));
      row_("Heap " + to_string(esp_get_free_heap_size()) + "  Min " +
           to_string(esp_get_minimum_free_heap_size()) + "\nLargest " +
           to_string(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)) + "  Up " +
           to_string(int(in_[3]->state)) + "s");
      row_("Phone takeover", NAV + PHONE);
      break;
    }
    case CARD:
      row_(Str(sd_->status()) + "  " + to_string(int(sd_->usage())) + "% used\n" + to_string(sd_->used_mb()) +
           " / " + to_string(sd_->total_mb()) + " MiB   Free " + to_string(sd_->free_mb()));
      row_(to_string(sd_->messages()) + " messages   " + to_string(sd_->contacts()) + " contacts\nLast " +
           stamp(sd_->last_write()) + "   Errors " + to_string(sd_->errors()));
      row_("Channels " + to_string(sd_->channel_days()) + "d  Reserve " + to_string(sd_->reserve_mb()) +
           " MiB\n" + (sd_->mounted() && sd_->usage() < 90 ? "Logging available" : "Logging paused"));
      row_("Safe unmount", UNMOUNT);
      row_("Remount", REMOUNT);
      row_("Rebuild index", REBUILD);
      row_("Browse chats by size", NAV + ARCHIVE_LIST, GREEN);
      break;
    case MESH:
      row_(to_string(sd_->contacts()) + " cached entries   /   Refresh", REFRESH, GREEN);
      row_(link_->local_only() ? "Resume HA connection" : "Local mode / pause HA", MODE, GREEN);
      row_("Repeaters", ENTER);
      row_("Refresh repeater list", SYNC_REPEATERS);
      row_("Network activity", NAV + ACTIVITY);
      row_("Recent packets", NAV + PACKETS);
      row_("Radio", NAV + RADIO);
      if (fresh_()) {
        row_("Advertise locally", ADVERT);
        row_("Flood advertisement", FLOOD);
      }
      break;
    case POWER_EDIT:
      row_("TX power  " + to_string(link_->power_dbm()) + " dBm   Max " + to_string(link_->max_dbm()));
      row_("Proposed  " + to_string(power_choice_) + " dBm", APPLY_POWER, GREEN);
      row_("Decrease by 1 dB", POWER_DOWN);
      row_("Increase by 1 dB", POWER_UP);
      if (previous_power_ >= -9) row_("Restore " + to_string(previous_power_) + " dBm", RESTORE_POWER);
      break;
    case DISCOVER: {
      auto &scan = meshcore_ble_bridge::discovery;
      if (scan.active()) row_("Stop scan", STOP_SCAN);
      else row_("Scan again", START_SCAN, GREEN);
      if (!scan.active() && !scan.count()) row_("None found. Disconnect the phone and check Companion mode.");
      if (scan.count()) row_("Verify the MAC before pairing.");
      for (unsigned i = 0; i < scan.count(); ++i) {
        const auto &radio = scan.at(i);
        row_(Str(radio.name) + "   " + to_string(radio.rssi) + " dBm\n" +
             meshcore_ble_bridge::format_mac(radio.address), PICK_SCAN + i);
      }
      break;
    }
    case PROFILES: {
      section("SAVED COMPANIONS");
      unsigned saved = 0;
      for (unsigned i = 0; i < 4; ++i) {
        const auto address = link_->profile_address(i);
        if (!address) continue;
        ++saved;
        const bool current = address == link_->companion_address();
        row_(Str(current ? "Current" : "Switch to") + "\n" + meshcore_ble_bridge::format_mac(address),
             current ? 0 : PICK_PROFILE + i);
      }
      if (!saved) row_("No saved profiles");
      if (link_->companion_address()) row_("Forget device", FORGET, RED);
      if (link_->overridden()) row_("Reset active to YAML", PAIR_RESET);
      break;
    }
    case COMPANION:
      row_("Find companion", START_SCAN, GREEN);
      row_("Saved devices", NAV + PROFILES);
      row_(pair_mac_ ? "BLE MAC\n" + meshcore_ble_bridge::format_mac(pair_mac_) : "BLE MAC\nTap to enter", NAV + MAC_EDIT);
      row_(pin_changed_ ? "BLE PIN\nEdited" : link_->passkey() != UINT32_MAX && pair_mac_ == link_->companion_address() ?
           "BLE PIN\nSaved" : "BLE PIN\nEnter 6 digits", NAV + PIN_EDIT);
      row_(pair_ip_ ? "Home Assistant IP\n" + meshcore_ble_bridge::format_host(pair_ip_) :
           "Home Assistant IP\nOptional / Bridge off", NAV + IP_EDIT);
      row_("Save and restart", PAIR_SAVE, GREEN);
      if (link_->companion_address()) row_("Forget device", FORGET, RED);
      break;
    case STATS:
    case RADIO:
      if (page_ == RADIO) {
        row_("Companion", NAV + COMPANION, GREEN);
        if (link_->local_ready() && !node_.empty()) {
          row_("Rename companion", NAV + RENAME_EDIT, GREEN);
          if (link_->max_dbm() >= -9 && link_->power_dbm() >= -9)
            row_("Adjust TX power", NAV + POWER_EDIT);
          if (!prior_name_.empty()) row_("Restore " + prior_name_, UNDO_NAME);
        } else row_(link_->local_only() ? "Waiting for companion" : "Local mode / pause HA", MODE);
        row_("Phone handoff", NAV + PHONE);
      } else {
        row_("Network activity", NAV + ACTIVITY, GREEN);
        row_("RSSI & SNR graphs", NAV + GRAPH);
      }
      if (link_->battery_mv()) row_("Battery   " + to_string(link_->battery_mv()) + " mV");
      row_((node_.empty() ? "Companion" : node_) + "   " + (battery_ < 0 ? "" : to_string(battery_) + "%") +
           "\n" + (rssi_ ? db(rssi_) : "--") + "    SNR " +
           (snr_ > -100 ? to_string(snr_).substr(0, 5) : "--"));
      if (!receiving_()) row_("Offline / cached values", 0, RED);
      row_(info_.empty() ? "Waiting for companion data" : info_);
      if (fresh_()) row_("Request statistics", UPDATE);
      row_("Antenna test", NAV + ANTENNA, GREEN);
      row_("Signal history", NAV + LOG_STATS);
      row_("Recent packets", NAV + PACKETS);
      break;
    case ACTIVITY: {
      auto &v = activity_;
      row_("Received per minute / last 12 min\nNewest on right");
      chart_(v.minute, 12, 0, std::max(4, *std::max_element(v.minute, v.minute + 12)), 0x42D8AC);
      row_("Since boot   " + to_string(v.direct) + " direct   " + to_string(v.channels) + " channel\n" +
           (v.last ? "Last RX " + to_string((millis() - v.last) / 1000) + "s ago" : "Waiting for first message"));
      row_("Sent / submitted " + to_string(v.sent) + "\nACK " + to_string(v.acknowledgements) +
           "   Failed " + to_string(v.failures));
      row_("Unread   " + to_string(sd_->unread_direct()) + " direct   " +
           to_string(sd_->unread_channel()) + " channel", NAV + CHATS);
      row_("Recent packets", NAV + PACKETS);
      break;
    }
    case ROUTE: {
      Str info = chat_.text;
      auto pos = info.find("Path: ");
      row_("Outbound route / cached");
      row_("Your radio", 0, GREEN);
      if (pos != Str::npos) {
        Str path = info.substr(pos + 6);
        size_t start = 0;
        int hops = 0;
        while (start < path.size()) {
          if (++hops > 12) {
            row_("Remaining hops in profile");
            break;
          }
          auto end = path.find(' ', start);
          row_(LV_SYMBOL_DOWN "   Hop " + path.substr(start, end - start));
          if (end == Str::npos) break;
          start = end + 1;
        }
      } else row_(info.empty() ? "No saved path" : info);
      row_(LV_SYMBOL_DOWN "   " + display_name(chat_), 0, GREEN);
      break;
    }
    case PACKETS:
      for (auto &p : packet_)
        if (!p.empty()) row_(p);
      if (packet_[0].empty()) row_("Waiting for activity");
      break;
    case ANTENNA: {
      row_(testing_ ? "Stop & save"
                    : "Start  /  " + (test_channel_.empty() ? Str("All sources") : test_channel_),
           RUN, GREEN);
      if (!testing_ && !test_channel_.empty()) row_("Use all sources", ALL_TEST);
      auto &s = signal_;
      row_("Samples " + to_string(s.count) +
           (testing_ ? "    " + to_string((millis() - started_) / 1000) + " s" : "") + "\nLast " +
           (s.count ? db(s.last) : "--") + "   SNR " + (snr_ > -100 ? to_string(snr_).substr(0, 5) : "--"));
      if (s.count) {
        row_("Min " + to_string(s.low) + "   Max " + to_string(s.high) + "   Avg " +
             to_string(s.sum / s.count));
        for (int i = 0; i < std::min(24, s.count); i++) {
          int val = s.samples[(std::max(0, s.count - 24) + i) % 24];
          int height = std::clamp((val + 145) / 2, 2, 60);
          auto *bar = lv_obj_create(list_);
          lv_obj_remove_style_all(bar);
          lv_obj_set_pos(bar, 8 + i * 11, y_ + 60 - height);
          lv_obj_set_size(bar, 9, height);
          lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
          lv_obj_set_style_bg_color(bar, lv_color_hex(0xFFFFFF), 0);
        }
        y_ += 65;
      }
      row_("Previous tests", NAV + LOG_TESTS);
      if (!testing_) row_("Reset results", RESET);
      break;
    }
    case PROFILE:
      row_(display_name(chat_) + "   /   " + chat_.sender + "\n" + chat_.key + "\n" + chat_.text);
      row_("Open conversation", NAV + THREAD, GREEN);
      row_("Favorite / mute / pin", NAV + OPTIONS);
      if (chat_.flags & DIRECT) {
        row_("View cached route", NAV + ROUTE, GREEN);
        if (!fresh_()) break;
        row_("Trace route", TRACE);
        row_("Request telemetry", TELEMETRY);
        row_("Discover path", DISCOVER_PATH);
        row_("Repeater status", STATUS);
      }
      break;
    case DETAIL:
      if (detail_from_ == RESULTS) row_("Open conversation", NAV + THREAD, GREEN);
      row_(Str(detail_.sender) + "   " + stamp(detail_.ts) + "\n" +
           (detail_.flags & DIRECT ? "Direct" : "Channel") + "   " + detail_.meta + "\n" + detail_.text);
      break;
    case OPTIONS:
      row_("Search this conversation", NAV + SEARCH_EDIT, GREEN);
      if (fresh_()) row_("Import recent HA chat", IMPORT_HISTORY);
      row_(chat_.flags & MUTED ? "Unmute" : "Mute", MUTE);
      row_(chat_.flags & FAVORITE ? "Remove favorite" : "Favorite", STARRED);
      row_(chat_.flags & PINNED ? "Unpin" : "Pin", PIN);
      if (!testing_ && channel_key(chat_.key)) row_("Test this channel", CHANNEL_TEST);
      row_("Export chat", EXPORT);
      row_("Clear local history", ERASE, RED);
      if (channel_key(chat_.key) && strcmp(chat_.key, "c0") && meshcore_ble_bridge::Companion::hashtag(chat_.name))
        row_("Leave channel", LEAVE_CHANNEL, RED);
      break;
    case QUICK:
      for (size_t i = 0; i < replies_.size(); i++) row_(replies_[i], REPLY + i);
      if (!custom_->state.empty()) row_(custom_->state, REPLY + replies_.size(), GREEN);
      break;
    case CONFIRM:
      if (confirm_ == START_SCAN) {
        row_("Scan for 12 seconds?");
        row_("Temporarily disconnects the radio and HA bridge. Your saved pairing stays.");
        row_("Start scan", OK, GREEN);
        break;
      }
      if (confirm_ == FORGET || confirm_ == USE_PROFILE) {
        const bool forget = confirm_ == FORGET;
        row_(Str(forget ? "Forget this device?\n" : "Switch to this profile?\n") +
             meshcore_ble_bridge::format_mac(forget ? link_->companion_address() : link_->profile_address(profile_index_)));
        row_(forget ? "Removes the CYD pairing settings. Keeps chats, HA IP and Bluetooth bond." :
             "Uses this radio's saved PIN, HA IP and chat history.");
        row_(forget ? "Forget and restart" : "Switch and restart", OK, forget ? RED : GREEN);
        break;
      }
      if (confirm_ == PAIR_SAVE || confirm_ == PAIR_RESET) {
        row_(confirm_ == PAIR_RESET ? "Reset BLE and HA IP to YAML defaults?" :
             Str(sd_->mounted() ? "Save to CYD + SD?" : "No SD: save on CYD?") + "\n" + meshcore_ble_bridge::format_mac(pair_mac_));
        row_("Restarts the CYD. HA will reconnect. The SD archive stays on the card.");
        row_("Confirm restart", OK, GREEN);
        break;
      }
      if (confirm_ == LEAVE_CHANNEL) {
        row_("Leave " + display_name(chat_) + " on the radio?");
        row_("Removes this hashtag for all clients. Keeps local history in SD archive.");
        row_("Leave channel", OK, RED);
        break;
      }
      if (confirm_ == JOIN_CHANNEL) {
        row_("Join " + join_name_ + "?");
        row_("Anyone with the hashtag can read it. Saves to an empty slot on your radio.");
        row_("Join channel", OK, GREEN);
        break;
      }
      row_(confirm_ == MODE ? "Pause HA TCP until resumed or restarted? Local mode reads the queue. Only 8 recent offline messages can replay to HA."
           : confirm_ == APPLY_POWER ? "Change TX power from " + to_string(link_->power_dbm()) +
             " to " + to_string(power_choice_) + " dBm? Check local limits and antenna gain."
           : confirm_ == RENAME ? "Rename radio from " + node_ + " to " + rename_ + "?"
           : confirm_ == ERASE   ? "Delete local history for " + display_name(chat_) + "? Radio settings stay unchanged."
           : confirm_ == FLOOD ? "Send a flood advertisement?"
                               : "Restart this terminal?");
      row_("Confirm", OK, RED);
      break;
    default:
      break;
  }
  if (scroll > 0) lv_obj_scroll_to_y(list_, scroll, LV_ANIM_OFF);
  arrows();
}

void Controller::compose_() {
  if (draft_key_ != chat_.key) {
    draft_.clear();
    draft_key_ = chat_.key;
  }
  int w = width_(), h = height_();
  int keys = h > w ? 176 : 141;
  button_(root_, 3, 1, 65, 35, "Back", BACK);
  button_(root_, w - 68, 1, 65, 35, pairing_editor_() ? "Set" : page_ == SEARCH_EDIT ? (joining_ ? "Next" : "Search") : page_ == RENAME_EDIT ? "Next" :
          page_ == EDIT_REPLY ? "Save" : "Send", SUBMIT, GREEN);
  counter_ = lv_label_create(root_);
  lv_obj_set_style_text_color(counter_, lv_color_hex(drawn_dark_ ? 0xFFFFFF : 0x00594B), 0);
  lv_obj_set_pos(counter_, 72, 10);
  int top = 38;
  if (h > w) {
    Str title = page_ == IP_EDIT ? "Home Assistant IPv4" : page_ == MAC_EDIT ? "BLE MAC / 12 hex digits" : page_ == PIN_EDIT ? "BLE PIN / 6 digits" :
                page_ == COMPOSE ? "To " + display_name(chat_) :
                page_ == SEARCH_EDIT ? (joining_ ? "Join hashtag, e.g. #1" : search_from_ == CHANNELS ? "Search saved channels" : "Search messages") :
                page_ == RENAME_EDIT ? "Radio name" : "Quick reply";
    button_(root_, 2, top, w - 4, 28, title, 0, TILE);
    top += 30;
  }
  editor_ = lv_textarea_create(root_);
  lv_obj_set_pos(editor_, 2, top);
  lv_obj_set_size(editor_, w - 4, h - keys - top - 2);
  lv_obj_set_style_pad_all(editor_, 4, 0);
  if (pairing_editor_()) {
    const bool pin = page_ == PIN_EDIT, ip = page_ == IP_EDIT;
    lv_textarea_set_one_line(editor_, true);
    lv_textarea_set_max_length(editor_, ip ? 15 : pin ? 6 : 17);
    lv_textarea_set_accepted_chars(editor_, ip ? "0123456789." : pin ? "0123456789" : "0123456789abcdefABCDEF:-");
    lv_textarea_set_placeholder_text(editor_, ip ? "Blank disables bridge" : pin ? "6-digit BLE PIN" : "AA:BB:CC:DD:EE:FF");
    if (ip && pair_ip_) lv_textarea_set_text(editor_, meshcore_ble_bridge::format_host(pair_ip_).c_str());
    if (pin) {
      lv_textarea_set_password_show_time(editor_, 0);
      lv_textarea_set_password_bullet(editor_, "*");
      lv_textarea_set_password_mode(editor_, true);
    }
  } else {
    lv_textarea_set_max_length(editor_, page_ == SEARCH_EDIT ? 64 : page_ == RENAME_EDIT ? 31 :
                            page_ == EDIT_REPLY ? 96 : 160);
    lv_textarea_set_text(editor_, page_ == SEARCH_EDIT ? query_.c_str() : page_ == RENAME_EDIT ? node_.c_str() : page_ == EDIT_REPLY ? custom_->state.c_str() : draft_.c_str());
  }
  lv_obj_add_event_cb(
      editor_, [](lv_event_t *e) { static_cast<Controller *>(lv_event_get_user_data(e))->update_count_(); },
      LV_EVENT_VALUE_CHANGED, this);
  auto *kb = lv_keyboard_create(root_);
  lv_obj_set_size(kb, w, keys);
  lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_style_pad_all(kb, 2, 0);
  lv_obj_set_style_pad_gap(kb, 2, 0);
  lv_obj_set_style_bg_color(editor_, lv_color_hex(drawn_dark_ ? 0x000000 : 0xFFFFFF), 0);
  lv_obj_set_style_text_color(editor_, lv_color_hex(drawn_dark_ ? 0xffffff : 0x101820), 0);
  lv_obj_set_style_bg_color(kb, lv_color_hex(drawn_dark_ ? 0 : 0xE7EDF2), 0);
  lv_obj_set_style_bg_color(kb, lv_color_hex(drawn_dark_ ? 0x121212 : 0xFFFFFF), LV_PART_ITEMS);
  lv_obj_set_style_text_color(kb, lv_color_hex(drawn_dark_ ? 0xffffff : 0x101820), LV_PART_ITEMS);
  if (page_ == PIN_EDIT || page_ == IP_EDIT) lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_NUMBER);
  lv_keyboard_set_textarea(kb, editor_);
  lv_obj_add_event_cb(
      kb, [](lv_event_t *e) { static_cast<Controller *>(lv_event_get_user_data(e))->action_ = BACK; },
      LV_EVENT_CANCEL, this);
  lv_obj_add_event_cb(
      kb, [](lv_event_t *e) { static_cast<Controller *>(lv_event_get_user_data(e))->action_ = SUBMIT; },
      LV_EVENT_READY, this);
  update_count_();

}

void Controller::update_count_() {
  if (pairing_editor_()) {
    lv_label_set_text(counter_, page_ == IP_EDIT ? "HA IP" : page_ == PIN_EDIT ? "BLE PIN" : "BLE MAC");
    return;
  }
  int limit = page_ == SEARCH_EDIT ? (joining_ ? 31 : 64) : page_ == RENAME_EDIT ? 31 : page_ == EDIT_REPLY ? 96 : budget(chat_.key, node_);
  int left = limit - int(strlen(lv_textarea_get_text(editor_)));
  lv_label_set_text(counter_, limit ? (to_string(left) + " bytes").c_str() : "Need radio name");
}

void Controller::send_(const Str &body) {
  if (body.find_first_not_of(" \t\r\n") == Str::npos || int(body.size()) > budget(chat_.key, node_)) {
    if (counter_)
      lv_label_set_text(counter_, "Check text");
    else
      notice_("Check name / length");
    return;
  }
  draft_ = body;
  if (channel_key(chat_.key)) {
    const auto slot = std::strtoul(chat_.key + 1, nullptr, 10);
    if (slot < 32 && !(link_->visible_channels() & (1u << slot))) {
      if (counter_) lv_label_set_text(counter_, "Not joined");
      else notice_("Channel is not joined");
      return;
    }
  }
  if (request_("send", chat_.key, body)) {
    sending_ = {};
    copy_text(sending_.key, chat_.key);
    copy_text(sending_.text, body);
    copy_text(sending_.meta, "queued ");
    sending_.flags = OUTGOING;
    sending_.ts = clock_->now().is_valid() ? clock_->timestamp_now() : 0;
    draft_.clear();
    go_(THREAD);
  } else if (counter_)
    lv_label_set_text(counter_, link_->ble_ready() ? "Try later" : "BLE offline");
}

void Controller::finish_profile_(bool ok) {
  saving_profile_ = false;
  if (!ok) return notice_("SD save failed - retry");
  if (!link_->commit_profile()) return notice_("Busy or save failed - retry");
  pair_pin_ = 0;
  notice_("Restarting...");
  App.safe_reboot();
}

void Controller::handle_(int a) {
  if (saving_profile_) return;
  if (preview_ && a != OPEN_PREVIEW && a != CLOSE_PREVIEW) close_preview_();
  if (a >= PANEL_OPEN && a <= PANEL_RADIO) return control_action_(a);
  if (controls_) {
    if (a != NAV + CHATS && a != NAV + CHANNELS && a != NAV + CONTACTS) return;
    close_controls_();
  }
  auto &scan = meshcore_ble_bridge::discovery;
  if (a == TEXT_SIZE) {
    font_size_ = (font_size_ + 1) % 3;
    if (!font_pref_.save(&font_size_)) notice_("Size changed for session");
    paint_ = true;
    return;
  }
  if (a == START_SCAN || (a == OK && page_ == CONFIRM && confirm_ == START_SCAN)) {
    if (power_at_[1]) return notice_("Wait for Bluetooth");
    if (a == START_SCAN && link_->companion_address()) {
      if (page_ == DISCOVER) back_page_();
      confirm_ = START_SCAN;
      return go_(CONFIRM);
    }
    if (const char *problem = scan.start(*link_)) return notice_(problem);
    scan_running_ = true;
    scan_count_ = 0;
    return go_(DISCOVER);
  }
  if (a == STOP_SCAN) {
    scan_running_ = false;
    scan.stop();
    paint_ = true;
    return notice_("Scan stopped");
  }
  if (a >= PICK_SCAN && a < PICK_SCAN + 6) {
    if (page_ != DISCOVER || unsigned(a - PICK_SCAN) >= scan.count()) return;
    const auto address = scan.at(a - PICK_SCAN).address;
    if (pair_mac_ != address) {
      pair_pin_ = 0;
      pin_changed_ = false;
    }
    pair_mac_ = address;
    go_(COMPANION);
    return notice_(address == link_->companion_address() ? "Current radio found" : "Check MAC and enter PIN");
  }
  if (a >= PICK_PROFILE && a < PICK_PROFILE + 4) {
    if (page_ != PROFILES || !link_->profile_address(a - PICK_PROFILE)) return;
    profile_index_ = a - PICK_PROFILE;
    confirm_ = USE_PROFILE;
    return go_(CONFIRM);
  }
  if (a == FORGET) {
    confirm_ = FORGET;
    return go_(CONFIRM);
  }
  if (a == PAIR_SAVE || a == PAIR_RESET) {
    if (page_ != COMPANION && page_ != PROFILES) return;
    if (a == PAIR_SAVE && !link_->profile_space(pair_mac_)) return notice_("Full - forget a device first");
    if (a == PAIR_SAVE && !pair_mac_) return notice_("Enter BLE MAC first");
    if (a == PAIR_SAVE && !pin_changed_ &&
        (pair_mac_ != link_->companion_address() || link_->passkey() == UINT32_MAX))
      return notice_("Enter the new BLE PIN");
    confirm_ = a;
    go_(CONFIRM);
    return;
  }
  if (a >= TAKE && a < TAKE + 5) {
    link_->takeover(minutes[a - TAKE]);
    notice_("Radio released to phone");
    paint_ = true;
    return;
  }
  if (a >= REPLY) {
    const size_t i = a - REPLY;
    draft_ = i == replies_.size() ? custom_->state : Str(replies_[i]);
    draft_key_ = chat_.key;
    go_(COMPOSE);
    return;
  }
  if (a >= NUMBER) {
    auto *n = numbers_[a - NUMBER];
    float next = n->state + n->traits.get_step();
    n->make_call().set_value(next > n->traits.get_max_value() ? n->traits.get_min_value() : next).perform();
    paint_ = true;
    return;
  }
  if (a >= SWITCH) {
    toggles_[a - SWITCH]->toggle();
    paint_ = true;
    return;
  }
  if (a == OPEN_PREVIEW || a == CLOSE_PREVIEW) {
    if (!preview_) return;
    close_preview_();
    if (a == OPEN_PREVIEW && page_ != LOCKED && !editor_) {
      go_(CHATS);
      chat_ = incoming_;
      go_(THREAD);
    }
    return;
  }
  if (a == JOIN_CHANNEL || a == RELOAD_CHANNELS) {
    if (page_ != CHANNELS) return;
    if (link_->scanning()) return notice_("Channel scan running");
    if (a == RELOAD_CHANNELS) {
      if (!link_->channels()) return notice_("Radio busy / offline");
      channel_search_ = false;
      go_(CHANNELS);
      notice_("Refreshing channels...");
    } else {
      joining_ = true;
      query_ = channel_search_ && !channel_query_.empty() ? channel_query_ : "#";
      if (query_.front() != '#') query_ = "#" + query_;
      search_from_ = CHANNELS;
      go_(SEARCH_EDIT);
    }
    return;
  }
  if (a == HIDE_ACTIONS) {
    revealed_ = -1;
    paint_ = true;
    return;
  }
  if ((page_ == CHANNELS || page_ == CHATS) && (a == NAV + OPTIONS || a == LEAVE_CHANNEL || a == ERASE)) {
    if (revealed_ < 0 || loading_) return;
    history_.changed_chat();
  }
  if (a == LEAVE_CHANNEL) {
    if (!channel_key(chat_.key) || !strcmp(chat_.key, "c0") || !meshcore_ble_bridge::Companion::hashtag(chat_.name))
      return notice_("Protected channel");
    confirm_ = LEAVE_CHANNEL;
    go_(CONFIRM);
    return;
  }
  if (a >= ITEM) {
    if (loading_ || a - ITEM >= count_) return;
    if ((page_ == CHANNELS || page_ == CHATS) &&
        !directory_visible(rows_[a - ITEM], false, 0, link_->visible_channels())) {
      refresh_();
      return notice_("Channel no longer joined");
    }
    if (page_ != THREAD && page_ != RESULTS) history_.changed_chat();
    if (page_ == CHANNELS) {
      chat_ = rows_[a - ITEM];
      go_(THREAD);
    } else if (page_ == RESULTS) {
      if (search_from_ == CHATS) chat_ = rows_[a - ITEM];
      detail_ = rows_[a - ITEM];
      detail_from_ = RESULTS;
      go_(DETAIL);
    } else if (page_ == ARCHIVE_LIST) {
      chat_ = rows_[a - ITEM];
      go_(OPTIONS);
    } else if (page_ == THREAD) {
      detail_ = rows_[a - ITEM];
      detail_from_ = THREAD;
      go_(DETAIL);
    } else {
      chat_ = rows_[a - ITEM];
      go_(page_ == CHATS ? THREAD : PROFILE);
    }
    return;
  }
  if (a >= NAV) {
    if (a == NAV + COMPANION) {
      pair_ip_ = link_->host();
      pair_mac_ = link_->companion_address();
      pair_pin_ = 0;
      pin_changed_ = false;
    }
    if (a == NAV + OPTIONS && page_ == THREAD && changed_) {
      go_(THREAD);
      return;
    }
    if (a == NAV + SEARCH_EDIT && page_ != RESULTS) {
      joining_ = false;
      query_ = page_ == CHANNELS ? channel_query_ : "";
      search_from_ = page_ == CHANNELS ? CHANNELS : page_ == OPTIONS ? THREAD : CHATS;
    }
    if (a == NAV + POWER_EDIT) power_choice_ = link_->power_dbm();
    go_(Page(a - NAV));
    return;
  }
  switch (a) {
    case CHECK_RED:
    case CHECK_GREEN:
    case CHECK_BLUE:
      test_rgb_ = a == CHECK_RED ? 0xff0000 : a == CHECK_GREEN ? 0x00ff00 : 0x0000ff;
      test_at_ = millis();
      break;
    case CAL_START:
      start_calibration();
      break;
    case SCROLL_UP:
    case SCROLL_DOWN:
      if (list_) {
        int step = std::max(30, int(lv_obj_get_height(list_)) - 25);
        lv_obj_scroll_by_bounded(list_, 0, a == SCROLL_UP ? step : -step, LV_ANIM_OFF);
      }
      break;
    case CHECK_SD:
      if (!sd_->mounted()) notice_("SD offline");
      else if (!sd_->self_test()) notice_("Archive busy");
      break;
    case UNLOCK:
      go_(CHATS);
      break;
    case BACK:
      return back_page_();
    case PREV:
      go_(page_, std::max(0, offset_ - (page_ == GRAPH ? 24 : 4)));
      break;
    case NEXT:
      go_(page_, offset_ + (page_ == GRAPH ? 24 : 4));
      break;
    case LATEST:
      go_(THREAD);
      break;
    case FILTER:
      if (page_ == CHANNELS) {
        channel_search_ = false;
        go_(CHANNELS);
        break;
      }
      filter_ = (filter_ + 1) % (page_ == CHATS ? 7 : 8);
      if (page_ == CONTACTS && filter_ == 6) ++filter_;  // Channels has its own tab.
      go_(page_);
      break;
    case SYNC_REPEATERS:
      request_("refresh");
      [[fallthrough]];
    case ENTER:
      go_(CONTACTS);
      filter_ = 3;
      refresh_();
      break;
    case SUBMIT:
      // A second keyboard event may arrive after navigation but before redraw.
      if (editor_ && pairing_editor_()) {
        const auto *input = lv_textarea_get_text(editor_);
        if (page_ == IP_EDIT) {
          if (!*input) pair_ip_ = 0;
          else if (!meshcore_ble_bridge::parse_host(input, pair_ip_))
            return lv_label_set_text(counter_, "Invalid IP");
        } else if (page_ == MAC_EDIT) {
          auto mac = meshcore_ble_bridge::parse_mac(input);
          if (!mac) return lv_label_set_text(counter_, "Invalid MAC");
          pair_mac_ = mac;
        } else {
          if (!meshcore_ble_bridge::parse_pin(input, pair_pin_)) return lv_label_set_text(counter_, "Need 6 digits");
          pin_changed_ = true;
          lv_textarea_set_text(editor_, "");
        }
        go_(COMPANION);
        break;
      }
      if (!editor_ || (page_ != COMPOSE && page_ != EDIT_REPLY && page_ != SEARCH_EDIT && page_ != RENAME_EDIT))
        break;
      if (page_ == SEARCH_EDIT || page_ == RENAME_EDIT) {
        Str input = lv_textarea_get_text(editor_);
        if (input.empty() || input.find_first_not_of(" \t\r\n") == Str::npos ||
            input.find_first_of("\r\n") != Str::npos || input.size() > (page_ == SEARCH_EDIT ? 64 : 31)) {
          lv_label_set_text(counter_, "Invalid input");
        } else if (page_ == SEARCH_EDIT) {
          query_ = input;
          if (search_from_ == CHANNELS) {
            if (joining_) {
              if (input.front() != '#') input = "#" + input;
              if (!meshcore_ble_bridge::Companion::hashtag(input)) {
                lv_label_set_text(counter_, "Check tag");
                break;
              }
              join_name_ = input;
              confirm_ = JOIN_CHANNEL;
              go_(CONFIRM);
              break;
            }
            channel_query_ = input;
            channel_search_ = true;
            go_(CHANNELS);
          } else go_(RESULTS);
        } else {
          rename_ = input;
          confirm_ = RENAME;
          go_(CONFIRM);
        }
      } else if (page_ == EDIT_REPLY) {
        Str s = lv_textarea_get_text(editor_);
        if (s.size() <= 96) {
          custom_->make_call().set_value(s).perform();
          go_(SETTINGS);
        }
      } else
        send_(lv_textarea_get_text(editor_));
      break;
    case REFRESH:
      request_("refresh");
      break;
    case ADVERT:
      request_("advert");
      break;
    case UPDATE:
      request_("stats");
      break;
    case TRACE:
      request_("trace", chat_.key);
      break;
    case TELEMETRY:
      request_("telemetry", chat_.key);
      break;
    case DISCOVER_PATH:
      request_("path", chat_.key);
      break;
    case STATUS:
      request_("status", chat_.key);
      break;
    case RECONNECT:
      link_->takeover(0);
      notice_("Reconnecting BLE...");
      paint_ = true;
      break;
    case READ_ALL:
      read_all();
      break;
    case TEST:
      test_led();
      notice_("Testing LED");
      break;
    case REMOUNT:
      if (!sd_->remount()) notice_("Archive busy");
      break;
    case UNMOUNT:
      if (!sd_->unmount()) notice_("Archive busy");
      break;
    case REBUILD:
      if (!sd_->rebuild()) notice_("Archive busy");
      break;
    case EXPORT:
      notice_(sd_->export_chat(chat_.key) ? "Export requested" : "Busy");
      break;
    case POWER_UP:
    case POWER_DOWN:
      if (!link_->local_ready() || link_->max_dbm() < -9) {
        go_(RADIO);
        break;
      }
      power_choice_ = std::clamp(power_choice_ + (a == POWER_UP ? 1 : -1), -9, int(link_->max_dbm()));
      paint_ = true;
      break;
    case RESTORE_POWER:
      power_choice_ = previous_power_;
      [[fallthrough]];
    case APPLY_POWER:
      confirm_ = APPLY_POWER;
      go_(CONFIRM);
      break;
    case IMPORT_HISTORY:
      request_("history", chat_.key);
      go_(THREAD);
      break;
    case UNDO_NAME:
      rename_ = prior_name_;
      confirm_ = RENAME;
      go_(CONFIRM);
      break;
    case MODE:
      if (link_->local_only()) {
        notice_(link_->set_local_only(false) ? "HA access resumed" : "Radio busy");
        go_(MESH);
        break;
      }
      [[fallthrough]];
    case ERASE:
    case RESTART:
    case FLOOD:
      confirm_ = a;
      go_(CONFIRM);
      break;
    case OK:
      if (page_ != CONFIRM) break;
      if (confirm_ == FORGET || confirm_ == USE_PROFILE) {
        if (link_->in_flight()) return notice_("Radio busy - retry");
        if (!(confirm_ == FORGET ? link_->forget_profile() : link_->select_profile(profile_index_)))
          return notice_("Save failed - retry");
        notice_("Restarting...");
        App.safe_reboot();
        break;
      }
      if (confirm_ == PAIR_SAVE || confirm_ == PAIR_RESET) {
        if (link_->in_flight()) return notice_("Radio busy - retry");
        const bool card = sd_->mounted() && confirm_ == PAIR_SAVE;
        if (!link_->stage_profile(pair_mac_, pin_changed_ ? pair_pin_ : link_->passkey(),
                                  pair_ip_, confirm_ == PAIR_RESET, card))
          return notice_("Check pairing settings");
        saving_profile_ = true;
        if (!card) return finish_profile_(true);
        notice_("Saving to SD...");
        if (!sd_->save_profile(link_->slot(), link_->packet(), [this](bool ok) { finish_profile_(ok); }))
          finish_profile_(false);
        break;
      }
      if (confirm_ == LEAVE_CHANNEL) {
        if (!link_->leave(std::strtoul(chat_.key + 1, nullptr, 10), chat_.name))
          return notice_("Radio busy / offline");
        go_(CHANNELS);
        notice_("Checking channel...");
      } else if (confirm_ == JOIN_CHANNEL) {
        bool started = link_->channels(join_name_);
        channel_search_ = false;
        go_(CHANNELS);
        notice_(started ? "Checking free slots..." : "Radio busy / offline");
      } else if (confirm_ == MODE) {
        notice_(link_->set_local_only(true) ? "HA paused / starting local" : "Radio busy");
        go_(MESH);
      } else if (confirm_ == APPLY_POWER) {
        int old = link_->power_dbm();
        if (link_->set_power(power_choice_)) {
          previous_power_ = old;
          notice_("Checking new TX power");
        } else notice_("Radio busy or invalid power");
        go_(RADIO);
      } else if (confirm_ == RENAME) {
        if (link_->rename(rename_)) {
          prior_name_ = node_;
          notice_("Checking new radio name");
        } else notice_("Radio busy or invalid name");
        go_(RADIO);
      } else if (confirm_ == ERASE) {
        if (sd_->clear_chat(chat_.key)) go_(CHATS);
        else notice_("Archive busy");
      } else if (confirm_ == FLOOD) {
        request_("flood");
        go_(MESH);
      } else if (confirm_ == RESTART) {
        notice_("Restarting...");
        App.safe_reboot();
      }
      break;
    case CHANNEL_TEST:
      test_channel_ = chat_.key;
      go_(ANTENNA);
      break;
    case ALL_TEST:
      test_channel_.clear();
      paint_ = true;
      break;
    case RUN:
      if (testing_) {
        auto &s = signal_;
        Str result = (test_channel_.empty() ? Str("All") : test_channel_) + " " +
                     to_string((millis() - started_) / 1000) + "s  Samples " + to_string(s.count);
        if (s.count)
          result +=
              " Min " + to_string(s.low) + " Max " + to_string(s.high) + " Avg " + to_string(s.sum / s.count);
        if (!sd_->log_sample("antenna", result, clock_->timestamp_now())) notice_("Result in RAM only");
        request_("antenna_stop");
        testing_ = false;
      } else if (request_("antenna_start", test_channel_)) {
        signal_ = {};
        testing_ = true;
        started_ = millis();
      }
      paint_ = true;
      break;
    case RESET:
      signal_ = {};
      paint_ = true;
      break;
    case PIN:
    case STARRED:
    case MUTE: {
      uint8_t next = chat_.flags ^ (a == PIN ? PINNED : a == MUTE ? MUTED : FAVORITE);
      if (sd_->save_flags(chat_.key, next)) {
        chat_.flags = next;
        paint_ = true;
      } else
        notice_("Archive busy");
      break;
    }
    default:
      break;
  }
}
}  // namespace esphome::meshcore_controller

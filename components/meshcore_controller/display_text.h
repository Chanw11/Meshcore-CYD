#pragma once
#include <string>
#include <string_view>

namespace esphome::meshcore_controller {
// Display only. Never pass the substitutions to storage or to the radio.
inline std::string display_text(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  while (!text.empty()) {
    unsigned char first = text.front();
    if (first < 128) {
      out += first == '\n' || (first >= 32 && first < 127) ? char(first) : ' ';
      text.remove_prefix(1);
      continue;
    }
    size_t n = 1;
    while (n < text.size() && n < 4 && (text[n] & 0xc0) == 0x80) ++n;
    auto ch = text.substr(0, n);
    text.remove_prefix(n);
    if (first < 0xc2 || first > 0xf4 || n != (first < 0xe0 ? 2u : first < 0xf0 ? 3u : 4u)) {
      out += '?';
      continue;
    }
    if (ch == "\uf00c" || ch == "\uf077" || ch == "\uf078" || ch == "\uf062" || ch == "\uf063") {
      out += ch;  // LVGL check and arrows
      continue;
    }
    static constexpr std::string_view icons[] = {
      "\U0001f600\U0001f603\U0001f604\U0001f60a\U0001f642\u263a\U0001f601",
      "\U0001f602\U0001f923\U0001f606", "\U0001f609",
      "\U0001f622\U0001f62d\U0001f641\u2639\U0001f61e",
      "\u2764\u2665\U0001f499\U0001f49a\U0001f49c\U0001f60d\U0001f90d",
      "\U0001f44d", "\U0001f44e", "\U0001f525", "\U0001f4e1", "\u2705\u2713\u2714"
    };
    bool found = false;
    for (unsigned i = 0; i < sizeof(icons) / sizeof(*icons); ++i) {
      if (icons[i].find(ch) == std::string_view::npos) continue;
      out += "\xee\x80";  // U+E000 + index
      out += char(0x80 + i);
      found = true;
      break;
    }
    if (found) continue;
    struct Replacement { std::string_view chars, value; };
    static constexpr Replacement replacements[] = {
      {"\ufe0e\ufe0f\u200d\U0001f3fb\U0001f3fc\U0001f3fd\U0001f3fe\U0001f3ff", ""},
      {"\u2018\u2019", "'"}, {"\u201c\u201d", "\""}, {"\u2013\u2014\u2212", "-"},
      {"\u2026", "..."}, {"\u00a0", " "}, {"\u00b0", " deg"}, {"\U0001f44b", "[wave]"},
      {"\U0001f64f", "[thanks]"}, {"\U0001f389", "[party]"}, {"\U0001f680", "[rocket]"},
      {"\u00e0\u00e1\u00e2\u00e3\u00e4\u00e5", "a"}, {"\u00e8\u00e9\u00ea\u00eb", "e"},
      {"\u00ec\u00ed\u00ee\u00ef", "i"}, {"\u00f2\u00f3\u00f4\u00f5\u00f6", "o"},
      {"\u00f9\u00fa\u00fb\u00fc", "u"}, {"\u00f1", "n"}, {"\u00e7", "c"}
    };
    for (auto &entry : replacements) {
      if (entry.chars.find(ch) == std::string_view::npos) continue;
      out += entry.value;
      found = true;
      break;
    }
    if (!found) out += first == 0xf0 && (unsigned char)ch[1] == 0x9f ? "[emoji]" : "?";
  }
  return out;
}
}  // namespace esphome::meshcore_controller

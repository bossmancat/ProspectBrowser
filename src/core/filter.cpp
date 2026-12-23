#include "core/filter.h"

#include <algorithm>

#include "core/address.h"
#include "core/text.h"

namespace prospect {

namespace {

constexpr uint32_t kAnySubresource = kOther | kScript | kImage | kStylesheet | kXhr | kSubdocument |
                                     kFont | kMedia | kWebsocket | kPing | kObject;
constexpr uint32_t kNoToken = 0;  // rules that cannot be indexed live under this key

bool TokenChar(char c) { return IsAlnum(c) || c == '%'; }

uint32_t HashToken(std::string_view s) {
  uint32_t h = 2166136261u;
  for (unsigned char c : s) h = (h ^ (c >= 'A' && c <= 'Z' ? c + 32 : c)) * 16777619u;
  return h ? h : 1;
}

void TokensOf(std::string_view s, std::vector<uint32_t>& out) {
  for (size_t i = 0; i < s.size();) {
    if (!TokenChar(s[i])) {
      i++;
      continue;
    }
    size_t start = i;
    while (i < s.size() && TokenChar(s[i])) i++;
    out.push_back(HashToken(s.substr(start, i - start)));
  }
}

bool IsSeparator(char c) { return !IsAlnum(c) && c != '_' && c != '-' && c != '.' && c != '%'; }

bool HostMatches(std::string_view host, std::string_view domain) {
  if (host.size() == domain.size()) return host == domain;
  return host.size() > domain.size() && host.ends_with(domain) && host[host.size() - domain.size() - 1] == '.';
}

// Matches `p` at exactly text[t...]. '*' spans anything, '^' is one separator or the end.
bool MatchHere(std::string_view p, std::string_view text, size_t t, bool to_end) {
  size_t i = 0, star = std::string_view::npos, mark = 0;
  for (;;) {
    if (i == p.size()) {
      if (!to_end || t == text.size()) return true;
    } else if (p[i] == '*') {
      star = ++i;
      mark = t;
      continue;
    } else if (t < text.size()) {
      if (p[i] == '^' ? IsSeparator(text[t]) : p[i] == text[t]) {
        i++;
        t++;
        continue;
      }
    } else if (p[i] == '^') {
      i++;
      continue;
    }
    if (star == std::string_view::npos || mark >= text.size()) return false;
    i = star;
    t = ++mark;
  }
}

uint32_t TypeOption(std::string_view name) {
  if (name == "script") return kScript;
  if (name == "image") return kImage;
  if (name == "stylesheet" || name == "css") return kStylesheet;
  if (name == "xmlhttprequest" || name == "xhr") return kXhr;
  if (name == "subdocument" || name == "frame") return kSubdocument;
  if (name == "font") return kFont;
  if (name == "media") return kMedia;
  if (name == "websocket") return kWebsocket;
  if (name == "ping" || name == "beacon") return kPing;
  if (name == "object") return kObject;
  if (name == "other") return kOther;
  if (name == "document" || name == "doc") return kDocument;
  if (name == "popup") return kPopup;
  return 0;
}

}  // namespace

FilterEngine::FilterEngine(std::shared_ptr<const PublicSuffixes> suffixes) : suffixes_(std::move(suffixes)) {}

void FilterEngine::AddList(std::string_view text) {
  size_t first = rules_.size();
  for (auto raw : Split(text, '\n')) {
    auto line = Trim(raw);
    if (line.empty() || line[0] == '!' || line[0] == '[') continue;
    // Element hiding uses "##" and "#@#"; "#?#", "#$#" and friends are not plain CSS.
    size_t hash = line.find('#');
    if (hash != line.npos && hash + 1 < line.size()) {
      std::string_view tail = line.substr(hash);
      if (tail.starts_with("##")) {
        AddHiding(line.substr(0, hash), tail.substr(2), false);
        continue;
      }
      if (tail.starts_with("#@#")) {
        AddHiding(line.substr(0, hash), tail.substr(3), true);
        continue;
      }
      if (tail.starts_with("#?#") || tail.starts_with("#$#") || tail.starts_with("#@?#") || tail.starts_with("#@$#"))
        continue;
    }
    AddRule(line);
  }

  // Index each rule under its rarest token so a lookup touches few candidates.
  std::vector<uint32_t> tokens;
  for (size_t i = first; i < rules_.size(); i++) {
    tokens.clear();
    TokensOf(rules_[i].pattern, tokens);
    for (uint32_t t : tokens) frequency_[t]++;
  }
  for (size_t i = first; i < rules_.size(); i++)
    (rules_[i].exception ? allow_ : block_)[BestToken(rules_[i], frequency_)].push_back((uint32_t)i);
}

void FilterEngine::AddHiding(std::string_view domains, std::string_view selector, bool exception) {
  if (domains.empty() || selector.empty() || selector.starts_with("+js(")) return;
  // Braces could close the generated rule and start another one.
  if (selector.find_first_of("{}") != selector.npos) return;
  Hiding hiding{std::string(selector), {}};
  std::vector<std::string_view> include;
  for (auto d : Split(domains, ',')) {
    d = Trim(d);
    if (d.starts_with('~')) hiding.exclude.push_back(Lower(d.substr(1)));
    else if (!d.empty()) include.push_back(d);
  }
  for (auto d : include) (exception ? unhiding_ : hiding_)[Lower(d)].push_back(hiding);
}

void FilterEngine::AddRule(std::string_view line) {
  Rule rule;
  if (line.starts_with("@@")) {
    rule.exception = true;
    line.remove_prefix(2);
  }

  std::string_view options;
  bool is_regex = false;
  if (line.size() > 2 && line[0] == '/') {
    size_t close = line.rfind('/');
    if (close > 0 && (close + 1 == line.size() || line[close + 1] == '$')) {
      is_regex = close > 1 && line.find_first_of("\\[(+|{", 1) < close;
      if (is_regex) {
        if (close + 1 < line.size()) options = line.substr(close + 2);
        line = line.substr(1, close - 1);
      }
    }
  }
  if (!is_regex) {
    size_t dollar = line.rfind('$');
    if (dollar != line.npos && dollar + 1 < line.size() && (IsAlnum(line[dollar + 1]) || line[dollar + 1] == '~')) {
      options = line.substr(dollar + 1);
      line = line.substr(0, dollar);
    }
  }

  uint32_t include = 0, exclude = 0;
  if (!options.empty()) {
    for (auto option : Split(options, ',')) {
      option = Trim(option);
      bool negated = option.starts_with('~');
      if (negated) option.remove_prefix(1);
      size_t eq = option.find('=');
      std::string name = Lower(option.substr(0, eq));
      if (uint32_t type = TypeOption(name)) {
        (negated ? exclude : include) |= type;
      } else if (name == "third-party" || name == "3p") {
        rule.party = negated ? -1 : 1;
      } else if (name == "first-party" || name == "1p") {
        rule.party = negated ? 1 : -1;
      } else if (name == "match-case") {
        rule.match_case = true;
      } else if (name == "important") {
        rule.important = true;
      } else if (name == "all") {
        include |= kAnySubresource | kDocument | kPopup;
      } else if ((name == "domain" || name == "from") && eq != option.npos) {
        for (auto d : Split(option.substr(eq + 1), '|')) {
          if (d.starts_with('~')) rule.exclude.push_back(Lower(d.substr(1)));
          else if (!d.empty()) rule.include.push_back(Lower(d));
        }
      } else {
        return;  // csp, redirect, removeparam, generichide...: applying it as a plain block would be wrong
      }
    }
  }
  rule.types = include ? include : kAnySubresource;
  rule.types &= ~exclude;
  if (!rule.types) return;

  if (is_regex) {
    try {
      auto flags = std::regex::ECMAScript | std::regex::optimize;
      if (!rule.match_case) flags |= std::regex::icase;
      rule.regex = std::make_shared<std::regex>(line.begin(), line.end(), flags);
    } catch (const std::regex_error&) {
      return;
    }
    rules_.push_back(std::move(rule));
    return;
  }

  if (line.starts_with("||")) {
    rule.host_anchor = true;
    line.remove_prefix(2);
  } else if (line.starts_with('|')) {
    rule.start_anchor = true;
    line.remove_prefix(1);
  }
  if (line.ends_with('|')) {
    rule.end_anchor = true;
    line.remove_suffix(1);
  }
  while (!rule.host_anchor && !rule.start_anchor && line.starts_with('*')) line.remove_prefix(1);
  while (!rule.end_anchor && line.ends_with('*')) line.remove_suffix(1);
  // A pattern this short with no other limit would block most of the web.
  if (line.size() < 2 && rule.include.empty() && !rule.exception) return;
  rule.pattern = rule.match_case ? std::string(line) : Lower(line);
  rules_.push_back(std::move(rule));
}

uint32_t FilterEngine::BestToken(const Rule& rule, const std::unordered_map<uint32_t, uint32_t>& frequency) {
  if (rule.regex) return kNoToken;
  const std::string& p = rule.pattern;
  uint32_t best = kNoToken, best_count = UINT32_MAX;
  for (size_t i = 0; i < p.size();) {
    if (!TokenChar(p[i])) {
      i++;
      continue;
    }
    size_t start = i;
    while (i < p.size() && TokenChar(p[i])) i++;
    // The URL's token must equal this one, so both of its edges have to be fixed by the pattern.
    bool left = start > 0 ? p[start - 1] != '*' : rule.host_anchor || rule.start_anchor;
    bool right = i < p.size() ? p[i] != '*' : rule.end_anchor;
    if (!left || !right) continue;
    uint32_t token = HashToken(std::string_view(p).substr(start, i - start));
    uint32_t count = frequency.at(token);
    if (count < best_count) {
      best = token;
      best_count = count;
    }
  }
  return best;
}

bool FilterEngine::Matches(const Rule& rule, const Request& r) const {
  if (!(rule.types & r.type)) return false;
  if (rule.party && (rule.party > 0) != r.third_party) return false;
  if (!rule.include.empty() || !rule.exclude.empty()) {
    // The most specific entry wins: domain=example.com|~shop.example.com
    size_t in = 0, out = 0;
    for (auto& d : rule.include)
      if (HostMatches(r.source_host, d)) in = (std::max)(in, d.size());
    for (auto& d : rule.exclude)
      if (HostMatches(r.source_host, d)) out = (std::max)(out, d.size());
    if (out > in || (!rule.include.empty() && !in)) return false;
  }
  if (rule.regex) {
    if (r.url.size() > 2048) return false;  // std::regex recurses per character
    try {
      return std::regex_search(r.url.begin(), r.url.end(), *rule.regex);
    } catch (const std::regex_error&) {
      return false;
    }
  }

  std::string_view text = rule.match_case ? r.url : r.lower;
  const std::string& p = rule.pattern;
  if (rule.start_anchor) return MatchHere(p, text, 0, rule.end_anchor);
  if (rule.host_anchor) {
    for (size_t at = r.host_begin; at < r.host_end; at++) {
      if (at == r.host_begin || text[at - 1] == '.')
        if (MatchHere(p, text, at, rule.end_anchor)) return true;
    }
    return false;
  }
  if (p.empty()) return true;
  if (!rule.end_anchor && p.find_first_of("*^") == p.npos) return text.find(p) != text.npos;
  for (size_t at = 0; at < text.size(); at++) {
    if (p[0] != '^' && p[0] != '*') {
      at = text.find(p[0], at);
      if (at == text.npos) return false;
    }
    if (MatchHere(p, text, at, rule.end_anchor)) return true;
  }
  return false;
}

bool FilterEngine::AnyMatch(const Index& index, const std::vector<uint32_t>& tokens, const Request& r,
                            bool important) const {
  for (uint32_t token : tokens) {
    auto it = index.find(token);
    if (it == index.end()) continue;
    for (uint32_t i : it->second)
      if ((!important || rules_[i].important) && Matches(rules_[i], r)) return true;
  }
  return false;
}

bool FilterEngine::ShouldBlock(std::string_view url, std::string_view source_host, ResourceType type) const {
  size_t scheme = url.find("://");
  if (scheme == url.npos) return false;
  std::string lower = Lower(url);
  Request r{url, lower, source_host};
  r.host_begin = scheme + 3;
  r.host_end = lower.find_first_of("/?#", r.host_begin);
  if (r.host_end == lower.npos) r.host_end = lower.size();
  if (size_t at = lower.find('@', r.host_begin); at < r.host_end) r.host_begin = at + 1;
  std::string_view host = std::string_view(lower).substr(r.host_begin, r.host_end - r.host_begin);
  if (!host.starts_with('[')) host = host.substr(0, host.find(':'));
  r.type = type;
  r.third_party = suffixes_->RegistrableDomain(host) != suffixes_->RegistrableDomain(source_host);

  std::vector<uint32_t> tokens;
  tokens.reserve(32);
  TokensOf(lower, tokens);
  std::sort(tokens.begin(), tokens.end());
  tokens.erase(std::unique(tokens.begin(), tokens.end()), tokens.end());
  tokens.push_back(kNoToken);

  if (!AnyMatch(block_, tokens, r, false)) return false;
  return !AnyMatch(allow_, tokens, r, false) || AnyMatch(block_, tokens, r, true);
}

std::vector<std::string> FilterEngine::HiddenSelectors(std::string_view host) const {
  std::vector<std::string> out;
  StringSet excluded;
  auto each = [&](const auto& map, auto&& fn) {
    for (std::string_view d = host;;) {
      if (auto it = map.find(d); it != map.end()) {
        for (auto& h : it->second) {
          bool skip = false;
          for (auto& e : h.exclude) skip |= HostMatches(host, e);
          if (!skip) fn(h.selector);
        }
      }
      size_t dot = d.find('.');
      if (dot == d.npos) break;
      d.remove_prefix(dot + 1);
    }
  };
  each(unhiding_, [&](const std::string& s) { excluded.insert(s); });
  each(hiding_, [&](const std::string& s) {
    if (!excluded.contains(s)) out.push_back(s);
  });
  return out;
}

}  // namespace prospect

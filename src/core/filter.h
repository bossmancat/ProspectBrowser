#pragma once
#include <cstdint>
#include <memory>
#include <regex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "core/suffix.h"

namespace prospect {

enum ResourceType : uint32_t {
  kOther = 1 << 0,
  kScript = 1 << 1,
  kImage = 1 << 2,
  kStylesheet = 1 << 3,
  kXhr = 1 << 4,
  kSubdocument = 1 << 5,
  kFont = 1 << 6,
  kMedia = 1 << 7,
  kWebsocket = 1 << 8,
  kPing = 1 << 9,
  kObject = 1 << 10,
  kDocument = 1 << 11,  // top-level navigation; only rules that name it apply
  kPopup = 1 << 12,     // likewise
};

// Adblock Plus syntax: network rules plus site-specific element hiding ("example.com##.ad").
// Generic element hiding is not applied. Immutable after loading, so it can be built off-thread.
class FilterEngine {
 public:
  explicit FilterEngine(std::shared_ptr<const PublicSuffixes> suffixes);
  void AddList(std::string_view text);

  // `source_host` is the host of the document that made the request.
  bool ShouldBlock(std::string_view url, std::string_view source_host, ResourceType type) const;
  // Selectors to hide on `host`, ready for a style sheet.
  std::vector<std::string> HiddenSelectors(std::string_view host) const;
  size_t rule_count() const { return rules_.size(); }

 private:
  struct Rule {
    std::string pattern;  // lowercase unless match_case; '*' and '^' keep their meaning
    std::vector<std::string> include, exclude;
    std::shared_ptr<std::regex> regex;
    uint32_t types = 0;
    bool host_anchor = false, start_anchor = false, end_anchor = false;
    bool match_case = false, exception = false, important = false;
    int8_t party = 0;  // 1 third-party only, -1 first-party only
  };
  struct Request {
    std::string_view url, lower, source_host;
    size_t host_begin, host_end;
    ResourceType type;
    bool third_party;
  };
  using Index = std::unordered_map<uint32_t, std::vector<uint32_t>>;

  void AddRule(std::string_view line);
  void AddHiding(std::string_view domains, std::string_view selector, bool exception);
  bool Matches(const Rule& rule, const Request& request) const;
  bool AnyMatch(const Index& index, const std::vector<uint32_t>& tokens, const Request& r, bool important) const;
  static uint32_t BestToken(const Rule& rule, const std::unordered_map<uint32_t, uint32_t>& frequency);

  std::shared_ptr<const PublicSuffixes> suffixes_;
  std::vector<Rule> rules_;
  Index block_, allow_;
  std::unordered_map<uint32_t, uint32_t> frequency_;
  struct Hiding {
    std::string selector;
    std::vector<std::string> exclude;
  };
  std::unordered_map<std::string, std::vector<Hiding>, StringHash, std::equal_to<>> hiding_, unhiding_;
};

}  // namespace prospect

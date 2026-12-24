#pragma once
#include <filesystem>
#include <functional>

#include "app/common.h"
#include "core/vault.h"

namespace prospect {

class BrowserWindow;
class UiView;

// The password vault as the rest of the browser sees it: unlocking and locking, the manager's
// requests, and everything that takes a secret out of the vault.
class Passwords {
 public:
  void Start(const std::filesystem::path& data, HWND messages);
  json State();
  bool unlocked() const { return vault_ && vault_->unlocked(); }
  void Lock();
  void Handle(BrowserWindow* window, UiView& from, int id, const std::string& method, const json& params);

 private:
  struct Reply {
    std::function<void(json)> value;
    std::function<void(const SecureBytes&)> secret;
    std::function<void(const std::string&)> fail;
  };
  // Calls `then` once the vault is open, asking for the master password if necessary.
  void WhenUnlocked(HWND owner, std::function<void(bool)> then);
  bool AskUnlock(HWND owner);
  bool AskCreate(HWND owner);
  // The master password again, for things worth a second look. Gives the derived key.
  std::optional<SecretKey> AskMaster(HWND owner, const std::wstring& title, const std::wstring& text,
                                     const std::wstring& warning, const std::wstring& accept);
  bool ChangeMaster(HWND owner);
  void Failed();
  int WaitMs() const;

  json List();
  json Describe(const Login& login);
  std::string Save(const json& params, SecureBytes password, SecureBytes notes, bool has_password, bool has_notes);
  void Shown(BrowserWindow* window);
  void Copy(HWND owner, const SecureBytes& secret, bool sensitive);
  void ClearClipboard(DWORD sequence);
  void Changed();
  void Tick();

  std::unique_ptr<Vault> vault_;
  int64_t last_activity_ = 0;
  int failures_ = 0;
  int64_t not_before_ = 0;
  uint64_t shown_ = 0;       // counts reveals, so that an old timer does not end a new one
  DWORD clipboard_ = 0;      // clipboard sequence number after our copy
};

}  // namespace prospect

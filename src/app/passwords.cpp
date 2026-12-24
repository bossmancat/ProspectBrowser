#include "app/app.h"  // brings in passwords.h

#include <wtsapi32.h>

#include <algorithm>

#include "app/password_dialog.h"
#include "app/resources.h"
#include "core/passwords.h"

namespace prospect {

static App& app() { return App::Get(); }

static constexpr UINT kRevealMs = 30000, kClipboardMs = 30000;
static constexpr int kDeriveMs = 1000;
static constexpr size_t kMinMaster = 12;  // characters

void Passwords::Start(const std::filesystem::path& data, HWND messages) {
  vault_ = std::make_unique<Vault>(data / L"vault.db");
  WTSRegisterSessionNotification(messages, NOTIFY_FOR_THIS_SESSION);
  RegisterSuspendResumeNotification(messages, DEVICE_NOTIFY_WINDOW_HANDLE);
  Tick();
}

json Passwords::State() {
  return {{"type", "vault"}, {"exists", vault_->exists()}, {"unlocked", unlocked()}, {"damaged", vault_->damaged()}};
}
void Passwords::Changed() { app().Broadcast(State()); }

// ---- Locking

void Passwords::Lock() {
  PasswordDialog::CancelOpen();
  if (clipboard_) ClearClipboard(clipboard_);
  if (!unlocked()) return;
  vault_->Lock();
  shown_++;
  for (auto& w : app().windows()) w->HideFromCapture(false);
  Changed();
}

// Idle means no input to Prospect: typing in another program does not keep the vault open.
void Passwords::Tick() {
  if (unlocked()) {
    DWORD process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    LASTINPUTINFO input{sizeof input};
    if (process == GetCurrentProcessId() && GetLastInputInfo(&input))
      last_activity_ = (std::max)(last_activity_, NowMs() - (int64_t)(GetTickCount() - input.dwTime));
    if (NowMs() - last_activity_ >= app().settings().vault_lock_minutes * 60000ll) Lock();
  }
  app().After(2000, [this] { Tick(); });
}

// ---- Dialogs

// Slows down someone guessing at this keyboard. It does nothing against a copied file, where only
// the key derivation and the password itself count.
void Passwords::Failed() {
  failures_++;
  if (failures_ >= 3) not_before_ = NowMs() + (std::min)(60, 1 << (std::min)(failures_ - 2, 6)) * 1000ll;
}
int Passwords::WaitMs() const { return (int)(std::max<int64_t>)(0, not_before_ - NowMs()); }

static size_t Characters(const SecureBytes& s) {
  return (size_t)std::count_if(s.view().begin(), s.view().end(), [](char c) { return ((unsigned char)c & 0xC0) != 0x80; });
}
static std::wstring CheckNew(const SecureBytes& password, const SecureBytes& again) {
  if (Characters(password) < kMinMaster) return L"Use at least 12 characters. Four or five unrelated words work well.";
  if (IsWeakPassword(password.view())) return L"This password is easy to guess. Try four or five unrelated words.";
  if (!password.Equals(again)) return L"The two passwords are not the same.";
  return L"";
}

bool Passwords::AskCreate(HWND owner) {
  KdfParams params;
  std::optional<SecretKey> key;
  PasswordDialog d;
  d.title = L"Create your password vault";
  d.text = L"Choose a master password. It encrypts every login you save, and only you know it.";
  d.warning =
      L"There is no way to recover it. If you forget the master password, everything in the vault is lost. Write it down and "
      L"keep it somewhere safe.";
  d.fields = {L"Master password", L"Master password again"};
  d.accept = L"Create vault";
  d.busy = L"Measuring this computer and creating the vault";
  d.check = [](auto& p) { return CheckNew(p[0], p[1]); };
  d.work = [&](auto& p) {
    params = KdfParams::Calibrate(kDeriveMs);
    key = DeriveKey(p[0], params);
  };
  d.finish = [&] { vault_->Create(params, *key); };
  return d.Run(owner) == PasswordDialog::Result::Done;
}

bool Passwords::AskUnlock(HWND owner) {
  KdfParams params = vault_->Params();  // refuses unsafe headers before anything is typed
  std::optional<SecretKey> key;
  PasswordDialog d;
  d.title = L"Unlock passwords";
  d.fields = {L"Master password"};
  d.accept = L"Unlock";
  d.busy = L"Unlocking";
  d.check = [](auto& p) { return p[0].empty() ? std::wstring(L"Enter the master password.") : std::wstring(); };
  d.work = [&](auto& p) { key = DeriveKey(p[0], params); };
  d.finish = [&] {
    try {
      vault_->Unlock(*key);
      failures_ = 0;
    } catch (const VaultError& e) {
      if (e.problem == VaultProblem::WrongPassword) Failed();
      throw;
    }
  };
  d.wait_ms = [this] { return WaitMs(); };
  return d.Run(owner) == PasswordDialog::Result::Done;
}

void Passwords::WhenUnlocked(HWND owner, std::function<void(bool)> then) {
  if (unlocked()) return then(true);
  // Posted, because the dialog runs a message loop of its own.
  app().Post([this, owner, then] {
    if (!IsWindow(owner)) return then(false);
    bool ok = unlocked();
    try {
      if (!ok) ok = vault_->exists() ? AskUnlock(owner) : AskCreate(owner);
    } catch (const VaultError& e) {
      MessageBoxW(owner, Widen(e.what()).c_str(), L"Prospect", MB_ICONERROR);
    }
    if (ok) {
      last_activity_ = NowMs();
      Changed();
    }
    then(ok);
  });
}

std::optional<SecretKey> Passwords::AskMaster(HWND owner, const std::wstring& title, const std::wstring& text,
                                              const std::wstring& warning, const std::wstring& accept) {
  KdfParams params = vault_->Params();
  std::optional<SecretKey> key;
  PasswordDialog d;
  d.title = title;
  d.text = text;
  d.warning = warning;
  d.fields = {L"Master password"};
  d.accept = accept;
  d.busy = L"Checking";
  d.check = [](auto& p) { return p[0].empty() ? std::wstring(L"Enter the master password.") : std::wstring(); };
  d.work = [&](auto& p) { key = DeriveKey(p[0], params); };
  d.finish = [&] {
    try {
      vault_->Verify(*key);
      failures_ = 0;
    } catch (const VaultError& e) {
      if (e.problem == VaultProblem::WrongPassword) Failed();
      throw;
    }
  };
  d.wait_ms = [this] { return WaitMs(); };
  if (d.Run(owner) != PasswordDialog::Result::Done) return std::nullopt;
  return key;
}

bool Passwords::ChangeMaster(HWND owner) {
  KdfParams old_params = vault_->Params(), params;
  std::optional<SecretKey> old_key, key;
  PasswordDialog d;
  d.title = L"Change the master password";
  d.text = L"Copies of the vault made before the change can still be opened with the old password.";
  d.warning = L"There is no way to recover a forgotten master password.";
  d.fields = {L"Current master password", L"New master password", L"New master password again"};
  d.accept = L"Change";
  d.busy = L"Changing the master password";
  d.check = [](auto& p) { return p[0].empty() ? std::wstring(L"Enter the current master password.") : CheckNew(p[1], p[2]); };
  d.work = [&](auto& p) {
    old_key = DeriveKey(p[0], old_params);
    params = KdfParams::Calibrate(kDeriveMs);
    key = DeriveKey(p[1], params);
  };
  d.finish = [&] {
    try {
      vault_->ChangePassword(*old_key, params, *key);
      failures_ = 0;
    } catch (const VaultError& e) {
      if (e.problem == VaultProblem::WrongPassword) Failed();
      throw;
    }
  };
  d.wait_ms = [this] { return WaitMs(); };
  return d.Run(owner) == PasswordDialog::Result::Done;
}

// ---- Requests from the manager page

json Passwords::Describe(const Login& l) {
  return {{"id", l.id},           {"title", l.title},       {"url", l.url},   {"origin", l.origin},
          {"username", l.username}, {"siblings", l.siblings}, {"weak", l.weak}, {"reused", l.reused},
          {"notes", l.has_notes},  {"created", l.created},   {"modified", l.modified}, {"used", l.used}};
}

json Passwords::List() {
  std::vector<const Login*> sorted;
  for (auto& l : vault_->logins()) sorted.push_back(&l);
  std::sort(sorted.begin(), sorted.end(), [](const Login* a, const Login* b) {
    int order = _wcsicmp(Widen(a->title).c_str(), Widen(b->title).c_str());
    return order ? order < 0 : a->username < b->username;
  });
  json out = json::array();
  for (auto* l : sorted) out.push_back(Describe(*l));
  return out;
}

std::string Passwords::Save(const json& p, SecureBytes password, SecureBytes notes, bool has_password, bool has_notes) {
  LoginChange change;
  change.id = p.value("id", "");
  change.fields.url = Trim(p.at("url").get_ref<const std::string&>());
  change.fields.title = Trim(p.at("title").get_ref<const std::string&>());
  change.fields.username = p.at("username");
  change.fields.siblings = p.at("siblings");
  std::string origin = LoginOrigin(change.fields.url, app().suffixes());
  if (origin.empty()) throw std::invalid_argument("Enter the address of the site, such as https://example.com.");
  if (HostOf(change.fields.url) != HostOf(origin)) change.fields.url = origin;
  if (change.fields.title.empty()) change.fields.title = HostOf(origin);
  if (change.id.empty() && password.empty()) throw std::invalid_argument("Enter a password.");
  if (has_password) {
    if (password.empty()) throw std::invalid_argument("Enter a password.");
    change.password = std::move(password);
  }
  if (has_notes) change.notes = std::move(notes);
  std::vector<LoginChange> changes;
  changes.push_back(std::move(change));
  return vault_->Apply(std::move(changes)).at(0);
}

// While a password is on screen, screenshots and recordings show the window as black or not at all.
void Passwords::Shown(BrowserWindow* window) {
  window->HideFromCapture(true);
  uint64_t mine = ++shown_;
  HWND hwnd = window->hwnd();
  app().After(kRevealMs + 1000, [this, mine, hwnd] {
    if (mine != shown_) return;
    for (auto& w : app().windows())
      if (w->hwnd() == hwnd) w->HideFromCapture(false);
  });
}

void Passwords::Handle(BrowserWindow* window, UiView& from, int id, const std::string& method, const json& p) {
  std::weak_ptr<UiView> view = from.weak_from_this();
  Reply reply;
  reply.value = [view, id](json result) {
    if (auto v = view.lock()) v->Post({{"type", "response"}, {"id", id}, {"result", std::move(result)}});
  };
  reply.secret = [view, id](const SecureBytes& secret) {
    if (auto v = view.lock()) v->PostSecret({{"type", "response"}, {"id", id}, {"result", {{"secretHex", ""}}}}, secret);
  };
  reply.fail = [view, id](const std::string& why) {
    if (auto v = view.lock()) v->Post({{"type", "response"}, {"id", id}, {"error", why}});
  };
  SecureBytes password = from.TakePassword(), notes = from.TakeNotes();
  HWND hwnd = window->hwnd();
  last_activity_ = (std::max)(last_activity_, NowMs());

  // Dialogs open outside the web view's event handler.
  auto ask = [this, hwnd, reply](std::function<bool()> f) {
    app().Post([this, hwnd, reply, f] {
      bool ok = false;
      try {
        ok = IsWindow(hwnd) && f();
      } catch (const std::exception& e) {
        return reply.fail(e.what());
      }
      Changed();
      reply.value(ok);
    });
  };

  // Exceptions here carry fixed texts only, so they can be shown.
  try {
    if (method == "vaultState") return reply.value(State());
    if (method == "vaultUnlock") return WhenUnlocked(hwnd, [reply](bool ok) { reply.value(ok); });
    if (method == "vaultLock") {
      Lock();
      return reply.value(true);
    }
    if (method == "vaultHide") {
      shown_++;
      window->HideFromCapture(false);
      return reply.value(true);
    }
    if (method == "vaultShown") {
      Shown(window);
      return reply.value(true);
    }
    if (method == "vaultGenerate") {
      SecureBytes made;
      if (p.at("words").get<int>() > 0) {
        made = GeneratePassphrase(p.at("words"), EmbeddedFile("eff_large_wordlist.txt"));
      } else {
        GeneratorOptions o;
        o.length = p.at("length");
        o.lower = p.at("lower");
        o.upper = p.at("upper");
        o.digits = p.at("digits");
        o.symbols = p.at("symbols");
        made = GeneratePassword(o);
      }
      Shown(window);
      return reply.secret(made);
    }
    if (method == "vaultCopyText") {  // a generated password that is not stored yet
      Copy(hwnd, password, true);
      return reply.value(true);
    }

    if (!unlocked()) throw VaultError(VaultProblem::Locked, "The vault is locked.");
    if (method == "vaultList") return reply.value(List());
    if (method == "vaultSave") {
      std::string saved = Save(p, std::move(password), std::move(notes), p.at("hasPassword"), p.at("hasNotes"));
      Changed();
      return reply.value(saved);
    }
    if (method == "vaultDelete") {
      vault_->Remove(p.at("id"));
      Changed();
      return reply.value(true);
    }
    if (method == "vaultReveal") {
      SecureBytes secret = p.at("notes") ? vault_->Notes(p.at("id")) : vault_->Password(p.at("id"));
      Shown(window);  // before it is sent
      return reply.secret(secret);
    }
    if (method == "vaultCopy") {
      const Login* login = vault_->Find(p.at("id"));
      if (!login) throw std::invalid_argument("There is no such entry.");
      if (p.at("username")) Copy(hwnd, SecureBytes::Copy(login->username), false);
      else Copy(hwnd, vault_->Password(login->id), true);
      return reply.value(true);
    }
    if (method == "vaultChangeMaster") return ask([this, hwnd] { return ChangeMaster(hwnd); });
    if (method == "vaultRotate")
      return ask([this, hwnd] {
        auto key = AskMaster(hwnd, L"Replace the vault key",
                             L"Every login is encrypted again with a new key. Do this if someone may have had access to this "
                             L"computer while the vault was open. Windows Hello has to be turned on again afterwards.",
                             L"", L"Replace key");
        if (key) vault_->Rotate(*key);
        return key.has_value();
      });
    throw std::invalid_argument("Unknown request.");
  } catch (const json::exception&) {
    reply.fail("The request was malformed.");
  } catch (const std::exception& e) {
    reply.fail(e.what());
  }
}

// ---- Clipboard

// The three formats Windows defines to keep a value out of the clipboard history (Win+V), out of
// the cloud clipboard, and away from programs that watch the clipboard and honour them.
void Passwords::Copy(HWND owner, const SecureBytes& secret, bool sensitive) {
  int length = MultiByteToWideChar(CP_UTF8, 0, reinterpret_cast<const char*>(secret.data()), (int)secret.size(), nullptr, 0);
  HGLOBAL text = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, ((size_t)length + 1) * sizeof(wchar_t));
  if (!text) throw std::bad_alloc();
  MultiByteToWideChar(CP_UTF8, 0, reinterpret_cast<const char*>(secret.data()), (int)secret.size(),
                      static_cast<wchar_t*>(GlobalLock(text)), length);
  GlobalUnlock(text);
  if (!OpenClipboard(owner)) {
    SecureZeroMemory(GlobalLock(text), GlobalSize(text));
    GlobalUnlock(text);
    GlobalFree(text);
    throw std::runtime_error("Another program is using the clipboard. Try again.");
  }
  EmptyClipboard();
  if (sensitive) {
    for (const wchar_t* name :
         {L"ExcludeClipboardContentFromMonitorProcessing", L"CanIncludeInClipboardHistory", L"CanUploadToCloudClipboard"}) {
      HGLOBAL no = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DWORD));
      if (no && !SetClipboardData(RegisterClipboardFormatW(name), no)) GlobalFree(no);
    }
  }
  SetClipboardData(CF_UNICODETEXT, text);  // Windows owns it now
  CloseClipboard();
  clipboard_ = 0;
  if (!sensitive) return;
  DWORD sequence = clipboard_ = GetClipboardSequenceNumber();
  app().After(kClipboardMs, [this, sequence] { ClearClipboard(sequence); });
}

void Passwords::ClearClipboard(DWORD sequence) {
  if (sequence != clipboard_) return;  // a later copy of ours has its own timer
  clipboard_ = 0;
  // Another number means that something else has been copied since; that is not ours to clear.
  if (GetClipboardSequenceNumber() != sequence || !OpenClipboard(app().message_window())) return;
  if (HANDLE text = GetClipboardData(CF_UNICODETEXT)) {
    if (void* p = GlobalLock(text)) {
      SecureZeroMemory(p, GlobalSize(text));
      GlobalUnlock(text);
    }
  }
  EmptyClipboard();
  CloseClipboard();
}

}  // namespace prospect

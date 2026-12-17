// Batch Rename (批次改檔名): a Windows app whose whole interface is src/ui.html, shown in WebView2.
// This file does what the page can't: the window, picking and reading files (dialogs, drops, the
// command line), and renaming them. The page works out the new names; logic that can be tested
// without Windows goes in core.h.
#define NOMINMAX
#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl.h>

#include <algorithm>
#include <cstring>
#include <cwctype>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "WebView2.h"
#include "core.h"
#include "version.h"

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {

constexpr wchar_t kClass[] = L"Weili920.BatchRename";
constexpr wchar_t kMutex[] = L"Local\\Weili920.BatchRename";
constexpr wchar_t kDataName[] = L"BatchRename";  // %LOCALAPPDATA%\BatchRename
constexpr COLORREF kBg = RGB(14, 16, 20);       // the page's background (--bg): no white flash
constexpr int kUiResource = 2;                  // res/app.rc
// Client sizes in CSS pixels: on first opening, and the smallest the page lays out well in.
constexpr int kStartW = 1100, kStartH = 700, kMinW = 720, kMinH = 480;
constexpr size_t kMaxFiles = 20000;           // in one add
constexpr size_t kMaxState = 64 << 10;        // state.json, as the page writes it
constexpr DWORD kExifBytes = 256 << 10;       // read from a photo to find its date
constexpr ULONG_PTR kCopyPaths = 0x42524E31;  // WM_COPYDATA from a second start: paths, one a line

constexpr UINT WM_APP_RUN = WM_APP + 1;   // lParam: a std::function<void()>* to run on the UI thread
constexpr UINT WM_APP_SHOW = WM_APP + 2;  // another copy was started: show this one instead

// What this file says itself, in each UI language (src/ui.html's WORDS has the page's).
struct Words {
  const char* lang;  // as the page names it
  const wchar_t *appName, *needRuntime, *noWebView, *addFiles, *addFolders, *allFiles;
};
constexpr Words kEnglish{
    "en",
    L"Batch Rename",
    L"Batch Rename needs the Microsoft Edge WebView2 Runtime (built into Windows 11). Install it, then open Batch Rename again.",
    L"WebView2 couldn't start.",
    L"Add files",
    L"Add folders",
    L"All files"};
constexpr Words kChinese{"zh-TW",
                         L"批次改檔名",
                         L"這個程式需要 Microsoft Edge WebView2 Runtime（Windows 11 已內建）。請先安裝，再重新開啟。",
                         L"WebView2 無法啟動。",
                         L"加入檔案",
                         L"加入資料夾",
                         L"所有檔案"};

HWND g_hwnd = nullptr;
std::wstring g_dir;  // DataDir(), or --data
core::Settings g_cfg;
const Words* g_words = &kEnglish;
ComPtr<ICoreWebView2Controller> g_ctl;
ComPtr<ICoreWebView2> g_view;
bool g_pageReady = false;
bool g_test = false;                 // --data: runs alongside a normal copy
std::vector<std::wstring> g_waiting;  // paths given before the page was ready

void Fatal(const wchar_t* msg) { MessageBoxW(g_hwnd, msg, g_words->appName, MB_ICONERROR); }

int Scale(int css, UINT dpi) { return MulDiv(css, dpi, 96); }

std::wstring Wide(std::string_view s) {
  const int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
  std::wstring w(len, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), len);
  return w;
}

std::string Utf8(std::wstring_view w) {
  const int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
  std::string s(len, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), len, nullptr, nullptr);
  return s;
}

// Runs `f` on the UI thread after the current message (a WebView2 event) returns: dialogs and
// ShellExecute inside a WebView2 callback can hang.
void Defer(std::function<void()> f) {
  auto* p = new std::function<void()>(std::move(f));
  if (!PostMessageW(g_hwnd, WM_APP_RUN, 0, reinterpret_cast<LPARAM>(p))) delete p;
}

// The UI language Windows asks for: the top of the user's preferred languages (not the display
// language). Traditional Chinese for zh-Hant, zh-TW, zh-HK and zh-MO; English for anything else.
const Words& WindowsWords() {
  constexpr wchar_t kKey[] = L"Control Panel\\International\\User Profile";
  std::wstring top;
  DWORD size = 0;
  if (RegGetValueW(HKEY_CURRENT_USER, kKey, L"Languages", RRF_RT_REG_MULTI_SZ, nullptr, nullptr, &size) == ERROR_SUCCESS &&
      size) {
    std::wstring list(size / sizeof(wchar_t) + 1, L'\0');
    if (RegGetValueW(HKEY_CURRENT_USER, kKey, L"Languages", RRF_RT_REG_MULTI_SZ, nullptr, list.data(), &size) ==
        ERROR_SUCCESS)
      top = list.c_str();  // the first of the list
  }
  if (top.empty()) {
    wchar_t name[LOCALE_NAME_MAX_LENGTH];
    if (LCIDToLocaleName(MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT), name, LOCALE_NAME_MAX_LENGTH, 0)) top = name;
  }
  const auto has = [&](const wchar_t* part) { return top.find(part) != std::wstring::npos; };
  const bool zh = top.rfind(L"zh", 0) == 0 && (top.size() == 2 || top[2] == L'-');
  return zh && !has(L"Hans") && (has(L"Hant") || has(L"-TW") || has(L"-HK") || has(L"-MO")) ? kChinese : kEnglish;
}

const Words& WordsFor(const std::string& setting) {
  if (setting == kEnglish.lang) return kEnglish;
  if (setting == kChinese.lang) return kChinese;
  return WindowsWords();
}

// ---------- files ----------
std::wstring DataDir() {
  PWSTR base = nullptr;
  std::wstring dir;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base))) dir = std::wstring(base) + L"\\" + kDataName;
  CoTaskMemFree(base);
  return dir;
}

std::string ReadAll(const std::wstring& path, DWORD limit = 1 << 24) {
  HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return {};
  std::string s;
  LARGE_INTEGER size;
  if (GetFileSizeEx(f, &size)) {
    s.resize((size_t)std::min<LONGLONG>(size.QuadPart, limit));
    DWORD got = 0;
    if (!ReadFile(f, s.data(), (DWORD)s.size(), &got, nullptr)) got = 0;
    s.resize(got);
  }
  CloseHandle(f);
  return s;
}

// Writes through a temporary file, so the old file stays whole if this fails halfway.
// COPY_ALLOWED: started from inside an MSIX app (such as the Claude app), %LOCALAPPDATA% is
// redirected and a plain move fails with ERROR_NOT_SAME_DEVICE.
bool SaveData(const wchar_t* name, const void* data, size_t n) {
  if (g_dir.empty()) return false;
  CreateDirectoryW(g_dir.c_str(), nullptr);
  const std::wstring path = g_dir + L"\\" + name, tmp = path + L".tmp";
  HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return false;
  DWORD put = 0;
  const bool ok = WriteFile(f, data, (DWORD)n, &put, nullptr) && put == n;
  CloseHandle(f);
  if (ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) return true;
  DeleteFileW(tmp.c_str());
  return false;
}

void SaveCfg() {
  const std::string s = core::SaveSettings(g_cfg);
  SaveData(L"settings.txt", s.data(), s.size());
}

void SavePlacement() {
  WINDOWPLACEMENT wp{sizeof wp};
  if (GetWindowPlacement(g_hwnd, &wp)) SaveData(L"window.bin", &wp, sizeof wp);
}

std::vector<core::Move> LoadUndo() { return g_dir.empty() ? std::vector<core::Move>() : core::LoadUndo(ReadAll(g_dir + L"\\undo.txt")); }

// ---------- the page ----------
void PostJson(const std::string& json) {
  if (g_view && g_pageReady) g_view->PostWebMessageAsJson(Wide(json).c_str());
}

void SendBoot() {
  const std::string state = g_dir.empty() ? std::string() : ReadAll(g_dir + L"\\state.json");
  PostJson("{\"t\":\"boot\",\"lang\":" + core::Str(g_cfg.lang) + ",\"ui\":" + core::Str(g_words->lang) +
           ",\"version\":\"" APP_VERSION "\",\"subfolders\":" + (g_cfg.subfolders ? "true" : "false") +
           ",\"test\":" + (g_test ? "true" : "false") + ",\"undo\":" + std::to_string(LoadUndo().size()) +
           ",\"state\":" + core::Str(state.size() <= kMaxState ? state : std::string()) + "}");
}

// ---------- reading files ----------
std::string Pad2(int v) { return std::string(1, (char)('0' + v / 10 % 10)) + (char)('0' + v % 10); }

// A file time as the local "YYYY-MM-DD HH:MM:SS" (with the daylight saving of that day).
std::string Stamp(const FILETIME& ft) {
  SYSTEMTIME utc, t;
  if (!FileTimeToSystemTime(&ft, &utc) || !SystemTimeToTzSpecificLocalTime(nullptr, &utc, &t)) return "";
  return std::to_string(t.wYear) + "-" + Pad2(t.wMonth) + "-" + Pad2(t.wDay) + " " + Pad2(t.wHour) + ":" + Pad2(t.wMinute) + ":" +
         Pad2(t.wSecond);
}

bool IsPhoto(const std::wstring& name) {
  const size_t dot = name.rfind(L'.');
  if (dot == std::wstring::npos) return false;
  std::wstring ext = name.substr(dot + 1);
  for (wchar_t& c : ext) c = (wchar_t)towlower(c);
  return ext == L"jpg" || ext == L"jpeg" || ext == L"jpe" || ext == L"jfif" || ext == L"tif" || ext == L"tiff";
}

// The files at `path`: itself, or what a folder holds (its subfolders' too, if set).
void Collect(const std::wstring& path, bool deep, int depth, std::vector<std::wstring>& out) {
  if (out.size() >= kMaxFiles) return;
  const DWORD attr = GetFileAttributesW(path.c_str());
  if (attr == INVALID_FILE_ATTRIBUTES) return;
  if (!(attr & FILE_ATTRIBUTE_DIRECTORY)) {
    out.push_back(path);
    return;
  }
  if (depth > 0 && (!deep || (attr & FILE_ATTRIBUTE_REPARSE_POINT) || depth > 32)) return;
  const std::wstring base = path.back() == L'\\' ? path : path + L"\\";
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileExW((base + L"*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
  if (h == INVALID_HANDLE_VALUE) return;
  std::vector<std::wstring> files, dirs;
  do {
    if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
    (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? dirs : files).push_back(base + fd.cFileName);
  } while (FindNextFileW(h, &fd));
  FindClose(h);
  for (const std::wstring& f : files) {
    if (out.size() >= kMaxFiles) return;
    out.push_back(f);
  }
  for (const std::wstring& d : dirs) Collect(d, deep, depth + 1, out);
}

core::FileInfo Info(const std::wstring& path) {
  core::FileInfo f;
  std::wstring folder, name;
  core::SplitPath(path, folder, name);
  f.path = Utf8(path);
  f.folder = Utf8(folder);
  f.name = Utf8(name);
  WIN32_FILE_ATTRIBUTE_DATA a;
  if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a)) {
    f.size = (uint64_t)a.nFileSizeHigh << 32 | a.nFileSizeLow;
    f.modified = Stamp(a.ftLastWriteTime);
  }
  if (IsPhoto(name)) {
    const std::string head = ReadAll(path, kExifBytes);
    f.taken = core::ExifDate(reinterpret_cast<const uint8_t*>(head.data()), head.size());
  }
  return f;
}

// {"C:\\a":["x.txt",...],...}: every name in these folders, for the page to see clashes.
std::string SiblingsJson(const std::set<std::wstring>& folders) {
  std::string o = "{";
  for (const std::wstring& folder : folders) {
    if (o.size() > 1) o += ',';
    o += core::Str(Utf8(folder)) + ":[";
    const std::wstring base = folder.back() == L'\\' ? folder : folder + L"\\";
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileExW((base + L"*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    bool first = true;
    if (h != INVALID_HANDLE_VALUE) {
      do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        if (!first) o += ',';
        first = false;
        o += core::Str(Utf8(fd.cFileName));
      } while (FindNextFileW(h, &fd));
      FindClose(h);
    }
    o += ']';
  }
  return o + "}";
}

std::wstring FolderOf(const std::wstring& path) {
  std::wstring folder, name;
  core::SplitPath(path, folder, name);
  return folder;
}

// Adds the files at `paths` to the page's list.
void AddPaths(const std::vector<std::wstring>& paths) {
  if (!g_pageReady) {
    g_waiting.insert(g_waiting.end(), paths.begin(), paths.end());
    return;
  }
  std::vector<std::wstring> files;
  for (const std::wstring& p : paths) Collect(p, g_cfg.subfolders, 0, files);
  std::string o = "{\"t\":\"added\",\"capped\":" + std::string(files.size() >= kMaxFiles ? "true" : "false") + ",\"files\":[";
  std::set<std::wstring> folders;
  for (size_t i = 0; i < files.size(); i++) {
    if (i) o += ',';
    o += core::FileJson(Info(files[i]));
    folders.insert(FolderOf(files[i]));
  }
  PostJson(o + "],\"siblings\":" + SiblingsJson(folders) + "}");
}

// ---------- the dialogs ----------
// Paths chosen in the Open dialog: files, or (`folders`) folders. Empty if cancelled.
std::vector<std::wstring> Pick(bool folders) {
  std::vector<std::wstring> out;
  ComPtr<IFileOpenDialog> d;
  if (FAILED(CoCreateInstance(__uuidof(FileOpenDialog), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return out;
  DWORD opts = 0;
  d->GetOptions(&opts);
  d->SetOptions(opts | FOS_ALLOWMULTISELECT | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | (folders ? FOS_PICKFOLDERS : 0));
  d->SetTitle(folders ? g_words->addFolders : g_words->addFiles);
  if (!folders) {
    const COMDLG_FILTERSPEC spec{g_words->allFiles, L"*.*"};
    d->SetFileTypes(1, &spec);
  }
  if (FAILED(d->Show(g_hwnd))) return out;
  ComPtr<IShellItemArray> items;
  if (FAILED(d->GetResults(&items))) return out;
  DWORD n = 0;
  items->GetCount(&n);
  for (DWORD i = 0; i < n; i++) {
    ComPtr<IShellItem> item;
    PWSTR path = nullptr;
    if (SUCCEEDED(items->GetItemAt(i, &item)) && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
      out.push_back(path);
      CoTaskMemFree(path);
    }
  }
  return out;
}

// ---------- renaming ----------
std::string ErrorKey(DWORD e) {
  switch (e) {
    case ERROR_ALREADY_EXISTS:
    case ERROR_FILE_EXISTS: return "exists";
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND: return "missing";
    case ERROR_ACCESS_DENIED: return "denied";
    case ERROR_SHARING_VIOLATION:
    case ERROR_LOCK_VIOLATION: return "inUse";
    case ERROR_INVALID_NAME:
    case ERROR_FILENAME_EXCED_RANGE: return "invalid";
    default: return "error " + std::to_string(e);
  }
}

bool SamePath(const std::wstring& a, const std::wstring& b) {
  return CompareStringOrdinal(a.c_str(), (int)a.size(), b.c_str(), (int)b.size(), TRUE) == CSTR_EQUAL;
}

// Moves each file to its new path, in two steps (first to a temporary name, then to the new one),
// so names can be swapped or change only in case, and nothing is ever overwritten. A file whose
// second step fails goes back to its old name.
std::vector<core::Result> MoveAll(const std::vector<std::pair<std::wstring, std::wstring>>& moves) {
  std::vector<core::Result> rs(moves.size());
  std::vector<std::wstring> tmp(moves.size());
  const std::wstring stamp = std::to_wstring(GetTickCount64());
  for (size_t i = 0; i < moves.size(); i++) {
    const auto& [from, to] = moves[i];
    rs[i].from = Utf8(from);
    rs[i].to = Utf8(to);
    if (from == to) {
      rs[i].error = "same";
      continue;
    }
    for (size_t j = 0; j < i && rs[i].error.empty(); j++)
      if (SamePath(moves[j].second, to)) rs[i].error = "dup";
    if (!rs[i].error.empty()) continue;
    std::wstring folder, name;
    core::SplitPath(to, folder, name);
    if (*core::NameProblem(name)) {
      rs[i].error = "invalid";
      continue;
    }
    // A new name that some other file already has (one not being renamed here) would fail in the
    // second step anyway: say so before touching anything.
    bool freed = false;
    for (const auto& m : moves)
      if (SamePath(m.first, to)) freed = true;
    if (!freed && GetFileAttributesW(to.c_str()) != INVALID_FILE_ATTRIBUTES && !SamePath(from, to)) {
      rs[i].error = "exists";
      continue;
    }
    for (int k = 0; k < 20; k++) {
      tmp[i] = core::JoinPath(FolderOf(from), L"~rename-" + stamp + L"-" + std::to_wstring(i) + (k ? L"-" + std::to_wstring(k) : L"") + L".tmp");
      if (MoveFileExW(from.c_str(), tmp[i].c_str(), 0)) break;
      const DWORD e = GetLastError();
      tmp[i].clear();
      if (e != ERROR_ALREADY_EXISTS && e != ERROR_FILE_EXISTS) {
        rs[i].error = ErrorKey(e);
        break;
      }
    }
    if (tmp[i].empty() && rs[i].error.empty()) rs[i].error = "exists";
  }
  for (size_t i = 0; i < moves.size(); i++) {
    if (tmp[i].empty()) continue;
    if (MoveFileExW(tmp[i].c_str(), moves[i].second.c_str(), 0)) continue;
    rs[i].error = ErrorKey(GetLastError());
    MoveFileExW(tmp[i].c_str(), moves[i].first.c_str(), 0);
  }
  return rs;
}

std::set<std::wstring> FoldersOf(const std::vector<core::Result>& rs) {
  std::set<std::wstring> folders;
  for (const core::Result& r : rs) folders.insert(FolderOf(Wide(r.from)));
  return folders;
}

// rename:[["C:\\a\\old.txt","new.txt"],...]
void Rename(const std::string& json) {
  core::JValue v;
  std::vector<std::pair<std::wstring, std::wstring>> moves;
  if (core::ParseJson(json, v) && v.isArray)
    for (const core::JValue& m : v.items)
      if (m.isArray && m.items.size() == 2 && !m.items[0].isArray && !m.items[1].isArray) {
        const std::wstring from = Wide(m.items[0].str);
        moves.push_back({from, core::JoinPath(FolderOf(from), Wide(m.items[1].str))});
      }
  const std::vector<core::Result> rs = MoveAll(moves);
  std::vector<core::Move> done;
  for (const core::Result& r : rs)
    if (r.error.empty()) done.push_back({r.from, r.to});
  if (!done.empty()) {
    const std::string undo = core::SaveUndo(done);
    SaveData(L"undo.txt", undo.data(), undo.size());
  }
  PostJson("{\"t\":\"renamed\",\"results\":" + core::ResultsJson(rs) + ",\"undo\":" + std::to_string(LoadUndo().size()) +
           ",\"siblings\":" + SiblingsJson(FoldersOf(rs)) + "}");
}

// Takes the last rename back. What couldn't be undone stays in undo.txt for another try.
void Undo() {
  const std::vector<core::Move> back = LoadUndo();
  std::vector<std::pair<std::wstring, std::wstring>> moves;
  for (const core::Move& m : back) moves.push_back({Wide(m.from), Wide(m.to)});
  const std::vector<core::Result> rs = MoveAll(moves);
  std::vector<core::Move> left;
  for (const core::Result& r : rs)
    if (!r.error.empty()) left.push_back({r.to, r.from});
  if (left.empty()) {
    DeleteFileW((g_dir + L"\\undo.txt").c_str());
  } else {
    const std::string undo = core::SaveUndo(left);
    SaveData(L"undo.txt", undo.data(), undo.size());
  }
  PostJson("{\"t\":\"undone\",\"results\":" + core::ResultsJson(rs) + ",\"undo\":" + std::to_string(left.size()) +
           ",\"siblings\":" + SiblingsJson(FoldersOf(rs)) + "}");
}

// ---------- messages from the page ----------
// Handled after the WebView2 event returns. A new verb: here and in the page's send() calls, and
// in docs/PLAN.md's message list.
void OnPage(const std::string& m) {
  const size_t colon = m.find(':');
  const std::string verb = m.substr(0, colon), arg = colon == std::string::npos ? "" : m.substr(colon + 1);
  if (verb == "ready") {
    g_pageReady = true;
    SendBoot();
    if (!g_waiting.empty()) {
      const std::vector<std::wstring> paths = std::move(g_waiting);
      g_waiting.clear();
      AddPaths(paths);
    }
  } else if (verb == "lang") {
    g_cfg.lang = arg == "en" || arg == "zh-TW" ? arg : "auto";
    g_words = &WordsFor(g_cfg.lang);
    SaveCfg();
    SetWindowTextW(g_hwnd, g_words->appName);
    SendBoot();
  } else if (verb == "subfolders") {
    g_cfg.subfolders = arg == "1";
    SaveCfg();
    SendBoot();
  } else if (verb == "addFiles" || verb == "addFolders") {
    const std::vector<std::wstring> paths = Pick(verb == "addFolders");
    if (!paths.empty()) AddPaths(paths);
  } else if (verb == "addPaths") {
    core::JValue v;
    std::vector<std::wstring> paths;
    if (core::ParseJson(arg, v) && v.isArray)
      for (const core::JValue& p : v.items)
        if (!p.isArray) paths.push_back(Wide(p.str));
    AddPaths(paths);
  } else if (verb == "refresh") {  // the names in these folders again
    core::JValue v;
    std::set<std::wstring> folders;
    if (core::ParseJson(arg, v) && v.isArray)
      for (const core::JValue& p : v.items)
        if (!p.isArray) folders.insert(Wide(p.str));
    PostJson("{\"t\":\"siblings\",\"siblings\":" + SiblingsJson(folders) + "}");
  } else if (verb == "rename") {
    Rename(arg);
  } else if (verb == "undo") {
    Undo();
  } else if (verb == "save") {
    if (arg.size() <= kMaxState) SaveData(L"state.json", arg.data(), arg.size());
  } else if (verb == "quit") {
    PostMessageW(g_hwnd, WM_CLOSE, 0, 0);
  }
}

HRESULT OnPageMessage(ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* e) {
  LPWSTR raw = nullptr;
  if (FAILED(e->TryGetWebMessageAsString(&raw)) || !raw) return S_OK;
  std::string m = Utf8(raw);
  CoTaskMemFree(raw);
  // Files dropped on the page come along with "drop": their paths.
  if (m == "drop") {
    std::vector<std::wstring> paths;
    ComPtr<ICoreWebView2WebMessageReceivedEventArgs2> e2;
    ComPtr<ICoreWebView2ObjectCollectionView> objects;
    if (SUCCEEDED(e->QueryInterface(IID_PPV_ARGS(&e2))) && SUCCEEDED(e2->get_AdditionalObjects(&objects))) {
      UINT32 n = 0;
      objects->get_Count(&n);
      for (UINT32 i = 0; i < n; i++) {
        ComPtr<IUnknown> o;
        ComPtr<ICoreWebView2File> file;
        LPWSTR path = nullptr;
        if (SUCCEEDED(objects->GetValueAtIndex(i, &o)) && o && SUCCEEDED(o.As(&file)) && SUCCEEDED(file->get_Path(&path)) && path) {
          paths.push_back(path);
          CoTaskMemFree(path);
        }
      }
    }
    Defer([paths = std::move(paths)] { AddPaths(paths); });
    return S_OK;
  }
  Defer([m = std::move(m)] { OnPage(m); });
  return S_OK;
}

// Only text fields get a context menu (cut, copy, paste), as in a native app.
HRESULT OnContextMenu(ICoreWebView2*, ICoreWebView2ContextMenuRequestedEventArgs* e) {
  ComPtr<ICoreWebView2ContextMenuTarget> target;
  BOOL editable = FALSE;
  if (SUCCEEDED(e->get_ContextMenuTarget(&target))) target->get_IsEditable(&editable);
  if (!editable) e->put_Handled(TRUE);
  return S_OK;
}

// The page stays the page: no new windows, no navigating away (a link, or a file dropped where
// the page doesn't take it, opens nothing here).
HRESULT OnNewWindow(ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* e) {
  e->put_Handled(TRUE);
  return S_OK;
}

HRESULT OnNavigationStarting(ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* e) {
  LPWSTR uri = nullptr;
  if (SUCCEEDED(e->get_Uri(&uri)) && uri) {
    if (wcsncmp(uri, L"http", 4) == 0 || wcsncmp(uri, L"file:", 5) == 0) e->put_Cancel(TRUE);
    CoTaskMemFree(uri);
  }
  return S_OK;
}

std::wstring LoadUi() {
  HRSRC res = FindResourceW(nullptr, MAKEINTRESOURCEW(kUiResource), RT_RCDATA);
  HGLOBAL mem = res ? LoadResource(nullptr, res) : nullptr;
  const char* p = mem ? static_cast<const char*>(LockResource(mem)) : nullptr;
  if (!p) return {};
  int n = (int)SizeofResource(nullptr, res);
  if (n >= 3 && std::memcmp(p, "\xEF\xBB\xBF", 3) == 0) {
    p += 3;
    n -= 3;
  }
  return Wide(std::string_view(p, n));
}

void OnController(HRESULT hr, ICoreWebView2Controller* raw) {
  if (SUCCEEDED(hr) && raw) {
    g_ctl = raw;
    g_ctl->get_CoreWebView2(&g_view);
  }
  if (!g_view) {
    Fatal(g_words->noWebView);
    DestroyWindow(g_hwnd);
    return;
  }
  ComPtr<ICoreWebView2Controller2> c2;
  if (SUCCEEDED(g_ctl.As(&c2))) c2->put_DefaultBackgroundColor({255, GetRValue(kBg), GetGValue(kBg), GetBValue(kBg)});
  // Dropped files reach the page (which takes them and stops the browser from opening them).
  ComPtr<ICoreWebView2Settings> s;
  if (SUCCEEDED(g_view->get_Settings(&s))) {
    s->put_AreDevToolsEnabled(FALSE);
    s->put_IsStatusBarEnabled(FALSE);
    s->put_IsZoomControlEnabled(FALSE);
    ComPtr<ICoreWebView2Settings3> s3;  // no F5, Ctrl+F, Ctrl+P...; copy and paste still work
    if (SUCCEEDED(s.As(&s3))) s3->put_AreBrowserAcceleratorKeysEnabled(FALSE);
  }
  EventRegistrationToken token;
  ComPtr<ICoreWebView2_11> v11;
  if (SUCCEEDED(g_view.As(&v11)))
    v11->add_ContextMenuRequested(Callback<ICoreWebView2ContextMenuRequestedEventHandler>(OnContextMenu).Get(), &token);
  g_view->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(OnPageMessage).Get(), &token);
  g_view->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(OnNewWindow).Get(), &token);
  g_view->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(OnNavigationStarting).Get(), &token);
  RECT rc;
  GetClientRect(g_hwnd, &rc);
  g_ctl->put_Bounds(rc);
  g_view->NavigateToString(LoadUi().c_str());
  g_ctl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
}

void StartView() {
  const HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
      nullptr, g_dir.empty() ? nullptr : g_dir.c_str(), nullptr,
      Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
          [](HRESULT hr, ICoreWebView2Environment* env) -> HRESULT {
            if (SUCCEEDED(hr) && env)
              hr = env->CreateCoreWebView2Controller(
                  g_hwnd, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                              [](HRESULT hr, ICoreWebView2Controller* c) -> HRESULT {
                                OnController(hr, c);
                                return S_OK;
                              })
                              .Get());
            if (FAILED(hr)) {
              Fatal(g_words->needRuntime);
              DestroyWindow(g_hwnd);
            }
            return S_OK;
          })
          .Get());
  if (FAILED(hr)) {
    Fatal(g_words->needRuntime);
    DestroyWindow(g_hwnd);
  }
}

void ShowMain() {
  if (IsIconic(g_hwnd)) ShowWindow(g_hwnd, SW_RESTORE);
  SetForegroundWindow(g_hwnd);
}

LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  switch (m) {
    case WM_APP_RUN: {
      const std::unique_ptr<std::function<void()>> f(reinterpret_cast<std::function<void()>*>(l));
      (*f)();
      return 0;
    }
    case WM_APP_SHOW:
      ShowMain();
      return 0;
    case WM_COPYDATA: {  // a second start's paths
      const auto* cd = reinterpret_cast<const COPYDATASTRUCT*>(l);
      if (cd->dwData != kCopyPaths || cd->cbData % sizeof(wchar_t)) return FALSE;
      const std::wstring all(static_cast<const wchar_t*>(cd->lpData), cd->cbData / sizeof(wchar_t));
      std::vector<std::wstring> paths;
      for (size_t at = 0; at < all.size();) {
        const size_t nl = all.find(L'\n', at);
        const std::wstring p = all.substr(at, nl == std::wstring::npos ? std::wstring::npos : nl - at);
        if (!p.empty()) paths.push_back(p);
        if (nl == std::wstring::npos) break;
        at = nl + 1;
      }
      Defer([paths] { AddPaths(paths); });
      return TRUE;
    }
    case WM_SIZE:
      if (g_ctl) {
        g_ctl->put_IsVisible(w != SIZE_MINIMIZED);
        RECT rc;
        GetClientRect(h, &rc);
        g_ctl->put_Bounds(rc);
      }
      return 0;
    case WM_MOVE:  // keeps the page's popups (a select's list) by the window
      if (g_ctl) g_ctl->NotifyParentWindowPositionChanged();
      return 0;
    case WM_SETFOCUS:
      if (g_ctl) g_ctl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
      return 0;
    case WM_GETMINMAXINFO: {
      const UINT dpi = GetDpiForWindow(h);
      RECT r{0, 0, Scale(kMinW, dpi), Scale(kMinH, dpi)};
      AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
      reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {r.right - r.left, r.bottom - r.top};
      return 0;
    }
    case WM_DPICHANGED: {
      const RECT* r = reinterpret_cast<const RECT*>(l);
      SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
      return 0;
    }
    case WM_ENDSESSION:
      if (w) SavePlacement();
      return 0;
    case WM_CLOSE:
      SavePlacement();
      DestroyWindow(h);
      return 0;
    case WM_DESTROY:
      if (g_ctl) g_ctl->Close();
      g_ctl.Reset();
      g_view.Reset();
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(h, m, w, l);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

  // Paths on the command line (Send to, or dropped on the exe) are added to the list. For tests:
  // --data <folder> keeps everything there and runs alongside a normal copy.
  std::vector<std::wstring> paths;
  int argc = 0;
  if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
    for (int i = 1; i < argc; i++) {
      if (wcscmp(argv[i], L"--data") == 0 && i + 1 < argc) {
        wchar_t full[MAX_PATH];
        if (GetFullPathNameW(argv[++i], MAX_PATH, full, nullptr)) g_dir = full;
        g_test = true;
      } else {
        wchar_t full[32768];
        const DWORD n = GetFullPathNameW(argv[i], 32768, full, nullptr);
        if (n && n < 32768) paths.push_back(full);
      }
    }
    LocalFree(argv);
  }

  // One copy at a time: a second start hands its paths to the first and shows its window.
  if (!g_test) {
    CreateMutexW(nullptr, FALSE, kMutex);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
      if (HWND other = FindWindowW(kClass, nullptr)) {
        DWORD pid = 0;
        GetWindowThreadProcessId(other, &pid);
        AllowSetForegroundWindow(pid);
        if (!paths.empty()) {
          std::wstring all;
          for (const std::wstring& p : paths) all += p + L"\n";
          COPYDATASTRUCT cd{kCopyPaths, (DWORD)(all.size() * sizeof(wchar_t)), all.data()};
          DWORD_PTR result = 0;
          SendMessageTimeoutW(other, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&cd), SMTO_ABORTIFHUNG, 5000, &result);
        }
        PostMessageW(other, WM_APP_SHOW, 0, 0);
      }
      return 0;
    }
  }
  if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;

  if (g_dir.empty()) g_dir = DataDir();
  if (!g_dir.empty()) g_cfg = core::LoadSettings(ReadAll(g_dir + L"\\settings.txt"));
  g_words = &WordsFor(g_cfg.lang);
  g_waiting = paths;

  HICON iconBig = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0);
  HICON iconSmall = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                      GetSystemMetrics(SM_CYSMICON), 0);
  WNDCLASSEXW wc{sizeof wc};
  wc.lpfnWndProc = WndProc;
  wc.hInstance = inst;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hIcon = iconBig;
  wc.hIconSm = iconSmall;
  wc.hbrBackground = CreateSolidBrush(kBg);
  wc.lpszClassName = kClass;
  RegisterClassExW(&wc);

  // Centered in the primary monitor's work area, shrunk to fit it.
  const UINT dpi = GetDpiForSystem();
  RECT r{0, 0, Scale(kStartW, dpi), Scale(kStartH, dpi)};
  AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
  RECT work{0, 0, r.right - r.left, r.bottom - r.top};
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
  const int w = std::min<int>(r.right - r.left, work.right - work.left);
  const int h = std::min<int>(r.bottom - r.top, work.bottom - work.top);
  g_hwnd = CreateWindowExW(0, kClass, g_words->appName, WS_OVERLAPPEDWINDOW, work.left + (work.right - work.left - w) / 2,
                           work.top + (work.bottom - work.top - h) / 2, w, h, nullptr, nullptr, inst, nullptr);
  if (!g_hwnd) return 1;
  BOOL dark = TRUE;
  DwmSetWindowAttribute(g_hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
  COLORREF caption = kBg;  // Windows 11: the title bar takes the page's color
  DwmSetWindowAttribute(g_hwnd, 35 /* DWMWA_CAPTION_COLOR */, &caption, sizeof caption);

  // Where it was last closed (Windows pulls it onto a screen if that one is gone).
  const std::string place = g_dir.empty() ? std::string() : ReadAll(g_dir + L"\\window.bin");
  WINDOWPLACEMENT wp{};
  if (place.size() == sizeof wp) std::memcpy(&wp, place.data(), sizeof wp);
  if (wp.length == sizeof wp) {
    if (wp.showCmd != SW_SHOWMAXIMIZED) wp.showCmd = SW_SHOWNORMAL;
    wp.flags = 0;
    SetWindowPlacement(g_hwnd, &wp);
  } else {
    ShowWindow(g_hwnd, show);
  }
  StartView();

  MSG msg;
  while (GetMessageW(&msg, nullptr, 0, 0)) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  return (int)msg.wParam;
}

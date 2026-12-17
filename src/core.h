// Batch Rename's logic that needs no Windows: settings.txt, which names Windows refuses, the date
// a photo was taken (EXIF), the JSON the page sends and gets, and undo.txt.
// tests/core_test.cpp checks it; keep anything testable here, away from main.cpp.
#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace core {

inline bool IsWs(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

inline std::string_view Trim(std::string_view s) {
  while (!s.empty() && IsWs(s.front())) s.remove_prefix(1);
  while (!s.empty() && IsWs(s.back())) s.remove_suffix(1);
  return s;
}

inline std::vector<std::string_view> Lines(std::string_view s) {
  std::vector<std::string_view> v;
  while (!s.empty()) {
    const size_t nl = s.find('\n');
    v.push_back(s.substr(0, nl));
    if (nl == std::string_view::npos) break;
    s.remove_prefix(nl + 1);
  }
  return v;
}

// Appends `s` as a JSON string. Bytes that aren't UTF-8 pass as they are; control characters
// are escaped.
inline void Json(std::string& o, std::string_view s) {
  static const char hex[] = "0123456789abcdef";
  o += '"';
  for (const char ch : s) {
    const unsigned char c = (unsigned char)ch;
    if (c == '"' || c == '\\') {
      o += '\\';
      o += ch;
    } else if (c == '\n') {
      o += "\\n";
    } else if (c == '\r') {
      o += "\\r";
    } else if (c == '\t') {
      o += "\\t";
    } else if (c < 0x20) {
      o += "\\u00";
      o += hex[c >> 4];
      o += hex[c & 15];
    } else {
      o += ch;
    }
  }
  o += '"';
}

inline std::string Str(std::string_view s) {
  std::string o;
  Json(o, s);
  return o;
}

// ---------- settings.txt ----------
// key=value lines. Unknown keys are ignored, so an older app reads a newer file.
// A new setting: add it to Settings, LoadSettings and SaveSettings (and the page).
struct Settings {
  std::string lang = "auto";  // auto (follow Windows), en or zh-TW
  bool subfolders = false;    // a folder added brings the files of its subfolders too
};

inline Settings LoadSettings(std::string_view text) {
  Settings s;
  for (auto line : Lines(text)) {
    line = Trim(line);
    const size_t eq = line.find('=');
    if (eq == std::string_view::npos) continue;
    const std::string_view k = Trim(line.substr(0, eq)), v = Trim(line.substr(eq + 1));
    if (k == "lang") s.lang = v == "en" || v == "zh-TW" ? std::string(v) : "auto";
    if (k == "subfolders") s.subfolders = v == "1";
  }
  return s;
}

inline std::string SaveSettings(const Settings& s) {
  return "lang=" + s.lang + "\nsubfolders=" + (s.subfolders ? "1" : "0") + "\n";
}

// ---------- names ----------
// Why Windows won't take `name` as a file name, or "" when it will: "empty", "chars" (< > : " / \
// | ? * or a control character), "end" (a space or a dot at the end), "reserved" (CON, PRN, AUX,
// NUL, COM1-9, LPT1-9, with or without an extension) or "long" (over 255 UTF-16 units).
// src/ui.html's nameProblem is the same.
inline const char* NameProblem(std::wstring_view name) {
  if (name.empty()) return "empty";
  if (name.size() > 255) return "long";
  for (const wchar_t c : name)
    if (c < 32 || std::wstring_view(L"<>:\"/\\|?*").find(c) != std::wstring_view::npos) return "chars";
  if (name.back() == L' ' || name.back() == L'.') return "end";
  std::wstring_view stem = name.substr(0, name.find(L'.'));
  while (!stem.empty() && stem.back() == L' ') stem.remove_suffix(1);
  auto up = [](wchar_t c) { return c >= L'a' && c <= L'z' ? (wchar_t)(c - 32) : c; };
  std::wstring u;
  for (const wchar_t c : stem) u += up(c);
  if (u == L"CON" || u == L"PRN" || u == L"AUX" || u == L"NUL") return "reserved";
  if (u.size() == 4 && (u.rfind(L"COM", 0) == 0 || u.rfind(L"LPT", 0) == 0) && u[3] >= L'1' && u[3] <= L'9') return "reserved";
  return "";
}

// "C:\a\b.txt" -> "C:\a" and "b.txt". A root keeps its backslash ("C:\").
inline void SplitPath(std::wstring_view path, std::wstring& folder, std::wstring& name) {
  const size_t slash = path.find_last_of(L"\\/");
  if (slash == std::wstring_view::npos) {
    folder.clear();
    name = path;
    return;
  }
  folder = path.substr(0, slash);
  if (folder.size() == 2 && folder[1] == L':') folder += L'\\';
  name = path.substr(slash + 1);
}

// SplitPath's other way: "C:\a" and "b.txt" -> "C:\a\b.txt"; a root adds no second backslash
// ("C:\" -> "C:\b.txt"), so a path split and joined again is the same path.
inline std::wstring JoinPath(std::wstring_view folder, std::wstring_view name) {
  std::wstring path(folder);
  if (!path.empty() && path.back() != L'\\' && path.back() != L'/') path += L'\\';
  return path += name;
}

// ---------- EXIF ----------
namespace exif {
struct Reader {
  const uint8_t* p;
  size_t n;
  bool le;  // Intel byte order
  bool ok(size_t at, size_t len) const { return at <= n && len <= n - at; }
  unsigned U16(size_t at) const { return le ? p[at] | p[at + 1] << 8 : p[at] << 8 | p[at + 1]; }
  uint32_t U32(size_t at) const {
    return le ? (uint32_t)p[at] | (uint32_t)p[at + 1] << 8 | (uint32_t)p[at + 2] << 16 | (uint32_t)p[at + 3] << 24
              : (uint32_t)p[at] << 24 | (uint32_t)p[at + 1] << 16 | (uint32_t)p[at + 2] << 8 | (uint32_t)p[at + 3];
  }
};

// "YYYY:MM:DD HH:MM:SS" -> "YYYY-MM-DD HH:MM:SS", or "" if it isn't one (or is all zeros).
inline std::string Tidy(std::string_view s) {
  if (s.size() < 19) return "";
  for (int i = 0; i < 19; i++) {
    const char c = s[i];
    const bool sep = i == 4 || i == 7 || i == 10 || i == 13 || i == 16;
    if (sep ? !(c == ':' || c == '-' || (i == 10 && (c == ' ' || c == 'T'))) : !(c >= '0' && c <= '9')) return "";
  }
  if (s.substr(0, 4) == "0000") return "";
  std::string o(s.substr(0, 19));
  o[4] = o[7] = '-';
  o[10] = ' ';
  o[13] = o[16] = ':';
  return o;
}

// The ASCII value of `tag` in the IFD at `ifd`, or "".
inline std::string Ascii(const Reader& r, size_t ifd, unsigned tag) {
  if (!r.ok(ifd, 2)) return "";
  const unsigned count = r.U16(ifd);
  for (unsigned i = 0; i < count && i < 512; i++) {
    const size_t e = ifd + 2 + (size_t)i * 12;
    if (!r.ok(e, 12)) return "";
    if (r.U16(e) != tag || r.U16(e + 2) != 2) continue;
    const uint32_t len = r.U32(e + 4);
    const size_t at = len <= 4 ? e + 8 : r.U32(e + 8);
    if (!r.ok(at, len)) return "";
    return std::string((const char*)r.p + at, len);
  }
  return "";
}

inline uint32_t Long(const Reader& r, size_t ifd, unsigned tag) {
  if (!r.ok(ifd, 2)) return 0;
  const unsigned count = r.U16(ifd);
  for (unsigned i = 0; i < count && i < 512; i++) {
    const size_t e = ifd + 2 + (size_t)i * 12;
    if (!r.ok(e, 12)) return 0;
    if (r.U16(e) == tag && (r.U16(e + 2) == 4 || r.U16(e + 2) == 13)) return r.U32(e + 8);
  }
  return 0;
}

// The date in a TIFF structure (an EXIF block's body, or a .tif file).
inline std::string FromTiff(const uint8_t* p, size_t n) {
  if (n < 8) return "";
  Reader r{p, n, p[0] == 'I'};
  if (!((p[0] == 'I' && p[1] == 'I') || (p[0] == 'M' && p[1] == 'M')) || r.U16(2) != 42) return "";
  const size_t ifd0 = r.U32(4);
  if (const uint32_t sub = Long(r, ifd0, 0x8769)) {  // the Exif IFD
    for (const unsigned tag : {0x9003u, 0x9004u}) {  // DateTimeOriginal, DateTimeDigitized
      const std::string d = Tidy(Ascii(r, sub, tag));
      if (!d.empty()) return d;
    }
  }
  return Tidy(Ascii(r, ifd0, 0x0132));  // DateTime: when the file was last changed
}
}  // namespace exif

// When a photo was taken, from the start of its file (a JPEG's EXIF, or a TIFF), as
// "2026-12-17 14:30:05"; "" when there's no date. Reads only `n` bytes: give it the first 256 KB.
inline std::string ExifDate(const uint8_t* p, size_t n) {
  if (n >= 4 && ((p[0] == 'I' && p[1] == 'I') || (p[0] == 'M' && p[1] == 'M'))) return exif::FromTiff(p, n);
  if (n < 4 || p[0] != 0xFF || p[1] != 0xD8) return "";
  size_t at = 2;
  while (at + 4 <= n) {
    if (p[at] != 0xFF) return "";
    const uint8_t marker = p[at + 1];
    if (marker == 0xFF) {  // fill byte
      at++;
      continue;
    }
    if (marker == 0xDA || marker == 0xD9) return "";  // the image data, or the end
    const size_t len = (size_t)p[at + 2] << 8 | p[at + 3];
    if (len < 2 || at + 2 + len > n) return "";
    if (marker == 0xE1 && len >= 8 && std::string_view((const char*)p + at + 4, 6) == std::string_view("Exif\0\0", 6)) {
      const std::string d = exif::FromTiff(p + at + 10, len - 8);
      if (!d.empty()) return d;
    }
    at += 2 + len;
  }
  return "";
}

// ---------- JSON from the page ----------
inline void PutUtf8(std::string& o, uint32_t c) {
  if (c < 0x80) {
    o += (char)c;
  } else if (c < 0x800) {
    o += (char)(0xC0 | c >> 6);
    o += (char)(0x80 | (c & 63));
  } else if (c < 0x10000) {
    o += (char)(0xE0 | c >> 12);
    o += (char)(0x80 | (c >> 6 & 63));
    o += (char)(0x80 | (c & 63));
  } else {
    o += (char)(0xF0 | c >> 18);
    o += (char)(0x80 | (c >> 12 & 63));
    o += (char)(0x80 | (c >> 6 & 63));
    o += (char)(0x80 | (c & 63));
  }
}

// A JSON value of strings and arrays only: a string, or an array of them (nested). What the page
// sends: ["C:\\a.txt", ...] or [["C:\\a.txt", "b.txt"], ...].
struct JValue {
  bool isArray = false;
  std::string str;
  std::vector<JValue> items;
};

struct JParser {
  std::string_view s;
  size_t at = 0;
  void Space() {
    while (at < s.size() && IsWs(s[at])) at++;
  }
  static int Hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  }
  bool Hex4(uint32_t& v) {
    if (at + 4 > s.size()) return false;
    v = 0;
    for (int i = 0; i < 4; i++) {
      const int h = Hex(s[at + i]);
      if (h < 0) return false;
      v = v << 4 | (uint32_t)h;
    }
    at += 4;
    return true;
  }
  bool String(std::string& o) {
    if (at >= s.size() || s[at] != '"') return false;
    at++;
    while (at < s.size()) {
      const char c = s[at++];
      if (c == '"') return true;
      if ((unsigned char)c < 0x20) return false;
      if (c != '\\') {
        o += c;
        continue;
      }
      if (at >= s.size()) return false;
      const char e = s[at++];
      switch (e) {
        case '"': o += '"'; break;
        case '\\': o += '\\'; break;
        case '/': o += '/'; break;
        case 'b': o += '\b'; break;
        case 'f': o += '\f'; break;
        case 'n': o += '\n'; break;
        case 'r': o += '\r'; break;
        case 't': o += '\t'; break;
        case 'u': {
          uint32_t c1 = 0;
          if (!Hex4(c1)) return false;
          if (c1 >= 0xD800 && c1 <= 0xDBFF && at + 6 <= s.size() && s[at] == '\\' && s[at + 1] == 'u') {
            at += 2;
            uint32_t c2 = 0;
            if (!Hex4(c2) || c2 < 0xDC00 || c2 > 0xDFFF) return false;
            c1 = 0x10000 + ((c1 - 0xD800) << 10) + (c2 - 0xDC00);
          } else if (c1 >= 0xD800 && c1 <= 0xDFFF) {
            return false;  // half a pair
          }
          PutUtf8(o, c1);
          break;
        }
        default: return false;
      }
    }
    return false;
  }
  bool Value(JValue& v, int depth) {
    Space();
    if (at < s.size() && s[at] == '"') return String(v.str);
    if (depth > 8 || at >= s.size() || s[at] != '[') return false;
    v.isArray = true;
    at++;
    Space();
    if (at < s.size() && s[at] == ']') {
      at++;
      return true;
    }
    while (true) {
      v.items.emplace_back();
      if (!Value(v.items.back(), depth + 1)) return false;
      Space();
      if (at >= s.size()) return false;
      if (s[at] == ',') {
        at++;
        continue;
      }
      if (s[at] == ']') {
        at++;
        return true;
      }
      return false;
    }
  }
};

inline bool ParseJson(std::string_view s, JValue& v) {
  JParser p{s};
  if (!p.Value(v, 0)) return false;
  p.Space();
  return p.at == s.size();
}

// ---------- undo.txt ----------
// The last rename, to take back: one "new path<TAB>old path" line a file (UTF-8).
struct Move {
  std::string from, to;  // UTF-8 paths
};

inline std::string SaveUndo(const std::vector<Move>& done) {
  std::string o;
  for (const Move& m : done) o += m.to + "\t" + m.from + "\n";
  return o;
}

// The moves that take the last rename back: from each new path to its old one.
inline std::vector<Move> LoadUndo(std::string_view text) {
  std::vector<Move> v;
  for (auto line : Lines(text)) {
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    const size_t tab = line.find('\t');
    if (tab == std::string_view::npos || tab == 0 || tab + 1 >= line.size()) continue;
    v.push_back({std::string(line.substr(0, tab)), std::string(line.substr(tab + 1))});
  }
  return v;
}

// ---------- JSON for the page ----------
// One file: its path, folder, name, size, when it was last changed and when it was taken ("" if
// unknown).
struct FileInfo {
  std::string path, folder, name, modified, taken;
  uint64_t size = 0;
};

inline std::string FileJson(const FileInfo& f) {
  return "{\"path\":" + Str(f.path) + ",\"folder\":" + Str(f.folder) + ",\"name\":" + Str(f.name) +
         ",\"size\":" + std::to_string(f.size) + ",\"modified\":" + Str(f.modified) + ",\"taken\":" + Str(f.taken) + "}";
}

// A rename's (or undo's) outcome for one file: "" when done, else why not ("exists", "missing",
// "denied", "inUse", "invalid", "same", "error 5"...).
struct Result {
  std::string from, to, error;
};

inline std::string ResultsJson(const std::vector<Result>& rs) {
  std::string o = "[";
  for (const Result& r : rs) {
    if (o.size() > 1) o += ',';
    o += "{\"from\":" + Str(r.from) + ",\"to\":" + Str(r.to) + ",\"error\":" + Str(r.error) + "}";
  }
  return o + "]";
}

}  // namespace core

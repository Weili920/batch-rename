// Tests of src/core.h. Run from the repo root: powershell -ExecutionPolicy Bypass -File build.ps1 -Test
#include <cstdio>
#include <cstring>

#include "core.h"

static int g_fail = 0, g_pass = 0;

#define CHECK(...)                                                      \
  do {                                                                  \
    if (__VA_ARGS__) {                                                  \
      g_pass++;                                                         \
    } else {                                                            \
      g_fail++;                                                         \
      std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #__VA_ARGS__); \
    }                                                                   \
  } while (0)

using namespace core;

static std::string J(std::string_view s) {
  std::string o;
  Json(o, s);
  return o;
}

static std::string P(std::wstring_view n) { return NameProblem(n); }

// A TIFF block: IFD0 with DateTime (if `changed`) and a pointer to an Exif IFD with
// DateTimeOriginal (if `taken`) and DateTimeDigitized (if `digitized`).
static std::vector<uint8_t> Tiff(bool le, const char* changed, const char* taken, const char* digitized = nullptr) {
  std::vector<uint8_t> b;
  auto u16 = [&](unsigned v) {
    if (le) {
      b.push_back(v & 255);
      b.push_back(v >> 8 & 255);
    } else {
      b.push_back(v >> 8 & 255);
      b.push_back(v & 255);
    }
  };
  auto u32 = [&](uint32_t v) {
    if (le) {
      for (int i = 0; i < 4; i++) b.push_back(v >> (8 * i) & 255);
    } else {
      for (int i = 3; i >= 0; i--) b.push_back(v >> (8 * i) & 255);
    }
  };
  const int n0 = (changed ? 1 : 0) + 1, n1 = (taken ? 1 : 0) + (digitized ? 1 : 0);
  const uint32_t ifd0 = 8, sub = ifd0 + 2 + 12 * n0 + 4, data = sub + 2 + 12 * n1 + 4;
  b.push_back(le ? 'I' : 'M');
  b.push_back(le ? 'I' : 'M');
  u16(42);
  u32(ifd0);
  uint32_t at = data;
  u16(n0);
  if (changed) {
    u16(0x0132), u16(2), u32(20), u32(at);
    at += 20;
  }
  u16(0x8769), u16(4), u32(1), u32(sub);
  u32(0);
  u16(n1);
  if (taken) {
    u16(0x9003), u16(2), u32(20), u32(at);
    at += 20;
  }
  if (digitized) {
    u16(0x9004), u16(2), u32(20), u32(at);
    at += 20;
  }
  u32(0);
  for (const char* s : {changed, taken, digitized})
    if (s) b.insert(b.end(), s, s + 20);  // 19 characters and the 0
  return b;
}

// A JPEG's start: SOI, a JFIF APP0, the EXIF APP1 around `tiff`, then the image data.
static std::vector<uint8_t> Jpeg(const std::vector<uint8_t>& tiff) {
  std::vector<uint8_t> b = {0xFF, 0xD8, 0xFF, 0xE0, 0, 16, 'J', 'F', 'I', 'F', 0, 1, 1, 0, 0, 1, 0, 1, 0, 0};
  const size_t len = tiff.size() + 8;
  b.insert(b.end(), {0xFF, 0xE1, (uint8_t)(len >> 8), (uint8_t)(len & 255), 'E', 'x', 'i', 'f', 0, 0});
  b.insert(b.end(), tiff.begin(), tiff.end());
  b.insert(b.end(), {0xFF, 0xDA, 0, 2, 1, 2, 3, 0xFF, 0xD9});
  return b;
}

static std::string D(const std::vector<uint8_t>& v) { return ExifDate(v.data(), v.size()); }

static void TestBasics() {
  CHECK(J("a\"b\\c\n\x01") == "\"a\\\"b\\\\c\\n\\u0001\"");
  CHECK(J("中文") == "\"中文\"");
  CHECK(Trim("  x \r\n") == "x");
  CHECK(Lines("a\nb").size() == 2 && Lines("").empty());
  CHECK(LoadSettings("").lang == "auto" && !LoadSettings("").subfolders);
  CHECK(LoadSettings("lang=zh-TW\r\nsubfolders=1\r\n").lang == "zh-TW" && LoadSettings("subfolders=1").subfolders);
  CHECK(LoadSettings("lang=fr").lang == "auto");
  Settings s;
  s.lang = "en";
  s.subfolders = true;
  CHECK(LoadSettings(SaveSettings(s)).lang == "en" && LoadSettings(SaveSettings(s)).subfolders);
}

static void TestNames() {
  CHECK(P(L"photo.jpg") == "" && P(L".gitignore") == "" && P(L"a b") == "" && P(L"中文名稱.txt") == "");
  CHECK(P(L"") == "empty");
  CHECK(P(L"a:b") == "chars" && P(L"a?") == "chars" && P(L"a/b") == "chars" && P(L"a\\b") == "chars" && P(L"x\ty") == "chars");
  CHECK(P(L"a<b>") == "chars" && P(L"\"q\"") == "chars" && P(L"a|b") == "chars" && P(L"a*") == "chars");
  CHECK(P(L"name.") == "end" && P(L"name ") == "end" && P(L"...") == "end");
  CHECK(P(L"CON") == "reserved" && P(L"con.txt") == "reserved" && P(L"Nul") == "reserved" && P(L"aux .log") == "reserved");
  CHECK(P(L"COM1") == "reserved" && P(L"lpt9.doc") == "reserved");
  CHECK(P(L"COM0") == "" && P(L"COM10") == "" && P(L"CONSOLE") == "" && P(L"icon.png") == "" && P(L"LPT") == "");
  CHECK(P(std::wstring(255, L'a')) == "" && P(std::wstring(256, L'a')) == "long");

  std::wstring folder, name;
  SplitPath(L"C:\\a\\b.txt", folder, name);
  CHECK(folder == L"C:\\a" && name == L"b.txt");
  SplitPath(L"C:\\b.txt", folder, name);
  CHECK(folder == L"C:\\" && name == L"b.txt");
  SplitPath(L"\\\\server\\share\\x\\y", folder, name);
  CHECK(folder == L"\\\\server\\share\\x" && name == L"y");
  SplitPath(L"plain", folder, name);
  CHECK(folder.empty() && name == L"plain");

  // A new name in a file's folder: a drive root keeps one backslash, so a file renamed to its own
  // name gets its own path back (main.cpp compares paths to see which names the list gives up).
  CHECK(JoinPath(L"C:\\a", L"b.txt") == L"C:\\a\\b.txt" && JoinPath(L"C:\\", L"b.txt") == L"C:\\b.txt");
  CHECK(JoinPath(L"", L"b.txt") == L"b.txt");
  for (const wchar_t* p : {L"C:\\a\\b.txt", L"C:\\b.txt", L"\\\\server\\share\\y.txt"}) {
    SplitPath(p, folder, name);
    CHECK(JoinPath(folder, name) == p);
  }
}

static void TestExif() {
  const char* t = "2026:12:17 14:30:05";
  const char* c = "2027:01:02 03:04:05";
  const char* g = "2025:06:07 08:09:10";
  CHECK(D(Tiff(true, c, t)) == "2026-12-17 14:30:05");
  CHECK(D(Tiff(false, c, t)) == "2026-12-17 14:30:05");  // big endian
  CHECK(D(Tiff(true, c, nullptr, g)) == "2025-06-07 08:09:10");  // digitized, when there's no original
  CHECK(D(Tiff(true, c, nullptr)) == "2027-01-02 03:04:05");  // only DateTime
  CHECK(D(Tiff(true, nullptr, nullptr)) == "");
  CHECK(D(Tiff(true, c, "0000:00:00 00:00:00")) == "2027-01-02 03:04:05");  // a blank date is skipped
  CHECK(D(Jpeg(Tiff(true, c, t))) == "2026-12-17 14:30:05");
  CHECK(D(Jpeg(Tiff(false, nullptr, t))) == "2026-12-17 14:30:05");

  // Broken or cut files give no date and read nothing outside.
  std::vector<uint8_t> j = Jpeg(Tiff(true, c, t));
  for (size_t cut = 0; cut < j.size(); cut += 3) {
    std::vector<uint8_t> part(j.begin(), j.begin() + cut);
    const std::string d = D(part);
    CHECK(d.empty() || d == "2026-12-17 14:30:05");
  }
  std::vector<uint8_t> bad = Tiff(true, c, t);
  bad[4] = 0xF0;  // IFD0 far outside
  CHECK(D(bad) == "");
  CHECK(D({0x89, 'P', 'N', 'G'}) == "" && D({}) == "" && D({0xFF, 0xD8}) == "");
  std::vector<uint8_t> noExif = {0xFF, 0xD8, 0xFF, 0xE1, 0, 8, 'X', 'M', 'P', 0, 0, 0, 0xFF, 0xD9};
  CHECK(D(noExif) == "");
  CHECK(exif::Tidy("2026:12:17 14:30:05") == "2026-12-17 14:30:05" && exif::Tidy("2026:12:17") == "" && exif::Tidy("2026/12/17 14:30:05") == "");
}

static void TestJson() {
  JValue v;
  CHECK(ParseJson("[\"C:\\\\a.txt\", \"b\\\"c\"]", v) && v.isArray && v.items.size() == 2);
  CHECK(v.items[0].str == "C:\\a.txt" && v.items[1].str == "b\"c");
  JValue w;
  CHECK(ParseJson(" [ [\"a\",\"b\"] , [\"\\u4e2d\\u6587\",\"\\ud83d\\ude00\"] ] ", w) && w.items.size() == 2);
  CHECK(w.items[1].items[0].str == "中文" && w.items[1].items[1].str == "\xF0\x9F\x98\x80");
  CHECK(w.items[0].items[1].str == "b");
  JValue e;
  CHECK(ParseJson("[]", e) && e.isArray && e.items.empty());
  JValue x;
  CHECK(!ParseJson("[\"a\",]", x));
  JValue y;
  CHECK(!ParseJson("[\"a\"", y));
  JValue z;
  CHECK(!ParseJson("[1]", z));
  JValue q;
  CHECK(!ParseJson("[\"\\ud83d\"]", q));  // half a surrogate pair
  JValue r;
  CHECK(!ParseJson("[\"a\"] x", r));
  JValue s;
  CHECK(ParseJson("\"\\/\\n\\t\"", s) && !s.isArray && s.str == "/\n\t");
}

static void TestUndo() {
  const std::vector<Move> done = {{"C:\\a\\1.txt", "C:\\a\\x.txt"}, {"C:\\a\\中.txt", "C:\\a\\y.txt"}};
  const std::string text = SaveUndo(done);
  CHECK(text == "C:\\a\\x.txt\tC:\\a\\1.txt\nC:\\a\\y.txt\tC:\\a\\中.txt\n");
  const std::vector<Move> back = LoadUndo(text);
  CHECK(back.size() == 2 && back[0].from == "C:\\a\\x.txt" && back[0].to == "C:\\a\\1.txt" && back[1].to == "C:\\a\\中.txt");
  CHECK(LoadUndo("junk\n\tx\ny\t\na\tb\r\n").size() == 1 && LoadUndo("a\tb\r\n")[0].to == "b");
  CHECK(LoadUndo("").empty());
}

static void TestOut() {
  FileInfo f;
  f.path = "C:\\a\\b.jpg";
  f.folder = "C:\\a";
  f.name = "b.jpg";
  f.size = 1234;
  f.modified = "2026-12-17 10:00:00";
  CHECK(FileJson(f) == "{\"path\":\"C:\\\\a\\\\b.jpg\",\"folder\":\"C:\\\\a\",\"name\":\"b.jpg\",\"size\":1234,\"modified\":\"2026-12-17 10:00:00\",\"taken\":\"\"}");
  CHECK(ResultsJson({{"a", "b", ""}, {"c", "d", "exists"}}) == "[{\"from\":\"a\",\"to\":\"b\",\"error\":\"\"},{\"from\":\"c\",\"to\":\"d\",\"error\":\"exists\"}]");
  CHECK(ResultsJson({}) == "[]");
}

int main() {
  TestBasics();
  TestNames();
  TestExif();
  TestJson();
  TestUndo();
  TestOut();
  std::printf("%d passed, %d failed\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}

// Tests for nargs.hpp, using GoogleTest. See "Build and test" in the README.
#include "nargs.hpp"

#include <gtest/gtest.h>
#include <stdint.h>

#include <expected>
#include <filesystem>
#include <format>
#include <initializer_list>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace {

using Strings = std::vector<std::string>;
using Ints = std::vector<int>;

template <class T>
std::expected<T, nargs::Error> parse(std::initializer_list<const char*> args) {
  std::vector<const char*> argv = {"/usr/bin/app"};
  argv.append_range(args);
  return nargs::parse<T>(static_cast<int>(argv.size()), argv.data());
}

// First line of the error, without "app: "
template <class T>
std::string error(std::initializer_list<const char*> args) {
  const auto result = parse<T>(args);
  if (result) return "no error";
  if (result.error().exit_code != 2) return "not a mistake";
  const std::string& message = result.error().message;
  if (!message.starts_with("app: ")) return "no program name: " + message;
  return message.substr(5, message.find('\n') - 5);
}

template <class T>
std::string help(std::initializer_list<const char*> args = {"--help"}) {
  const auto result = parse<T>(args);
  return !result && result.error().exit_code == 0 ? result.error().message : "no help";
}

// ── Options ──
struct Server {
  std::string host;
  [[= nargs::Short('p')]] int port = 80;
  std::optional<double> rate;
};

TEST(Option, Forms) {
  for (auto args : {std::initializer_list<const char*>{"--host", "a", "--port", "8080"},
                    {"--host=a", "--port=8080"},
                    {"--host=a", "-p", "8080"},
                    {"-p8080", "--host=a"}}) {
    const auto server = parse<Server>(args);
    ASSERT_TRUE(server) << server.error().message;
    EXPECT_EQ(server->host, "a");
    EXPECT_EQ(server->port, 8080);
  }
}

TEST(Option, DefaultsAndOptionals) {
  const auto server = parse<Server>({"--host", "a"});
  ASSERT_TRUE(server);
  EXPECT_EQ(server->port, 80);
  EXPECT_EQ(server->rate, std::nullopt);
  EXPECT_EQ(parse<Server>({"--host", "a", "--rate", "1.5"})->rate, 1.5);
}

TEST(Option, LastOneWins) { EXPECT_EQ(parse<Server>({"--host=a", "-p1", "--port=2"})->port, 2); }

TEST(Option, ValueIsTakenAsIs) {
  EXPECT_EQ(parse<Server>({"--host="})->host, "");
  EXPECT_EQ(parse<Server>({"--host", ""})->host, "");
  EXPECT_EQ(parse<Server>({"--host=a=b"})->host, "a=b");
  EXPECT_EQ(parse<Server>({"--host", "--port"})->host, "--port");
  EXPECT_EQ(parse<Server>({"--host", "--"})->host, "--");
  EXPECT_EQ(parse<Server>({"--host", "日本 語"})->host, "日本 語");
  EXPECT_EQ(parse<Server>({"--host=a", "-p", "-5"})->port, -5);
}

TEST(Option, Errors) {
  EXPECT_EQ(error<Server>({}), "missing --host");
  EXPECT_EQ(error<Server>({"--host"}), "--host needs a value");
  EXPECT_EQ(error<Server>({"--host=a", "-p"}), "-p needs a value");
  EXPECT_EQ(error<Server>({"--port", "abc"}), "--port: expected int, got 'abc'");
  EXPECT_EQ(error<Server>({"-p=1"}), "-p: expected int, got '=1'");
  EXPECT_EQ(error<Server>({"--bogus"}), "unknown option '--bogus'");
  EXPECT_EQ(error<Server>({"--bogus=1"}), "unknown option '--bogus'");
  EXPECT_EQ(error<Server>({"--hos", "a"}), "unknown option '--hos', did you mean '--host'?");
  EXPECT_EQ(error<Server>({"-xp1"}), "unknown option '-x'");
  EXPECT_EQ(error<Server>({"-あ"}), "unknown option '-あ'");
  EXPECT_EQ(error<Server>({"--=1"}), "unknown option '--'");
  EXPECT_EQ(error<Server>({"--host=a", "b"}), "unexpected argument 'b'");
}

TEST(Option, WholeMessage) {
  const auto server = parse<Server>({});
  EXPECT_EQ(server.error().message, "app: missing --host\nTry 'app --help' for more information.");
}

// ── Suggestions ──
struct[[= nargs::Version("1.0")]] Similar {
  std::string model = "";
  std::string mode = "";
  int max_turns = 1;
  bool verbose = false;
  bool color = true;
  [[= nargs::positional]] std::string prompt = "";
};

// The suggested name, or "" if there is none
std::string suggestion(const char* arg) {
  const std::string message = error<Similar>({arg});
  const std::string before = std::format("unknown option '{}'", arg);
  if (message == before) return "";
  const std::string middle = before + ", did you mean '";
  if (!message.starts_with(middle) || !message.ends_with("'?")) return "unexpected: " + message;
  return message.substr(middle.size(), message.size() - middle.size() - 2);
}

TEST(Suggestion, Typos) {
  EXPECT_EQ(suggestion("--modl"), "--model");    // missing
  EXPECT_EQ(suggestion("--modeel"), "--model");  // extra
  EXPECT_EQ(suggestion("--nodel"), "--model");   // replaced
  EXPECT_EQ(suggestion("--modle"), "--model");   // swapped
  EXPECT_EQ(suggestion("--moed"), "--mode");     // the closer one of two
  EXPECT_EQ(suggestion("--max_turns"), "--max-turns");
  EXPECT_EQ(suggestion("--no-colour"), "--no-color");
  EXPECT_EQ(suggestion("--hlep"), "--help");
  EXPECT_EQ(suggestion("--vesrion"), "--version");
}

TEST(Suggestion, Abbreviations) {
  EXPECT_EQ(suggestion("--verb"), "--verbose");
  EXPECT_EQ(suggestion("--ver"), "");  // --verbose or --version
}

TEST(Suggestion, NothingSimilar) {
  EXPECT_EQ(suggestion("--quiet"), "");
  EXPECT_EQ(suggestion("--prompt"), "");  // positional
  EXPECT_EQ(error<Similar>({"--=x"}), "unknown option '--'");
}

// ── Numbers ──
struct Numbers {
  int i = 0;
  uint8_t small = 0;
  int64_t big = 0;
  uint64_t huge = 0;
  float f = 0;
};

TEST(Number, Limits) {
  EXPECT_EQ(parse<Numbers>({"--i=-2147483648"})->i, std::numeric_limits<int>::min());
  EXPECT_EQ(parse<Numbers>({"--small=255"})->small, 255);
  EXPECT_EQ(parse<Numbers>({"--big=-9223372036854775808"})->big, std::numeric_limits<int64_t>::min());
  EXPECT_EQ(parse<Numbers>({"--huge=18446744073709551615"})->huge, std::numeric_limits<uint64_t>::max());
  EXPECT_EQ(parse<Numbers>({"--f=-1.5e3"})->f, -1500.0f);
}

TEST(Number, Errors) {
  EXPECT_EQ(error<Numbers>({"--i=2147483648"}), "--i: '2147483648' is out of range");
  EXPECT_EQ(error<Numbers>({"--small=256"}), "--small: '256' is out of range");
  EXPECT_EQ(error<Numbers>({"--f=1e999"}), "--f: '1e999' is out of range");
  EXPECT_EQ(error<Numbers>({"--huge=-1"}), "--huge: expected uint, got '-1'");
  for (const char* arg : {"--i=", "--i= 1", "--i=1 ", "--i=1x", "--i=1.5", "--i=0x10", "--i=99999999999x"}) {
    EXPECT_TRUE(error<Numbers>({arg}).starts_with("--i: expected int, got '")) << arg;
  }
}

// ── Flags ──
struct Flags {
  [[= nargs::Short('a')]] bool all = false;
  [[= nargs::Short('b')]] bool brief;
  bool color = true;
  [[= nargs::Short('n')]] int lines = 10;
};

TEST(Flag, OnAndOff) {
  const auto none = parse<Flags>({});
  ASSERT_TRUE(none);
  EXPECT_FALSE(none->all);
  EXPECT_FALSE(none->brief);  // never required, and false without a default
  EXPECT_TRUE(none->color);
  EXPECT_TRUE(parse<Flags>({"--all"})->all);
  EXPECT_FALSE(parse<Flags>({"--no-color"})->color);
  EXPECT_TRUE(parse<Flags>({"--no-color", "--color"})->color);
  EXPECT_FALSE(parse<Flags>({"-a", "--no-all"})->all);
}

TEST(Flag, CombinedShortNames) {
  const auto flags = parse<Flags>({"-abn5"});
  ASSERT_TRUE(flags);
  EXPECT_TRUE(flags->all && flags->brief);
  EXPECT_EQ(flags->lines, 5);
  EXPECT_EQ(parse<Flags>({"-an", "5"})->lines, 5);
  EXPECT_EQ(error<Flags>({"-axb"}), "unknown option '-x'");
}

TEST(Flag, Errors) {
  EXPECT_EQ(error<Flags>({"--all=1"}), "--all takes no value");
  EXPECT_EQ(error<Flags>({"--no-all=1"}), "--no-all takes no value");
  EXPECT_EQ(error<Flags>({"--no-lines"}), "unknown option '--no-lines'");
}

// ── Enums and names ──
enum class Effort { low, very_high, extra_high[[= nargs::Name("max")]] };
struct Names {
  Effort effort = Effort::low;
  std::optional<Effort> other_effort;
  [[= nargs::Name("class")]] std::string class_name = "none";
};

TEST(Enum, Names) {
  EXPECT_EQ(parse<Names>({"--effort", "very-high"})->effort, Effort::very_high);
  EXPECT_EQ(parse<Names>({"--effort", "max"})->effort, Effort::extra_high);
  EXPECT_EQ(parse<Names>({"--other-effort", "low"})->other_effort, Effort::low);
  EXPECT_EQ(error<Names>({"--effort", "Low"}), "--effort: expected low|very-high|max, got 'Low'");
}

TEST(Name, ReplacesTheMemberName) {
  EXPECT_EQ(parse<Names>({"--class", "x"})->class_name, "x");
  EXPECT_EQ(error<Names>({"--class-name", "x"}), "unknown option '--class-name'");
  EXPECT_EQ(error<Names>({"--other_effort", "low"}), "unknown option '--other_effort', did you mean '--other-effort'?");
}

// ── Repeated options ──
struct Repeated {
  [[= nargs::Short('I')]] Strings include;
  Ints level = {1, 2};
};

TEST(Vector, CollectsValues) {
  EXPECT_EQ(parse<Repeated>({"--include", "a", "-Ib", "--include=c"})->include, (Strings{"a", "b", "c"}));
  EXPECT_EQ(parse<Repeated>({})->include, Strings{});
}

TEST(Vector, ReplacesTheDefault) {
  EXPECT_EQ(parse<Repeated>({})->level, (Ints{1, 2}));
  EXPECT_EQ(parse<Repeated>({"--level=3", "--level=4"})->level, (Ints{3, 4}));
}

// ── Positional arguments ──
struct Copy {
  [[= nargs::positional]] std::filesystem::path from;
  [[= nargs::positional]] int count = 1;
  [[= nargs::positional]] Strings rest;
  [[= nargs::Short('f')]] bool force = false;
};

TEST(Positional, InOrder) {
  const auto copy = parse<Copy>({"a", "-f", "2", "b", "c"});
  ASSERT_TRUE(copy) << copy.error().message;
  EXPECT_EQ(copy->from, "a");
  EXPECT_EQ(copy->count, 2);
  EXPECT_EQ(copy->rest, (Strings{"b", "c"}));
  EXPECT_TRUE(copy->force);
  EXPECT_EQ(parse<Copy>({"a"})->count, 1);
}

TEST(Positional, DashesAndDoubleDash) {
  EXPECT_EQ(parse<Copy>({"-"})->from, "-");
  EXPECT_EQ(parse<Copy>({""})->from, "");
  const auto copy = parse<Copy>({"--", "-f", "2", "--", "--help"});
  ASSERT_TRUE(copy);
  EXPECT_EQ(copy->from, "-f");
  EXPECT_EQ(copy->rest, (Strings{"--", "--help"}));
  EXPECT_FALSE(copy->force);
}

TEST(Positional, Errors) {
  EXPECT_EQ(error<Copy>({}), "missing <from>");
  EXPECT_EQ(error<Copy>({"a", "b"}), "<count>: expected int, got 'b'");
  EXPECT_EQ(error<Copy>({"--from", "a"}), "unknown option '--from'");
}

// ── Help ──
struct[[= nargs::Help("Copy files")]] Everything {
  [[ = nargs::positional, = nargs::Help("File to read") ]] std::string from;
  [[= nargs::positional]] Strings rest;
  [[= nargs::Help("Where to write")]] std::string to;
  [[ = nargs::Short('n'), = nargs::Help("Most files") ]] int max_files = 20;
  [[= nargs::Help("How hard to try")]] Effort effort_when_copying = Effort::very_high;
  std::optional<std::filesystem::path> log;
  Ints level = {1, 2};
  std::string empty = "";
  [[= nargs::Short('v')]] bool verbose = false;
  [[ = nargs::Short('c'), = nargs::Help("Print without colors") ]] bool color = true;
};

TEST(Help, Text) {
  EXPECT_EQ(help<Everything>(), R"(Usage: app --to <string> [options] <from> [<rest>...]

Copy files

Arguments:
  <from>     File to read
  <rest>...

Options:
      --to <string>      Where to write
  -n, --max-files <int>  Most files (default: 20)
      --effort-when-copying <low|very-high|max>
                         How hard to try (default: very-high)
      --log <path>
      --level <int>      (default: 1 2)
      --empty <string>
  -v, --verbose
      --no-color         Print without colors
  -h, --help             Show this help)");
}

TEST(Help, WinsOverMissingArguments) {
  EXPECT_NE(help<Everything>({"--help"}), "no help");
  EXPECT_NE(help<Everything>({"-h"}), "no help");
  EXPECT_NE(help<Everything>({"-vh"}), "no help");
  EXPECT_EQ(error<Everything>({"--bogus", "--help"}), "unknown option '--bogus'");  // the first one counts
}

struct ValueNames {
  [[= nargs::ValueName("url")]] std::string host;
  [[ = nargs::Short('H'), = nargs::ValueName("name:value"), = nargs::Help("Header to send") ]] Strings header;
  [[= nargs::ValueName("seconds")]] int timeout = 30;
};

TEST(Help, ValueName) {
  EXPECT_EQ(help<ValueNames>(), R"(Usage: app --host <url> [options]

Options:
      --host <url>
  -H, --header <name:value>  Header to send
      --timeout <seconds>    (default: 30)
  -h, --help                 Show this help)");
  EXPECT_EQ(error<ValueNames>({"--timeout=x"}), "--timeout: expected int, got 'x'");  // only the help changes
}

// ── Version ──
struct[[= nargs::Version("1.2.3")]] Versioned {
  std::string model;
};

TEST(Version, Text) {
  const auto result = parse<Versioned>({"--version"});  // wins over the missing --model
  ASSERT_FALSE(result);
  EXPECT_EQ(result.error().exit_code, 0);
  EXPECT_EQ(result.error().message, "app 1.2.3");
}

TEST(Version, IsInTheHelp) {
  EXPECT_EQ(help<Versioned>(), R"(Usage: app --model <string> [options]

Options:
      --model <string>
  -h, --help            Show this help
      --version         Show the version)");
}

struct OwnVersion {
  int version = 1;
};

TEST(Version, OnlyWithTheAnnotation) {
  EXPECT_EQ(error<Server>({"--version"}), "unknown option '--version'");
  EXPECT_EQ(parse<OwnVersion>({"--version", "2"})->version, 2);
}

struct OwnH {
  [[= nargs::Short('h')]] std::string host = "localhost";
};

TEST(Help, ShortNameCanBeTaken) {
  EXPECT_EQ(parse<OwnH>({"-h", "a"})->host, "a");
  EXPECT_EQ(help<OwnH>(), R"(Usage: app [options]

Options:
  -h, --host <string>  (default: localhost)
      --help           Show this help)");
}

// ── Program name and output ──
struct Empty {};

TEST(Program, Name) {
  const char* const plain[] = {"tool", "x"};
  EXPECT_TRUE(nargs::parse<Empty>(2, plain).error().message.starts_with("tool: unexpected argument 'x'\n"));
  EXPECT_TRUE(nargs::parse<Empty>(1, plain));
  EXPECT_TRUE(nargs::parse<Empty>(0, nullptr));
  EXPECT_TRUE(nargs::parse<Server>(0, nullptr).error().message.starts_with("program: missing --host\n"));
}

TEST(Error, Print) {
  testing::internal::CaptureStdout();
  testing::internal::CaptureStderr();
  EXPECT_EQ((nargs::Error{0, "help {}"}.print()), 0);
  EXPECT_EQ((nargs::Error{2, "wrong"}.print()), 2);
  EXPECT_EQ(testing::internal::GetCapturedStdout(), "help {}\n");
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "wrong\n");
}

}  // namespace

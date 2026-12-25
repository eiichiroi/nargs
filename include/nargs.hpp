// nargs.hpp - a small single-header command line parser built on C++26 static reflection
//
// Copyright (c) 2026 eiichiroi
// SPDX-License-Identifier: MIT
//
//   struct Args {
//       [[=nargs::positional, =nargs::Help("File to read")]] std::string file;
//       [[=nargs::Short('n'), =nargs::Help("Lines to show")]] int lines = 10;
//       bool verbose = false;
//   };
//
//   int main(int argc, char** argv) {
//       const auto args = nargs::parse<Args>(argc, argv);  // std::expected<Args, nargs::Error>
//       if (!args) return args.error().print();
//   }
//
// Requires GCC 16 or later with -std=c++26 -freflection
//
// How a member becomes an argument:
//   - std::string model;           a required option, --model <string>
//   - int max_turns = 20;          an option with a default, --max-turns <int>
//   - std::optional<T> log;        an option that may be left out
//   - std::vector<T> include;      an option that can be repeated
//   - bool verbose = false;        a flag, --verbose. --no-verbose turns it off again.
//   - enum class members           the names of the enumerators are the only values allowed
//   - [[=nargs::positional]]       an argument without a name, filled in the order of declaration
//
// Conventions:
//   - Never exits and never throws, except for what the standard library throws itself (such as out of memory).
//   - Mistakes in the struct, such as two options with the same name, are compile errors.
//   - When an option is given twice, the last one wins.
#ifndef NARGS_NARGS_HPP_
#define NARGS_NARGS_HPP_

#ifndef __cpp_impl_reflection
#error "nargs needs C++26 reflection: use GCC 16 or later with -std=c++26 -freflection"
#endif

#include <stddef.h>
#include <stdio.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <concepts>
#include <expected>
#include <filesystem>
#include <format>
#include <meta>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

namespace nargs {

// Why there are no arguments to work with. --help and --version count as one too, with an exit_code of 0.
struct Error {
  int exit_code = 2;    // 0 for --help and --version, 2 for a mistake in the arguments
  std::string message;  // the help, the version, or what was wrong

  // Writes the message to stdout if exit_code is 0, and to stderr otherwise. Returns exit_code, to return from main.
  int print() const {
    fputs((message + '\n').c_str(), exit_code == 0 ? stdout : stderr);
    return exit_code;
  }
};

// ───────────────────────────── Annotations ─────────────────────────────

// Describes a member in the help. On the struct itself, describes the whole program.
struct Help {
  const char* text;
  consteval Help(std::string_view s) : text(std::define_static_string(s)) {}
};

// Adds --version to the program. Works on the struct itself.
struct Version {
  const char* text;
  consteval Version(std::string_view s) : text(std::define_static_string(s)) {}
};

// Adds a short name, such as -n
struct Short {
  char letter;
  consteval explicit Short(char c) : letter(c) {}
};

// Names the value of an option in the help: --log <file> instead of --log <path>
struct ValueName {
  const char* text;
  consteval ValueName(std::string_view s) : text(std::define_static_string(s)) {}
};

// Sets the name on the command line, for names that C++ does not allow. Works on members and enumerators.
struct Name {
  const char* text;
  consteval Name(std::string_view s) : text(std::define_static_string(s)) {}
};

// Makes a member an argument without a name
struct Positional {};
inline constexpr Positional positional;

namespace detail {

// ───────────────────────────── Types of members ─────────────────────────────

// Whether T is some Template<...>, for example is_specialization<T>(^^std::vector)
template <class T>
consteval bool is_specialization(std::meta::info template_info) {
  constexpr std::meta::info type = std::meta::dealias(^^T);
  return std::meta::has_template_arguments(type) && std::meta::template_of(type) == template_info;
}

template <class T>
concept Optional = is_specialization<T>(^^std::optional);
template <class T>
concept Vector = is_specialization<T>(^^std::vector);
template <class T>
concept Enum = std::is_enum_v<T>;
template <class T>
concept Path = std::same_as<T, std::filesystem::path>;
template <class T>
concept Integer = std::integral<T> && !std::same_as<T, bool> && !std::same_as<T, char> && !std::same_as<T, wchar_t> &&
                  !std::same_as<T, char8_t> && !std::same_as<T, char16_t> && !std::same_as<T, char32_t>;
template <class T>
concept Value = Integer<T> || std::floating_point<T> || Enum<T> || Path<T> || std::same_as<T, std::string>;

// Type of one value: T itself, or what an optional or a vector holds
template <class T>
struct ValueOf {
  using type = T;
};
template <class T>
  requires Optional<T> || Vector<T>
struct ValueOf<T> {
  using type = typename T::value_type;
};

template <std::meta::info Member>
using MemberType = typename[:std::meta::type_of(Member):];
template <std::meta::info Member>
using MemberValue = typename ValueOf<MemberType<Member>>::type;

template <std::meta::info Member>
inline constexpr bool is_flag = std::same_as<MemberType<Member>, bool>;
template <std::meta::info Member>
inline constexpr bool is_repeated = Vector<MemberType<Member>>;
template <std::meta::info Member>
inline constexpr bool is_required = !is_flag<Member> && !is_repeated<Member> && !Optional<MemberType<Member>> &&
                                    !std::meta::has_default_member_initializer(Member);

// ───────────────────────────── Reading the struct ─────────────────────────────

template <class Note>
consteval std::optional<Note> annotation(std::meta::info entity) {
  const auto notes = std::meta::annotations_of_with_type(entity, ^^Note);
  return notes.empty() ? std::nullopt : std::optional(std::meta::extract<Note>(notes[0]));
}

consteval bool is_positional(std::meta::info member) { return annotation<Positional>(member).has_value(); }

consteval char short_name(std::meta::info member) {
  const auto note = annotation<Short>(member);
  return note ? note->letter : '\0';
}

consteval std::string_view help_text(std::meta::info entity) {
  const auto note = annotation<Help>(entity);
  return note ? note->text : "";
}

// Name of a member or an enumerator on the command line: max_turns becomes max-turns
consteval std::string_view cli_name(std::meta::info entity) {
  if (const auto note = annotation<Name>(entity)) return note->text;
  std::string name(std::meta::identifier_of(entity));
  std::ranges::replace(name, '_', '-');
  return std::define_static_string(name);
}

// Name that turns a flag off: verbose becomes no-verbose
consteval std::string_view negated_name(std::meta::info member) {
  std::string name = "no-";
  name.append_range(cli_name(member));  // GCC 16 with -fsanitize=undefined rejects std::string(cli_name(member))
  return std::define_static_string(name);
}

consteval bool has_duplicates(std::vector<std::string_view> names) {
  std::ranges::sort(names);
  return std::ranges::adjacent_find(names) != names.end();
}

// Members of the struct, as a static array that template for can iterate
template <class T>
consteval auto unchecked_members() {
  constexpr auto access = std::meta::access_context::unchecked();
  static_assert(std::meta::bases_of(^^T, access).empty(), "nargs: base classes are not supported");
  return std::define_static_array(std::meta::nonstatic_data_members_of(^^T, access));
}

// Every name that can follow "--"
template <class T>
constexpr std::vector<std::string_view> long_names() {
  std::vector<std::string_view> names;
  template for (constexpr auto m : unchecked_members<T>()) {
    if constexpr (!is_positional(m)) names.push_back(cli_name(m));
    if constexpr (is_flag<m>) names.push_back(negated_name(m));
  }
  names.push_back("help");
  if (annotation<Version>(^^T)) names.push_back("version");
  return names;
}

// Same as unchecked_members, for use everywhere else.
// Mistakes in the struct are found here. A throw is a compile error too, because this only runs at compile time.
template <class T>
consteval auto members() {
  static constexpr auto all = unchecked_members<T>();
  std::string letters;
  bool optional_seen = false;
  bool repeated_seen = false;
  template for (constexpr auto m : all) {
    constexpr std::string_view name = cli_name(m);
    static_assert(is_flag<m> || Value<MemberValue<m>>, "nargs: this type of member is not supported");
    static_assert(!name.empty() && name[0] != '-' && !name.contains('='), "nargs: this name cannot be used");
    static_assert(!annotation<Version>(m), "nargs: the version belongs on the struct");
    static_assert(!annotation<ValueName>(m) || !(is_flag<m> || is_positional(m)),
                  "nargs: only an option with a value can have a value name");
    if constexpr (is_positional(m)) {
      static_assert(!is_flag<m>, "nargs: a bool cannot be positional");
      static_assert(!annotation<Short>(m), "nargs: a positional argument cannot have a short name");
      if (repeated_seen) throw "nargs: a positional vector takes all the rest, so it must be the last one";
      if (is_required<m> && optional_seen) throw "nargs: a required positional cannot follow an optional one";
      optional_seen |= !is_required<m>;
      repeated_seen |= is_repeated<m>;
    } else {
      if constexpr (constexpr auto note = annotation<Short>(m)) {
        static_assert(note->letter > ' ' && note->letter < 0x7F && note->letter != '-',
                      "nargs: this letter cannot be a short name");
        if (letters.contains(note->letter)) throw "nargs: two options have the same short name";
        letters += note->letter;
      }
    }
  }
  if (has_duplicates(long_names<T>())) {
    throw "nargs: two options have the same name (nargs adds help, version and no-<flag>)";
  }
  return all;
}

template <Enum E>
consteval auto enumerators() {
  static constexpr auto all = std::define_static_array(std::meta::enumerators_of(^^E));
  static_assert(!has_duplicates(all | std::views::transform(cli_name) | std::ranges::to<std::vector>()),
                "nargs: two enumerators have the same name");
  return all;
}

template <class T>
consteval bool has_short_name(char letter) {
  return std::ranges::contains(members<T>(), letter, short_name);
}

// ───────────────────────────── Values <-> text ─────────────────────────────

// What the help and the errors call a type. An enum is the list of its names, as in fast|slow.
template <Value V>
std::string type_name() {
  if constexpr (Enum<V>) {
    std::string names;
    template for (constexpr auto e : enumerators<V>()) {
      if (!names.empty()) names += '|';
      names += cli_name(e);
    }
    return names;
  } else if constexpr (Integer<V>) {
    return std::is_signed_v<V> ? "int" : "uint";
  } else if constexpr (std::floating_point<V>) {
    return "number";
  } else {
    return Path<V> ? "path" : "string";
  }
}

// The error is what is wrong with the text
template <Value V>
std::expected<V, std::string> from_text(std::string_view text) {
  if constexpr (Enum<V>) {
    template for (constexpr auto e : enumerators<V>()) {
      if (text == cli_name(e)) return [:e:];
    }
  } else if constexpr (std::is_arithmetic_v<V>) {
    V number{};
    const char* last = text.data() + text.size();
    const auto [end, ec] = std::from_chars(text.data(), last, number);
    if (end == last && ec == std::errc{}) return number;
    if (end == last && ec == std::errc::result_out_of_range) {
      return std::unexpected(std::format("'{}' is out of range", text));
    }
  } else {
    return V(text);
  }
  return std::unexpected(std::format("expected {}, got '{}'", type_name<V>(), text));
}

// Default value for the help. Empty if there is nothing to show.
template <class T>
std::string to_text(const T& value) {
  if constexpr (Optional<T>) {
    return value ? detail::to_text(*value) : "";
  } else if constexpr (Vector<T>) {
    std::string list;
    for (const auto& item : value) list += (list.empty() ? "" : " ") + detail::to_text(item);
    return list;
  } else if constexpr (Enum<T>) {
    template for (constexpr auto e : enumerators<T>()) {
      if (value == [:e:]) return std::string(cli_name(e));
    }
    return "";
  } else if constexpr (Path<T>) {
    return value.string();
  } else {
    return std::format("{}", value);
  }
}

// ───────────────────────────── Help ─────────────────────────────

struct HelpRow {
  std::string left;
  std::string right;
};

// Lines up the right column. A left side that is too wide gets a line of its own.
inline std::string format_rows(std::string_view title, const std::vector<HelpRow>& rows) {
  constexpr size_t widest = 30;
  size_t width = 0;
  for (const auto& row : rows) {
    if (row.left.size() <= widest) width = std::max(width, row.left.size());
  }
  std::string out = std::format("\n\n{}:", title);
  for (const auto& [left, right] : rows) {
    if (right.empty()) {
      out += std::format("\n  {}", left);
    } else if (left.size() <= width) {
      out += std::format("\n  {:<{}}  {}", left, width, right);
    } else {
      out += std::format("\n  {}\n  {:<{}}  {}", left, "", width, right);
    }
  }
  return out;
}

template <class T>
std::string help(std::string_view program) {
  const T defaults{};
  std::string required;     // options for the first line
  std::string positionals;  // arguments for the first line
  std::vector<HelpRow> arguments;
  std::vector<HelpRow> options;

  template for (constexpr auto m : members<T>()) {
    const std::string_view name = cli_name(m);
    std::string right(help_text(m));
    if constexpr (!is_flag<m>) {
      const std::string value = is_required<m> ? "" : detail::to_text(defaults.[:m:]);
      if (!value.empty()) right += std::format("{}(default: {})", right.empty() ? "" : " ", value);
    }

    if constexpr (is_positional(m)) {
      const std::string left = std::format("<{}>{}", name, is_repeated<m> ? "..." : "");
      positionals += is_required<m> ? " " + left : std::format(" [{}]", left);
      arguments.push_back({left, right});
    } else {
      std::string option = std::format("--{}", name);
      std::string letter = short_name(m) ? std::format("-{}, ", short_name(m)) : "    ";
      if constexpr (!is_flag<m>) {
        constexpr auto value_name = annotation<ValueName>(m);
        option += std::format(" <{}>", value_name ? value_name->text : type_name<MemberValue<m>>());
      } else if (defaults.[:m:]) {  // show the form that changes something. The short name would not.
        option = std::format("--{}", negated_name(m));
        letter = "    ";
      }
      if (is_required<m>) required += " " + option;
      options.push_back({letter + option, right});
    }
  }
  options.push_back({has_short_name<T>('h') ? "    --help" : "-h, --help", "Show this help"});
  if (annotation<Version>(^^T)) options.push_back({"    --version", "Show the version"});

  std::string out = std::format("Usage: {}{} [options]{}", program, required, positionals);
  if (!help_text(^^T).empty()) out += std::format("\n\n{}", help_text(^^T));
  if (!arguments.empty()) out += format_rows("Arguments", arguments);
  return out + format_rows("Options", options);
}

// ───────────────────────────── Suggestions ─────────────────────────────

// How many characters to add, remove, replace or swap with the next one to get from a to b
inline size_t edit_distance(std::string_view a, std::string_view b) {
  // d[i][k] is the distance between the first i characters of a and the first k of b
  std::vector d(a.size() + 1, std::vector<size_t>(b.size() + 1));
  for (size_t i = 0; i <= a.size(); ++i) {
    for (size_t k = 0; k <= b.size(); ++k) {
      if (i == 0 || k == 0) {
        d[i][k] = i + k;
        continue;
      }
      d[i][k] = std::min({d[i - 1][k] + 1, d[i][k - 1] + 1, d[i - 1][k - 1] + (a[i - 1] != b[k - 1])});
      const bool swapped = i > 1 && k > 1 && a[i - 1] == b[k - 2] && a[i - 2] == b[k - 1];
      if (swapped) d[i][k] = std::min(d[i][k], d[i - 2][k - 2] + 1);
    }
  }
  return d[a.size()][b.size()];
}

// The name that was probably meant: the only one that starts with the text, or else the closest one.
// Empty if more than a third of the characters differ.
inline std::string_view closest_name(std::string_view text, const std::vector<std::string_view>& names) {
  if (text.empty()) return "";
  const auto starts_with_text = [&](std::string_view name) { return name.starts_with(text); };
  if (std::ranges::count_if(names, starts_with_text) == 1) return *std::ranges::find_if(names, starts_with_text);

  std::string_view closest;
  size_t closest_distance = text.size();
  for (std::string_view name : names) {
    const size_t distance = edit_distance(text, name);
    if (distance <= std::max(text.size(), name.size()) / 3 && distance < closest_distance) {
      closest = name;
      closest_distance = distance;
    }
  }
  return closest;
}

// ───────────────────────────── Parsing ─────────────────────────────

// Each function returns true on success. On failure it fills in error_ and returns false, and callers just return.
template <class T>
class Parser {
 public:
  Parser(std::string_view program, std::span<const char* const> args) : program_(program), args_(args) {}

  std::expected<T, Error> parse() {
    if (!parse_all()) return std::unexpected(std::move(error_));
    return std::move(out_);
  }

 private:
  bool parse_all() {
    bool options_ended = false;
    while (next_ < args_.size()) {
      const std::string_view arg = args_[next_++];
      if (options_ended || arg == "-" || !arg.starts_with('-')) {
        if (!parse_positional(arg)) return false;
      } else if (arg == "--") {
        options_ended = true;
      } else if (arg.starts_with("--")) {
        if (!parse_long(arg.substr(2))) return false;
      } else {
        if (!parse_short(arg.substr(1))) return false;
      }
    }
    return check_required();
  }

  bool fail(std::string_view what) {
    error_ = {2, std::format("{0}: {1}\nTry '{0} --help' for more information.", program_, what)};
    return false;
  }
  bool show_help() {
    error_ = {0, detail::help<T>(program_)};
    return false;
  }
  bool show_version() {
    if constexpr (constexpr auto version = annotation<Version>(^^T)) {
      error_ = {0, std::format("{} {}", program_, version->text)};
    }
    return false;
  }

  template <std::meta::info Member>
  bool& given() {
    constexpr auto index = std::ranges::find(members<T>(), Member) - members<T>().begin();
    return given_[index];
  }

  template <std::meta::info Member>
  bool store(std::string_view label, std::string_view text) {
    auto value = from_text<MemberValue<Member>>(text);
    if (!value) return fail(std::format("{}: {}", label, value.error()));
    if constexpr (is_repeated<Member>) {
      if (!given<Member>()) out_.[:Member:].clear();  // replaces the default, instead of adding to it
      out_.[:Member:].push_back(std::move(*value));
    } else {
      out_.[:Member:] = std::move(*value);
    }
    given<Member>() = true;
    return true;
  }

  // The value is either attached to the option or the next argument, even if that starts with '-'
  template <std::meta::info Member>
  bool store_option(std::string_view label, std::optional<std::string_view> attached) {
    if (attached) return store<Member>(label, *attached);
    if (next_ == args_.size()) return fail(std::format("{} needs a value", label));
    return store<Member>(label, args_[next_++]);
  }

  bool parse_positional(std::string_view arg) {
    template for (constexpr auto m : members<T>()) {
      if constexpr (is_positional(m)) {
        if (is_repeated<m> || !given<m>()) return store<m>(std::format("<{}>", cli_name(m)), arg);
      }
    }
    return fail(std::format("unexpected argument '{}'", arg));
  }

  // "name" or "name=value"
  bool parse_long(std::string_view option) {
    const std::string_view name = option.substr(0, option.find('='));
    const std::string label = std::format("--{}", name);
    std::optional<std::string_view> attached;
    if (name.size() < option.size()) attached = option.substr(name.size() + 1);

    template for (constexpr auto m : members<T>()) {
      if constexpr (is_positional(m)) {
        continue;
      } else if constexpr (is_flag<m>) {
        const bool on = name == cli_name(m);
        if (!on && name != negated_name(m)) continue;
        if (attached) return fail(std::format("{} takes no value", label));
        out_.[:m:] = on;
        return true;
      } else {
        if (name == cli_name(m)) return store_option<m>(label, attached);
      }
    }
    if (name == "help") return show_help();
    if (name == "version" && annotation<Version>(^^T)) return show_version();

    const std::string_view closest = closest_name(name, long_names<T>());
    if (closest.empty()) return fail(std::format("unknown option '{}'", label));
    return fail(std::format("unknown option '{}', did you mean '--{}'?", label, closest));
  }

  // "v", "vx" for two flags, or "n10" for an option with its value
  bool parse_short(std::string_view letters) {
    while (!letters.empty()) {
      if (!parse_letter(letters)) return false;
    }
    return true;
  }

  // Removes what it used from the start of letters
  bool parse_letter(std::string_view& letters) {
    const char letter = letters[0];
    const std::string label = std::format("-{}", letter);
    const std::string_view rest = letters.substr(1);

    template for (constexpr auto m : members<T>()) {
      if (short_name(m) != letter) continue;
      if constexpr (is_flag<m>) {
        out_.[:m:] = true;
        letters = rest;
        return true;
      } else if constexpr (!is_positional(m)) {
        letters = {};
        return store_option<m>(label, rest.empty() ? std::nullopt : std::optional(rest));
      }
    }
    if (letter == 'h') return show_help();
    // Outside ASCII, one char is only a part of a character, so show all of them
    const bool ascii = static_cast<unsigned char>(letter) < 0x80;
    return fail(std::format("unknown option '-{}'", ascii ? letters.substr(0, 1) : letters));
  }

  bool check_required() {
    template for (constexpr auto m : members<T>()) {
      if (!is_required<m> || given<m>()) continue;
      return fail(std::format(is_positional(m) ? "missing <{}>" : "missing --{}", cli_name(m)));
    }
    return true;
  }

  std::string_view program_;
  std::span<const char* const> args_;
  size_t next_ = 0;
  std::array<bool, members<T>().size()> given_{};  // which members have a value from the command line
  T out_{};
  Error error_;
};

}  // namespace detail

// Reads the arguments of main into a struct
template <class T>
  requires std::is_aggregate_v<T> && std::default_initializable<T>
std::expected<T, Error> parse(int argc, const char* const* argv) {
  std::span<const char* const> args(argv, argc > 0 ? static_cast<size_t>(argc) : 0);
  std::string_view program = "program";
  if (!args.empty()) {
    program = args[0];
    program.remove_prefix(program.rfind('/') + 1);  // all of it is kept if there is no '/'
    args = args.subspan(1);
  }
  return detail::Parser<T>(program, args).parse();
}

}  // namespace nargs

#endif  // NARGS_NARGS_HPP_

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
//   - std::variant<Run, Stop> c;   the commands run and stop. Each struct holds the arguments after its name.
//
// What annotations add:
//   - Help("...")        describes a member, or the whole program or command on the struct itself
//   - Version("1.0")     adds --version, on the struct itself
//   - Short('n')         a short name, -n
//   - Name("class")      a name that C++ does not allow, for members, enumerators and the structs of commands
//   - ValueName("file")  names the value in the help, as in --log <file>
//   - positional         takes an argument without a name, in the order of declaration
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
#include <initializer_list>
#include <meta>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <variant>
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

// Describes a member in the help. On the struct itself, describes the whole program or command.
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

// Sets the name on the command line, for names that C++ does not allow. Works on members,
// enumerators and the structs of commands.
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
concept Variant = is_specialization<T>(^^std::variant);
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
// Whether the member holds the command that was chosen
template <std::meta::info Member>
inline constexpr bool is_command = Variant<MemberValue<Member>> && !is_repeated<Member>;

// ───────────────────────────── Reading the struct ─────────────────────────────

template <class Note>
consteval std::optional<Note> annotation(std::meta::info entity) {
  const auto notes = std::meta::annotations_of_with_type(entity, ^^Note);
  return notes.empty() ? std::nullopt : std::optional(std::meta::extract<Note>(notes[0]));
}

consteval bool is_positional(std::meta::info member) { return annotation<Positional>(member).has_value(); }

// Whether the member is set with a name after "-" or "--"
template <std::meta::info Member>
inline constexpr bool is_option = !is_positional(Member) && !is_command<Member>;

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

// Name of a command, from the name of its struct: ListSessions becomes list-sessions
consteval std::string_view command_name(std::meta::info type) {
  if (const auto note = annotation<Name>(type)) return note->text;
  std::string name;
  for (char c : std::meta::identifier_of(type)) {
    const bool upper = c >= 'A' && c <= 'Z';
    if (upper && !name.empty()) name += '-';
    name += upper ? static_cast<char>(c - 'A' + 'a') : c;
  }
  return std::define_static_string(name);
}

// Joins the parts at compile time. GCC 16 with -fsanitize=undefined rejects std::string(part) here.
consteval std::string_view join(std::initializer_list<std::string_view> parts) {
  std::string text;
  for (std::string_view part : parts) text.append_range(part);
  return std::define_static_string(text);
}

// Name that turns a flag off: verbose becomes no-verbose
consteval std::string_view negated_name(std::meta::info member) { return join({"no-", cli_name(member)}); }

// Members of a struct, enumerators of an enum and structs in a variant, as static arrays that template for can iterate
template <class T>
consteval auto members() {
  return std::define_static_array(std::meta::nonstatic_data_members_of(^^T, std::meta::access_context::unchecked()));
}
template <Enum E>
consteval auto enumerators() {
  return std::define_static_array(std::meta::enumerators_of(^^E));
}

template <Variant V>
consteval auto command_types() {
  return std::define_static_array(std::meta::template_arguments_of(std::meta::dealias(^^V)));
}

template <class T>
consteval bool has_short_name(char letter) {
  return std::ranges::contains(members<T>(), letter, short_name);
}

// Every name that can follow "--"
template <class T>
constexpr std::vector<std::string_view> long_names() {
  std::vector<std::string_view> names;
  template for (constexpr auto m : members<T>()) {
    if constexpr (is_option<m>) names.push_back(cli_name(m));
    if constexpr (is_flag<m>) names.push_back(negated_name(m));
  }
  names.push_back("help");
  if (annotation<Version>(^^T)) names.push_back("version");
  return names;
}

template <Variant V>
constexpr std::vector<std::string_view> command_names() {
  std::vector<std::string_view> names;
  template for (constexpr auto c : command_types<V>()) names.push_back(command_name(c));
  return names;
}

// ───────────────────────────── Checking the struct ─────────────────────────────

// Each function returns what is wrong, for static_assert to show, or "" if nothing is.

// Mistakes in one member, whatever the others are
template <std::meta::info Member>
consteval std::string_view find_member_mistake() {
  constexpr bool positional = is_positional(Member);
  const std::string_view name = cli_name(Member);
  const char letter = short_name(Member);

  if (is_command<Member>) {
    const bool annotated = positional || annotation<Help>(Member) || annotation<Short>(Member) ||
                           annotation<Name>(Member) || annotation<ValueName>(Member) || annotation<Version>(Member);
    return annotated ? "annotations belong on the structs of the commands" : "";
  }
  if (!is_flag<Member> && !Value<MemberValue<Member>>) return "this type of member is not supported";
  if (name.empty() || name[0] == '-' || name.contains('=')) return "this name cannot be used";
  if (annotation<Version>(Member)) return "the version belongs on the struct";
  if (positional && is_flag<Member>) return "a bool cannot be positional";
  if (positional && annotation<Short>(Member)) return "a positional argument cannot have a short name";
  if (annotation<ValueName>(Member) && (positional || is_flag<Member>)) {
    return "only an option with a value can have a value name";
  }
  if (annotation<Short>(Member) && (letter <= ' ' || letter >= 0x7F || letter == '-')) {
    return "this letter cannot be a short name";
  }
  if constexpr (Enum<MemberValue<Member>>) {
    std::vector<std::string_view> names;
    for (std::meta::info e : enumerators<MemberValue<Member>>()) {
      if (std::ranges::contains(names, cli_name(e))) return join({"two enumerators have the same name, ", cli_name(e)});
      names.push_back(cli_name(e));
    }
  }
  return "";
}

template <class T>
consteval std::string_view find_mistake();

// Mistakes in the commands of a variant, and in their structs
template <Variant V>
consteval std::string_view find_command_mistake() {
  std::vector<std::string_view> names;
  template for (constexpr auto c : command_types<V>()) {
    if constexpr (!std::meta::is_class_type(c) || !std::meta::is_aggregate_type(c)) {
      return "every command has to be a plain struct";
    } else {
      const std::string_view name = command_name(c);
      if (name.empty() || name[0] == '-') return "the name of a command cannot be used";
      if (std::ranges::contains(names, name)) return join({"two commands have the same name, ", name});
      names.push_back(name);
      const std::string_view mistake = find_mistake<typename[:c:]>();
      if (!mistake.empty()) return join({name, ": ", mistake});
    }
  }
  return "";
}

template <class T>
consteval std::string_view find_mistake() {
  if (!std::meta::bases_of(^^T, std::meta::access_context::unchecked()).empty()) {
    return "base classes are not supported";
  }

  struct UsedName {
    std::string_view name;
    std::string_view user;
  };
  std::vector<UsedName> used = {{"--help", "nargs"}};
  if (annotation<Version>(^^T)) used.push_back({"--version", "nargs"});
  std::string_view optional;  // the last positional argument that can be left out
  std::string_view repeated;  // the positional vector
  std::string_view command;   // the variant of commands

  template for (constexpr auto m : members<T>()) {
    const std::string_view member = std::meta::identifier_of(m);
    const std::string_view mistake = find_member_mistake<m>();
    if (!mistake.empty()) return join({member, ": ", mistake});

    if constexpr (is_command<m>) {
      if (!command.empty()) return join({member, ": ", command, " already holds the commands"});
      if (std::ranges::any_of(members<T>(), is_positional)) {
        return join({member, ": a struct with commands cannot have positional arguments"});
      }
      const std::string_view inner = find_command_mistake<MemberValue<m>>();
      if (!inner.empty()) return join({member, ": ", inner});
      command = member;
      continue;
    }

    if (is_positional(m)) {
      if (!repeated.empty()) return join({member, ": ", repeated, " already takes all the rest"});
      if (is_required<m> && !optional.empty()) {
        return join({member, ": a required argument cannot follow ", optional, ", which is optional"});
      }
      if (!is_required<m>) optional = member;
      if (is_repeated<m>) repeated = member;
      continue;
    }

    std::vector<std::string_view> names = {join({"--", cli_name(m)})};
    if (is_flag<m>) names.push_back(join({"--", negated_name(m)}));
    if (annotation<Short>(m)) names.push_back(join({"-", std::string_view(&annotation<Short>(m)->letter, 1)}));
    for (std::string_view name : names) {
      const auto same = std::ranges::find(used, name, &UsedName::name);
      if (same != used.end()) return join({member, ": ", name, " is already used by ", same->user});
      used.push_back({name, member});
    }
  }
  return "";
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

// "--lines <int>", or "--no-color" for a flag that is on by default, because that is the form that changes something
template <std::meta::info Member>
std::string option_syntax(bool on_by_default) {
  if constexpr (is_flag<Member>) {
    return std::format("--{}", on_by_default ? negated_name(Member) : cli_name(Member));
  } else {
    constexpr auto value_name = annotation<ValueName>(Member);
    return std::format("--{} <{}>", cli_name(Member), value_name ? value_name->text : type_name<MemberValue<Member>>());
  }
}

// The help text of a member and its default value
template <std::meta::info Member>
std::string description(const MemberType<Member>& default_value) {
  std::string text(help_text(Member));
  if constexpr (!is_flag<Member> && !is_required<Member>) {
    const std::string value = detail::to_text(default_value);
    if (!value.empty()) text += std::format("{}(default: {})", text.empty() ? "" : " ", value);
  }
  return text;
}

template <class T>
std::string help(std::string_view program) {
  const T defaults{};
  std::string required;     // options for the first line
  std::string positionals;  // arguments for the first line
  std::vector<HelpRow> arguments;
  std::vector<HelpRow> commands;
  std::vector<HelpRow> options;

  template for (constexpr auto m : members<T>()) {
    if constexpr (is_command<m>) {
      positionals = is_required<m> ? " <command>" : " [<command>]";
      template for (constexpr auto c : command_types<MemberValue<m>>()) {
        constexpr std::string_view name = command_name(c);
        constexpr std::string_view text = help_text(c);
        commands.push_back({std::string(name), std::string(text)});
      }
    } else if constexpr (is_positional(m)) {
      const std::string left = std::format("<{}>{}", cli_name(m), is_repeated<m> ? "..." : "");
      positionals += is_required<m> ? " " + left : std::format(" [{}]", left);
      arguments.push_back({left, description<m>(defaults.[:m:])});
    } else {
      bool on_by_default = false;
      if constexpr (is_flag<m>) on_by_default = defaults.[:m:];
      const std::string option = option_syntax<m>(on_by_default);
      const char letter = on_by_default ? '\0' : short_name(m);  // the short name only turns a flag on
      if (is_required<m>) required += " " + option;
      const std::string left = letter ? std::format("-{}, {}", letter, option) : "    " + option;
      options.push_back({left, description<m>(defaults.[:m:])});
    }
  }
  options.push_back({has_short_name<T>('h') ? "    --help" : "-h, --help", "Show this help"});
  if (annotation<Version>(^^T)) options.push_back({"    --version", "Show the version"});

  std::string out = std::format("Usage: {}{} [options]{}", program, required, positionals);
  if (!help_text(^^T).empty()) out += std::format("\n\n{}", help_text(^^T));
  if (!arguments.empty()) out += format_rows("Arguments", arguments);
  if (!commands.empty()) out += format_rows("Commands", commands);
  out += format_rows("Options", options);
  if (!commands.empty()) out += std::format("\n\nTry '{} <command> --help' for more about a command.", program);
  return out;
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
  Parser(std::string program, std::span<const char* const> args) : program_(std::move(program)), args_(args) {}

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
      if constexpr (is_command<m>) {
        return parse_command<m>(arg);
      } else if constexpr (is_positional(m)) {
        if (is_repeated<m> || !given<m>()) return store<m>(std::format("<{}>", cli_name(m)), arg);
      }
    }
    return fail(std::format("unexpected argument '{}'", arg));
  }

  // Everything after the name belongs to the command, so a parser for its struct reads the rest
  template <std::meta::info Member>
  bool parse_command(std::string_view name) {
    using Commands = MemberValue<Member>;
    template for (constexpr auto c : command_types<Commands>()) {
      if (name != command_name(c)) continue;
      auto command = Parser<typename[:c:]>(std::format("{} {}", program_, name), args_.subspan(next_)).parse();
      if (!command) {
        error_ = std::move(command.error());
        return false;
      }
      out_.[:Member:] = std::move(*command);
      given<Member>() = true;
      next_ = args_.size();
      return true;
    }
    const std::string_view closest = closest_name(name, command_names<Commands>());
    if (closest.empty()) return fail(std::format("unknown command '{}'", name));
    return fail(std::format("unknown command '{}', did you mean '{}'?", name, closest));
  }

  // "name" or "name=value"
  bool parse_long(std::string_view option) {
    const std::string_view name = option.substr(0, option.find('='));
    const std::string label = std::format("--{}", name);
    std::optional<std::string_view> attached;
    if (name.size() < option.size()) attached = option.substr(name.size() + 1);

    template for (constexpr auto m : members<T>()) {
      if constexpr (!is_option<m>) {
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
      } else if constexpr (is_option<m>) {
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
      if (is_command<m>) return fail("missing <command>");
      return fail(std::format(is_positional(m) ? "missing <{}>" : "missing --{}", cli_name(m)));
    }
    return true;
  }

  std::string program_;  // followed by the names of the commands, as in "agent run"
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
  constexpr std::string_view mistake = detail::find_mistake<T>();
  static_assert(mistake.empty(), detail::join({"nargs: ", mistake}));

  std::span<const char* const> args(argv, argc > 0 ? static_cast<size_t>(argc) : 0);
  std::string_view program = "program";
  if (!args.empty()) {
    program = args[0];
    program.remove_prefix(program.rfind('/') + 1);  // all of it is kept if there is no '/'
    args = args.subspan(1);
  }
  if constexpr (mistake.empty()) {  // or else more errors would follow
    return detail::Parser<T>(std::string(program), args).parse();
  }
}

}  // namespace nargs

#endif  // NARGS_NARGS_HPP_

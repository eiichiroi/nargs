// Commands, each with its own arguments. Try --help, run --help, or: sessions --verbose run "fix the bug" -t5
#include <print>
#include <string>
#include <variant>

#include "nargs.hpp"

struct[[= nargs::Help("Start a new session")]] Run {
  [[ = nargs::positional, = nargs::Help("What to do") ]] std::string prompt;
  [[ = nargs::Short('t'), = nargs::Help("Most turns to run") ]] int max_turns = 20;
};

struct[[= nargs::Help("Continue an earlier session")]] Resume {
  [[= nargs::positional]] int id;
};

struct Args {
  [[= nargs::Help("Print every event")]] bool verbose = false;
  std::variant<Run, Resume> command;
};

int run(const Args& args, const Run& command) {
  std::println("run {} with {} turns, verbose: {}", command.prompt, command.max_turns, args.verbose);
  return 0;
}

int run(const Args& args, const Resume& command) {
  std::println("resume {}, verbose: {}", command.id, args.verbose);
  return 0;
}

int main(int argc, char** argv) {
  const auto args = nargs::parse<Args>(argc, argv);
  if (!args) return args.error().print();
  return std::visit([&](const auto& command) { return run(*args, command); }, args->command);
}

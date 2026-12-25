// Command line of a small coding agent. Try --help, or: agent "fix the bug" main.cpp -m opus -vt5
#include <filesystem>
#include <optional>
#include <print>
#include <string>
#include <vector>

#include "nargs.hpp"

enum class Mode { read_only, workspace_write };

struct[[ = nargs::Help("Run a coding agent in the current directory"), = nargs::Version("0.1.0") ]] Args {
  [[ = nargs::positional, = nargs::Help("What to do") ]] std::string prompt;
  [[ = nargs::positional, = nargs::Help("Files to read first") ]] std::vector<std::filesystem::path> files;
  [[ = nargs::Short('m'), = nargs::Help("Model to use") ]] std::string model;
  [[ = nargs::Short('t'), = nargs::Help("Most turns to run") ]] int max_turns = 20;
  [[= nargs::Help("What tools may change")]] Mode mode = Mode::read_only;
  [[ = nargs::ValueName("file"), = nargs::Help("Where to write the log") ]] std::optional<std::filesystem::path> log;
  [[ = nargs::Short('v'), = nargs::Help("Print every event") ]] bool verbose = false;
  [[= nargs::Help("Print without colors")]] bool color = true;
};

int main(int argc, char** argv) {
  const auto args = nargs::parse<Args>(argc, argv);
  if (!args) return args.error().print();

  // Checks beyond the type of a value are plain code
  if (args->max_turns < 1) return nargs::Error{2, "agent: --max-turns must be at least 1"}.print();

  std::println("prompt:    {}", args->prompt);
  for (const auto& file : args->files) std::println("file:      {}", file.string());
  std::println("model:     {}", args->model);
  std::println("max turns: {}", args->max_turns);
  std::println("mode:      {}", args->mode == Mode::read_only ? "read only" : "workspace write");
  if (args->log) std::println("log:       {}", args->log->string());
  std::println("verbose:   {}, color: {}", args->verbose, args->color);
}

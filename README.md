# nargs

English | [日本語](README.ja.md)

A nano-sized command line parser for the next C++, in a single header built on C++26 static reflection.

Write one plain struct, and get typed arguments and a help text from it, without macros or registration. Everything else
is kept to a minimum, so that the header can be read from top to bottom.

> **Requires C++26 and GCC 16 or later.** Compile with `-std=c++26 -freflection`. Clang does not work yet, because it does
> not support C++26 reflection.

## Usage

```cpp
#include "nargs.hpp"

enum class Mode { read_only, workspace_write };

struct [[=nargs::Help("Run a coding agent in the current directory"), =nargs::Version("0.1.0")]] Args {
  [[=nargs::positional, =nargs::Help("What to do")]] std::string prompt;
  [[=nargs::Short('m'), =nargs::Help("Model to use")]] std::string model;
  [[=nargs::Short('t'), =nargs::Help("Most turns to run")]] int max_turns = 20;
  [[=nargs::Help("What tools may change")]] Mode mode = Mode::read_only;
  [[=nargs::Short('v'), =nargs::Help("Print every event")]] bool verbose = false;
};

int main(int argc, char** argv) {
  const auto args = nargs::parse<Args>(argc, argv);
  if (!args) return args.error().print();
  std::println("{} {}", args->model, args->max_turns);
}
```

```console
$ agent "fix the bug" -m opus -vt5
opus 5
$ agent --help
Usage: agent --model <string> [options] <prompt>

Run a coding agent in the current directory

Arguments:
  <prompt>  What to do

Options:
  -m, --model <string>   Model to use
  -t, --max-turns <int>  Most turns to run (default: 20)
      --mode <read-only|workspace-write>
                         What tools may change (default: read-only)
  -v, --verbose          Print every event
  -h, --help             Show this help
      --version          Show the version
```

[`examples/agent.cpp`](examples/agent.cpp) is a longer version of this.

### Members

The type of a member and its default value decide what kind of argument it is.

| Member | Command line |
| --- | --- |
| `std::string model;` | `--model <string>`, required |
| `int max_turns = 20;` | `--max-turns <int>`, with a default that the help shows |
| `std::optional<T> log;` | `--log`, `nullopt` when it is left out |
| `std::vector<T> include;` | `--include a --include b`, empty when it is left out |
| `bool verbose = false;` | `--verbose`, or `--no-verbose` to turn it off again |
| `Mode mode = Mode::read_only;` | `--mode read-only`, one of the names in the `enum` |

`T` is an integer, a floating-point number, a `std::string`, a `std::filesystem::path` or an `enum`. The `_` in a name
becomes `-`, in enumerators too.

### Annotations

| Annotation | Effect |
| --- | --- |
| `nargs::Help("...")` | Describes a member, or the whole program when it is on the struct |
| `nargs::Version("0.1.0")` | Adds `--version` to the program. Goes on the struct |
| `nargs::Short('m')` | Adds a short name, `-m` |
| `nargs::ValueName("file")` | Names the value in the help, as in `--log <file>`. The default is the type, `<path>` |
| `nargs::positional` | Takes an argument without a name. They are filled in order, and a `std::vector` takes all the rest |
| `nargs::Name("class")` | Sets the name, for members and enumerators. Use it for names that C++ does not allow |

### Syntax

- `--name value`, `--name=value`, `-n value` and `-nvalue` all work. Short names can be combined, as in `-vt5`.
- When an option is given twice, the last one wins.
- An option takes the next argument as its value even if it starts with `-`, so `--offset -5` works. This also means that
  a forgotten value takes the next option: `--model --verbose` sets the model to `--verbose`.
- Everything after `--` is positional. So is a lone `-`, which often means standard input.

### Errors and help

`parse` returns a `std::expected`, which holds either the struct or a `nargs::Error`. It never exits, so `main` decides
what to do. `print()` writes the message and returns the exit code:

| Case | Written to | `exit_code` |
| --- | --- | --- |
| `--help` or `-h` | stdout | 0 |
| `--version`, which writes `agent 0.1.0` | stdout | 0 |
| A mistake in the arguments | stderr | 2 |

```console
$ agent "fix the bug" -m opus --mode all
agent: --mode: expected read-only|workspace-write, got 'all'
Try 'agent --help' for more information.
```

A long option that does not exist gets a suggestion if a similar one does. It is never used in its place.

```console
$ agent "fix the bug" --modle opus
agent: unknown option '--modle', did you mean '--model'?
Try 'agent --help' for more information.
```

Checks beyond the type of a value are plain code after `parse`, and can be reported the same way:

```cpp
if (args->max_turns < 1) return nargs::Error{2, "agent: --max-turns must be at least 1"}.print();
```

Mistakes in the struct are compile errors: two options with the same name, a type that is not supported, or a required
positional argument after an optional one. The message says what is wrong.

### Limitations

- No subcommands, environment variables, configuration files or shell completion.
- No abbreviations: `--verb` is an error that suggests `--verbose`.
- Base classes and nested structs are not supported.
- `--no-verbose` works for every flag, but the help shows it only for flags that are on by default.
- Clang does not compile it, because it does not support C++26 reflection.

## Build and test

Requires GCC 16 or later and CMake 3.25 or later.

```sh
cmake -B build -DCMAKE_CXX_COMPILER=g++-16
cmake --build build
ctest --test-dir build --output-on-failure
```

The tests use [GoogleTest](https://github.com/google/googletest). An installed one is used if CMake finds it, and it is
downloaded otherwise. To run some of the tests, use `build/nargs_test --gtest_filter='Option.*'`.

## Format

Run clang-format 18 or later before committing. The style is in `.clang-format`.

```sh
cmake --build build -t format        # format the sources
cmake --build build -t format-check  # only check, fails if anything needs formatting
```

These targets exist when clang-format is found while configuring.

The code follows the [Google C++ Style Guide](https://google.github.io/styleguide/cppguide.html), with these exceptions,
which njson shares apart from the last two:

- C++26, because the library is built on reflection.
- Functions, constants and enumerators are named as in the standard library (`parse`, `read_only`). The names of
  enumerators are also what users type.
- Files end in `.hpp` and `.cpp`, internals are in `detail`, and lines may have 120 columns.
- `std::filesystem::path` is one of the supported types.
- `throw` appears in `consteval` functions, where it is a compile error with a message and never runs.

## Use from another CMake project

```cmake
add_subdirectory(nargs)  # or find_package(nargs 0.1 REQUIRED) after installing it
target_link_libraries(my_app PRIVATE nargs::nargs)
```

To install it, run these in this repository:

```sh
cmake -B build -DCMAKE_CXX_COMPILER=g++-16 -DNARGS_BUILD_TESTS=OFF
cmake --install build --prefix ~/.local  # then pass -DCMAKE_PREFIX_PATH=$HOME/.local to your project
```

The library is a single header, so copying `include/nargs.hpp` and compiling with `-std=c++26 -freflection` works too.

## License

MIT. See [LICENSE](LICENSE).

---

*The n is for next, and for nano.*

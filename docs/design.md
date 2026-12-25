# Design decisions

This page records why nargs works the way it does. How to use it is in the [README](../README.md), and how it works is
in the header, which is meant to be read from top to bottom. Update this page when a decision changes, not when the code
does.

## Goals

nargs is made for small and medium programs whose arguments fit in a few structs. When two goals conflict, the earlier
one wins.

1. No surprises: the command line behaves as in most other programs
2. Small enough to read in one sitting
3. Short code for the user

## The struct

**The struct is the only definition.** Names, types, default values and what is required are read from the declarations.
Annotations add only what C++ cannot say, such as a help text or a short name.

**Reflection only, with no macros or registration.** This is the reason for requiring C++26 and GCC 16. A fallback for
older compilers would need a second way to describe arguments.

**A member without a default value is required.** There is no annotation for it, because the declaration already shows
it: a default value, `std::optional`, `std::vector` and `bool` are the ways to say that an argument may be left out. A
required option is unusual on the command line, but filling in an empty string silently would be worse.

**Every flag has a `--no-` form.** It turns off a flag that is on by default, and undoes one that an alias or a script
has set. The help shows it only for flags that are on by default, to stay short.

**There are no checks beyond the type.** Ranges and combinations of arguments are an `if` after `parse`, which every
reader knows already. `nargs::Error` reports them in the same way.

## Reading arguments

**When an option is given twice, the last one wins.** This lets users override what an alias or a script passes.

**An option always takes the next argument as its value**, even if it starts with `-`, as with `getopt`. Guessing
whether `-5` is a number or an option would make the result depend on which options exist. The price is that a forgotten
value takes the next option.

**Names cannot be abbreviated.** If `--verb` meant `--verbose`, adding an option `--verb-list` later would break the
scripts that use it.

## Errors and help

**Errors are values (`std::expected`), and nargs never exits.** `main` decides what to do, and tests can call `parse`
like any other function.

**`--help` and `--version` are an `Error` with the exit code 0.** Like a mistake, they are a reason why there is no
struct, so one line in `main` handles all three. The Rust library clap does the same.

**Help goes to stdout with 0, and mistakes go to stderr with 2.** Most command line programs and libraries do this, and
it lets `--help | less` work.

**Only the first error is reported.** The first mistake often causes the ones after it.

**Suggestions are shown, but never used.** Running something other than what was typed can do harm. An option that
starts with what was typed comes first, if there is exactly one. Otherwise the closest name by edit distance is shown,
if at most a third of its characters differ, so that unrelated names do not appear.

## Commands

**Commands are a `std::variant` of structs.** Exactly one command is chosen, and this is the type that says so. With
`std::visit`, a command without code to run it is a compile error. One `std::optional` member for each command would
also allow none or two.

**Options before the name belong to the program, and those after it to the command.** The position alone decides, so
both can have an option with the same name. The price is that `agent run --verbose` is an error if `--verbose` belongs
to the program.

**A missing command is an error, not the help.** It is a required argument like any other.

**A struct with commands cannot have positional arguments.** The first word would be either one.

## Mistakes in the struct

What the compiler rejects follows one rule:

| Case | Result | Example |
| --- | --- | --- |
| It cannot work, or could mean two things | Compile error | Two options with the same name |
| It would always be ignored | Compile error | `ValueName` on a flag |
| It works, but is of little use | Allowed | `Short` on a flag that is on by default |

In the first two cases the program never does what its author meant, so it is worth finding out early. Rejecting the
third would only add rules.

## Code style

The code follows the [Google C++ Style Guide](https://google.github.io/styleguide/cppguide.html), with these exceptions,
which njson shares apart from the last one:

- C++26 instead of C++20, because the library is built on reflection.
- Functions, constants and enumerators are named as in the standard library (`parse`, `read_only`). The names of
  enumerators are also what users type.
- Files end in `.hpp` and `.cpp`, internals are in `detail`, and lines may have 120 columns.
- `std::filesystem::path` is one of the supported types.

## Left out on purpose

| Feature | Reason | Instead |
| --- | --- | --- |
| Environment variables, configuration files | Each needs rules about what wins | Fill in the struct after `parse` |
| Shell completion | Every shell needs its own script | |
| Types of your own | A second way to read values would need a design first | A `std::string` member, converted after `parse` |
| Base classes, nested structs other than commands | More rules for names and order | Repeat the members |
| Other names for a command, `agent help run` | `agent run --help` is enough | |

These can change when there is a real need. Please open an issue with the code you would like to write.

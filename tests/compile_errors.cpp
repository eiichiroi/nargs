// Mistakes in the struct that have to be compile errors. CMakeLists.txt compiles this file once for each case, with the
// name of the case defined, and checks the message.
#include <optional>
#include <vector>

#include "nargs.hpp"

#if defined(BASE_CLASS)
struct Base {
  int x = 1;
};
struct Args : Base {};
#elif defined(NESTED_STRUCT)
struct Point {
  int x = 1;
};
struct Args {
  Point point;
};
#elif defined(CHAR_MEMBER)
struct Args {
  char letter;
};
#elif defined(OPTIONAL_BOOL)
struct Args {
  std::optional<bool> color;
};
#elif defined(VECTOR_OF_BOOL)
struct Args {
  std::vector<bool> colors;
};
#elif defined(BAD_NAME)
struct Args {
  [[= nargs::Name("a=b")]] int x;
};
#elif defined(BAD_SHORT_NAME)
struct Args {
  [[= nargs::Short('-')]] int x;
};
#elif defined(SAME_NAME)
struct Args {
  int max_turns;
  [[= nargs::Name("max-turns")]] int other;
};
#elif defined(SAME_NAME_AS_HELP)
struct Args {
  bool help;
};
#elif defined(SAME_NAME_AS_VERSION)
struct[[= nargs::Version("1.0")]] Args {
  bool version;
};
#elif defined(SAME_NAME_AS_NEGATED_FLAG)
struct Args {
  bool color;
  int no_color;
};
#elif defined(SAME_SHORT_NAME)
struct Args {
  [[= nargs::Short('p')]] int port;
  [[= nargs::Short('p')]] int pid;
};
#elif defined(SAME_ENUMERATOR)
enum class Mode { read_only, other[[= nargs::Name("read-only")]] };
struct Args {
  Mode mode;
};
#elif defined(VERSION_ON_MEMBER)
struct Args {
  [[= nargs::Version("1.0")]] int x;
};
#elif defined(VALUE_NAME_ON_FLAG)
struct Args {
  [[= nargs::ValueName("x")]] bool x;
};
#elif defined(VALUE_NAME_ON_POSITIONAL)
struct Args {
  [[ = nargs::positional, = nargs::ValueName("x") ]] int x;
};
#elif defined(POSITIONAL_BOOL)
struct Args {
  [[= nargs::positional]] bool x;
};
#elif defined(POSITIONAL_WITH_SHORT_NAME)
struct Args {
  [[ = nargs::positional, = nargs::Short('x') ]] int x;
};
#elif defined(POSITIONAL_AFTER_VECTOR)
struct Args {
  [[= nargs::positional]] std::vector<int> all;
  [[= nargs::positional]] std::optional<int> x;
};
#elif defined(REQUIRED_AFTER_OPTIONAL)
struct Args {
  [[= nargs::positional]] int x = 1;
  [[= nargs::positional]] int y;
};
#endif

int main(int argc, char** argv) { return nargs::parse<Args>(argc, argv).has_value() ? 0 : 1; }

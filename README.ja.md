# nargs

[English](README.md) | 日本語

次の C++ のための、ごく小さな(nano)コマンドライン引数ライブラリです。C++26 の静的リフレクションを使い、ヘッダ 1 つで動きます。

普通の構造体を 1 つ書くだけで、マクロも登録もなしで、型の付いた引数とヘルプが手に入ります。それ以外は最小限に抑え、ヘッダを上から下まで読めるようにしています。

> **C++26 と GCC 16 以降が前提です。** `-std=c++26 -freflection` を付けてコンパイルします。Clang は C++26 のリフレクションに未対応のため、まだ使えません。

## 使い方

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

もう少し長い例が [`examples/agent.cpp`](examples/agent.cpp) にあります。

### メンバ

メンバの型と既定値で、引数の種類が決まります。

| メンバ | コマンドライン |
| --- | --- |
| `std::string model;` | `--model <string>`。必須 |
| `int max_turns = 20;` | `--max-turns <int>`。既定値はヘルプにも出る |
| `std::optional<T> log;` | `--log`。省略すると `nullopt` |
| `std::vector<T> include;` | `--include a --include b`。省略すると空 |
| `bool verbose = false;` | `--verbose`。`--no-verbose` で取り消せる |
| `Mode mode = Mode::read_only;` | `--mode read-only`。`enum` にある名前のどれか |
| `std::variant<Run, Resume> command;` | `run ...` または `resume ...`。[コマンド](#コマンド)を参照 |

`T` に使えるのは、整数、浮動小数点数、`std::string`、`std::filesystem::path`、`enum` です。名前の `_` は `-` に変わります。列挙子も同じです。

### 注釈

| 注釈 | 効果 |
| --- | --- |
| `nargs::Help("...")` | メンバの説明。構造体に付けると、プログラム全体やコマンドの説明になる |
| `nargs::Version("0.1.0")` | プログラムに `--version` を足す。構造体に付ける |
| `nargs::Short('m')` | 短い名前 `-m` を足す |
| `nargs::ValueName("file")` | ヘルプに出る値の名前を `--log <file>` のように指定する。付けなければ `<path>` のような型の名前 |
| `nargs::positional` | 名前なしで渡す引数にする。順番に埋まり、`std::vector` は残りをすべて受け取る |
| `nargs::Name("class")` | メンバ、列挙子、コマンドの構造体の名前を指定する。C++ で使えない名前に使う |

### コマンド

コマンドごとに、引数を持つ構造体を作ります。選ばれたコマンドは `std::variant` に入ります。

```cpp
struct [[=nargs::Help("Start a new session")]] Run {
  [[=nargs::positional, =nargs::Help("What to do")]] std::string prompt;
  [[=nargs::Short('t'), =nargs::Help("Most turns to run")]] int max_turns = 20;
};

struct [[=nargs::Help("Continue an earlier session")]] Resume {
  [[=nargs::positional]] int id;
};

struct Args {
  [[=nargs::Help("Print every event")]] bool verbose = false;
  std::variant<Run, Resume> command;
};

int run(const Args& args, const Run& command);
int run(const Args& args, const Resume& command);

int main(int argc, char** argv) {
  const auto args = nargs::parse<Args>(argc, argv);
  if (!args) return args.error().print();
  return std::visit([&](const auto& command) { return run(*args, command); }, args->command);
}
```

```console
$ sessions --help
Usage: sessions [options] <command>

Commands:
  run     Start a new session
  resume  Continue an earlier session

Options:
      --verbose  Print every event
  -h, --help     Show this help

Try 'sessions <command> --help' for more about a command.
```

- 名前は構造体の名前から決まります。`ListSessions` は `list-sessions` になります。
- コマンドは必須です。省略できるようにするには、`std::optional<std::variant<...>>` にするか、既定値を書きます。
- コマンド名より前のオプションは `Args` のもの、後のオプションはコマンドのものです。例: `sessions --verbose run "fix" -t5`
- コマンドの構造体も `std::variant` を持てます。`git remote add` のような形に使います。
- コマンドを持つ構造体に、位置引数は書けません。

プログラム全体は [`examples/sessions.cpp`](examples/sessions.cpp) にあります。

### 書き方の規則

- `--name value`、`--name=value`、`-n value`、`-nvalue` のどれでも書けます。短い名前は `-vt5` のようにまとめられます。
- 同じオプションを 2 回書くと、後のものが勝ちます。
- オプションは、次の引数が `-` で始まっていても値として受け取ります。そのため `--offset -5` と書けます。一方、値を書き忘れると次のオプションが値になります。`--model --verbose` では、モデル名が `--verbose` になります。
- `--` より後は、すべて位置引数です。`-` だけの引数も位置引数で、標準入力を表すのによく使われます。

### エラーとヘルプ

`parse` は `std::expected` を返し、構造体か `nargs::Error` のどちらかが入ります。プログラムを終了させることはなく、どうするかは `main` が決めます。`print()` は文章を出力し、終了コードを返します。

| 場合 | 出力先 | `exit_code` |
| --- | --- | --- |
| `--help` または `-h` | 標準出力 | 0 |
| `--version`(`agent 0.1.0` と出力) | 標準出力 | 0 |
| 引数の誤り | 標準エラー出力 | 2 |

```console
$ agent "fix the bug" -m opus --mode all
agent: --mode: expected read-only|workspace-write, got 'all'
Try 'agent --help' for more information.
```

存在しない長いオプションには、似た名前があれば候補を出します。候補に置き換えて実行することはありません。

```console
$ agent "fix the bug" --modle opus
agent: unknown option '--modle', did you mean '--model'?
Try 'agent --help' for more information.
```

型だけでは表せない検査は、`parse` の後に普通のコードで書きます。エラーも同じ形で出せます。

```cpp
if (args->max_turns < 1) return nargs::Error{2, "agent: --max-turns must be at least 1"}.print();
```

構造体の誤りはコンパイルエラーになります。同じ名前のオプションが 2 つある、対応していない型を使っている、省略できる位置引数の後に必須の位置引数がある、といった場合です。エラーには、`nargs: pid: -p is already used by port` のように、どのメンバの何が誤りかが出ます。

### 制限

- 環境変数、設定ファイル、シェル補完には対応していません。
- 省略形は使えません。`--verb` はエラーになり、候補として `--verbose` を出します。
- 基底クラスと、コマンド以外の入れ子の構造体には対応していません。
- `--no-verbose` の形はすべてのフラグで使えますが、ヘルプに出るのは、既定で有効なフラグだけです。
- Clang は C++26 のリフレクションに未対応のため、コンパイルできません。

## ビルドとテスト

GCC 16 以降と CMake 3.25 以降が必要です。

```sh
cmake -B build -DCMAKE_CXX_COMPILER=g++-16
cmake --build build
ctest --test-dir build --output-on-failure
```

テストには [GoogleTest](https://github.com/google/googletest) を使います。インストール済みのものがあればそれを使い、なければダウンロードします。一部だけ実行するには `build/nargs_test --gtest_filter='Option.*'` とします。

## 整形

コミットの前に clang-format(18 以降)で整形してください。スタイルは `.clang-format` にあります。

```sh
cmake --build build -t format        # ソースを整形する
cmake --build build -t format-check  # 確認だけ行い、未整形があれば失敗する
```

これらのターゲットは、CMake の設定時に clang-format が見つかった場合だけ作られます。

コードは [Google C++ Style Guide](https://google.github.io/styleguide/cppguide.html) に従います。例外は次のとおりです。最後の 1 つ以外は njson と共通です。

- リフレクションを使うため、C++26 で書きます。
- 関数、定数、列挙子の名前は、標準ライブラリに倣います(`parse`、`read_only`)。列挙子の名前は、利用者が入力する文字にもなります。
- ファイルの拡張子は `.hpp` と `.cpp`、内部用の名前空間は `detail`、1 行は 120 文字までです。
- 対応する型に `std::filesystem::path` があります。

## ほかの CMake プロジェクトから使う

```cmake
add_subdirectory(nargs)  # or find_package(nargs 0.1 REQUIRED) after installing it
target_link_libraries(my_app PRIVATE nargs::nargs)
```

インストールするには、このリポジトリで次を実行します。

```sh
cmake -B build -DCMAKE_CXX_COMPILER=g++-16 -DNARGS_BUILD_TESTS=OFF
cmake --install build --prefix ~/.local  # then pass -DCMAKE_PREFIX_PATH=$HOME/.local to your project
```

単一ヘッダなので、`include/nargs.hpp` をコピーし、`-std=c++26 -freflection` を付けてコンパイルする方法でも使えます。

## ライセンス

MIT です。[LICENSE](LICENSE) を参照してください。

---

*n は next の n、そして nano の n です。*

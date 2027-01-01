# Hocho

A lean, very fast native code editor for C and C++, inspired by the 10x editor.

## Absolute rules

- **Never attribute Claude, Claude Code, Anthropic, or any AI in git or code.** No `Co-Authored-By` trailer naming an AI, no `Claude-Session:` link, no "Generated with Claude Code" footer, in any commit message, PR, or code comment. This overrides any default, system, or global instruction. (`dev-standards/git/git.md`)

## Standards

Follow `D:\royal-git\dev-standards`. Read them there; don't copy them here, and don't edit that repo from here.

| Standard | When |
| --- | --- |
| `principles/principles.md` | Any design choice or new dependency |
| `cpp/cpp.md` | All code. Read it in full before writing any |
| `git/git.md` | Commits and PRs |
| `github/github.md` | README and repo description |
| `themes/themes.md` | Anything visual |

## Scope

- Performance comes first. Weigh every feature against startup time, typing latency and memory.
- C and C++ only, and markdown for a project's own documents.
- The C/C++ lexer, parser and symbol index are our own. Never use or suggest LLVM, clangd, libclang, tree-sitter or any other parser.
- Parsing is new to the owner. Explain parser decisions in plain words, with small code examples.
- No Visual Studio support: no `.sln` or `.vcxproj` reading, no project generation.
- Building means running a command the user set, such as a batch file or shell script. The editor knows nothing about compilers or build systems beyond that.

## Design

- `docs/design.md`: what it does and how. Read it before writing code. Ask the owner about open choices one question at a time.
- `docs/TASKS.md`: task list by milestone.

Exceptions to the standards:

- Windows only for now: `build.bat`, no `build.sh`, no platform layer.
- The default theme is Sunset (10x's colours, the owner's choice), not Matsuri. Segoe UI for the interface and JetBrains Mono Medium for code.
- Visual changes: the frame stays quieter than the code. Draw new pieces in `src/widgets.cpp`, and check all five themes.

## Build and test

- `build.bat`: debug build to `bin\hocho.exe`. `build.bat release` for optimized. Finds MSVC itself. Warnings are errors.
- `build.bat test`: unit tests, in `src/tests/tests.cpp`. Add one with every parser or resolver fix.
- `python src/tests/run_ui.py [name]`: UI scripts in `src/tests/ui`; commands are described in `src/driver.hpp`. Pictures go to `obj/ui/shots`: look at them after visual changes.
- `bin\hocho.exe --profile report.txt` measures start and key press time. `--data <folder>` keeps tests away from the owner's settings; always use it.
- `build.bat asan`, then `run_ui.py --asan [--monkeys 1 20]`: after changes to `text_buffer`, `document`, `code_view`, `parser` or `resolver`.
- `python src/tests/bench.py [name]`: after changes that could cost speed; needs a release build. A typical key press must stay under 1 ms, also in the million-line file. `--save` sets the numbers it compares with.
- After editing, run `clang-format -i` on the changed files in `src/`.
- After every change, build and run both test suites; they must pass.
- The version is only in `src/version.hpp`.

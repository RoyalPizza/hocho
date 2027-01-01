# Hocho

<img src="assets/hocho.png" alt="Hocho icon: a white kitchen knife with an orange handle" width="96">

A small, fast native code editor for C and C++ on Windows, inspired by [10x](https://10xeditor.com).
It understands your code with a parser of its own, and builds by running your own batch file or
script. It does not read Visual Studio solutions or projects.

A hocho (包丁) is a Japanese kitchen knife: one sharp tool for one job.

![Hocho with its own source open, suggesting members while a test run has just finished](docs/screenshots/main.png)

## Features

- One exe of about 1.5 MB. No CPU use while idle.
- Its own lexer, parser and symbol index for C and C++: colouring, folding, go to definition,
  autocomplete and parameter hints. No language server and no compile database.
- Knows Windows' own API too: the headers a project includes are read from the installed Windows
  SDK, for about 50 MB of memory.
- Named build commands per project. Output appears as it is printed, errors can be clicked, and the
  last build's errors and warnings are underlined in the code.
- Markdown too: colours while you edit, and a preview tab with tables, images and links that follows
  as you type.
- Go to a file by typing part of its name. Find in a file or the whole project, replace in a file.
- Every kind of name has its own colour: types, functions, members, variables, enums, macros.
- Optional map of the code instead of the scrollbar, with search results and errors marked on it
  (*View > Code map*).
- Tabs, side by side splits, and five colour themes.
- Keeps each file's line endings, and notices files changed by other programs.

The parser guesses where a compiler would know: heavy templates and code made by macros can send it
to the wrong place.

## Speed

Measured in a release build on one desktop PC. Key presses are from the key to the finished frame.

| What | Time |
| --- | --- |
| Start to first frame | 40 ms |
| A key press in a file of 10,000 lines | 0.3 ms typical |
| A key press in a file of 1,000,000 lines | 0.3 to 0.5 ms typical, 6 ms at worst |
| Opening a file of 1,000,000 lines | 35 ms |
| Reading and indexing a project of 860,000 lines, cached by Windows | 92 ms |
| Finding text in all of it | 10 ms |

`python src/tests/bench.py` runs these and others.

## Status

Version 0.2.0: everything planned for the first version works, but it is new and little used. See
[Tasks](docs/TASKS.md).

## Download

Get `hocho.exe` from the [latest release](https://github.com/RoyalPizza/hocho/releases/latest). It is
one file: nothing to install. It isn't signed, so Windows may warn about an unknown publisher.

## Requirements

- Windows 10 or 11
- To build: Visual Studio Build Tools with the C++ workload

## Building

```
git clone --recurse-submodules https://github.com/RoyalPizza/hocho.git
cd hocho
build.bat release
```

The result is `bin\hocho.exe`. `build.bat` alone makes a debug build.

## Usage

Run `bin\hocho.exe`, or give it a file or project to open. Make a project with *File > New
project*; it is a small text file:

```toml
folders = ["src"]
extensions = ["c", "cpp", "h", "hpp", "md"]

[[command]]
name = "Debug"
run = "build.bat"
```

| Keys | Action |
| --- | --- |
| Ctrl+O, Ctrl+S | Open a file or project, save |
| Ctrl+P | Go to a file by name |
| Ctrl+F, Ctrl+Shift+F | Find in the file, in the project |
| F12 | Run the current build command |
| Ctrl+click, Alt+Left | Go to a definition, go back |
| Ctrl+M, O and Ctrl+M, A | Fold all, unfold all |
| Ctrl+Space | Suggestions |
| Ctrl+Shift+V | Preview a markdown file |

Settings are in `%APPDATA%\Hocho\settings.toml`.

## Tests

- `build.bat test`: the parts without a window.
- `python src/tests/run_ui.py`: plays scripts of keys and clicks against the real window. Needs a
  build first.
- `build.bat asan`, then the same with `--asan`: with AddressSanitizer. `--monkeys 1 20` plays random
  input instead of the scripts.
- `python src/tests/bench.py`: times large files and projects, and checks for leaks. Needs a release
  build.
- `build.bat parse`, then `bin\hocho_parse.exe <folder>`: what the parser finds in a folder, and how
  fast. `--list` prints every symbol, `--fuzz` feeds it damaged files,
  and `--members` counts how many `a.b` autocomplete would have known.

## Docs

- [Design](docs/design.md): what it does and how.

## Third-party

- [Dear ImGui](https://github.com/ocornut/imgui), MIT
- [tomlc17](https://github.com/cktan/tomlc17), MIT
- [JetBrains Mono](https://github.com/JetBrains/JetBrainsMono), SIL Open Font License 1.1

Their license texts are in [licenses](licenses). The default theme uses the colours of the Sunset
scheme from the [10x editor](https://10xeditor.com).

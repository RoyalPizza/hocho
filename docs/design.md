# Design

Hocho is a small, very fast code editor for C and C++. You open a project, edit, and run your own
build script. It understands the code with a parser of its own, built for editing, not compiling.

## Decided

- Windows 10 and 11 first, other platforms later. Nothing is built for them early, but the modules
  that don't draw or talk to Windows stay plain C++, and the code font is one we can ship anywhere.
- Dear ImGui with its Win32 and Direct3D 11 backends for the window, menu bar, tabs and panels.
- The code view is our own, drawn with `ImDrawList`. It doesn't use ImGui's text widgets.
- Code font: JetBrains Mono Medium, shipped with Hocho (about 270 KB, SIL Open Font License 1.1;
  the license text ships too). The font can be changed in settings.
- The default theme is Sunset: the colours of the 10x editor's scheme of that name, which the owner
  uses. Square shapes, and a quiet frame: the code is the most colourful thing on screen. The themes of
  the other apps are there too.
- Names are coloured by what they mean, from the symbol index, not only by how they are written.
- No title bar of Windows: the menus, the build command and its button share that row.
- UI font: Segoe UI, loaded from Windows, never shipped. Other platforms will need another one.
- You open a project file. It lists the folders, file types and build commands.
- Several named build commands per project. One key runs the current one.
- Our own lexer, parser and symbol index for C and C++. No off-the-shelf parser of any kind.
- Tabs with splits. No free docking, no second window.
- Few shortcuts, listed below. No Vim mode.
- Errors come from the compiler, never from our parser: the last build's errors are underlined in
  the code.
- No debugging, now or planned.
- No Visual Studio support: no `.sln` or `.vcxproj`.

## Proposed

Picked by default and built that way; the owner hasn't judged them yet:

- A map of the code can replace the scrollbar. Off by default; it costs about 0.2 ms per key press.
- The file list looks like 10x's: full names, a c or h in a blue square, the open file in blue.
- The project file is TOML, parsed with tomlc17 as in Surume.
- A file is held in memory as a gap buffer with a table of line starts.
- How the parser works, under Understanding C and C++.
- The targets under Performance.

## Shortcuts

| Keys | Action |
| --- | --- |
| Ctrl+O | Open a file or a project |
| Ctrl+S | Save |
| Ctrl+P | Go to file by name |
| Ctrl+F | Find in this file |
| Ctrl+Shift+F | Find in the whole project |
| F12 | Run the current build command |
| Ctrl+M, O | Fold all |
| Ctrl+M, A | Unfold all |
| Ctrl+click | Go to definition |
| Alt+Left | Go back |
| Ctrl+Space | Show suggestions |
| Ctrl+Shift+V | Preview a markdown file |

Plus the standard editing keys: undo, redo, cut, copy, paste, select all, and moving by word, line
and page.

## Project file

`<name>.hocho`, kept wherever you like. Paths are relative to it.

```toml
folders = ["src", "third-party/imgui"]
extensions = ["c", "cpp", "h", "hpp"]

[[command]]
name = "Debug"
run = "build.bat"

[[command]]
name = "Release"
run = "build.bat release"
```

Commands run in the project file's folder. The last one picked is remembered on this PC, not in the
project file.

## Build

- F12 saves every changed file, then runs the current command. Its output appears in a panel as it
  arrives.
- Running it again while it runs does nothing; a Stop button ends it and everything it started.
- Lines that name a file and line number, `file.cpp(12)` or `file.cpp:12:5`, can be clicked. That
  and the words `error` and `warning` are the only things Hocho knows about compilers.
- Lines with an error are underlined in red in the code, warnings in yellow. Hovering shows the
  message. Editing the line removes its underline, and the next build replaces them all.
- Underlines move with their line when lines are added or removed above it.
- No errors while typing. Our parser guesses, and underlining good code is worse than nothing.

## Understanding C and C++

This is the heart of Hocho, as much as the editor itself: our own lexer, parser and symbol index,
written from scratch. No LLVM, clangd, libclang, tree-sitter or any other parser.

A compiler has to understand everything exactly and may stop at an error. An editor is the other
way round: the code is half typed most of the time, answers must come at once, and a good guess
beats no answer. So ours is much smaller than a compiler. It never checks whether code is valid, and
it skips what it can't follow and carries on.

It works in four steps, each using the one before:

| Step | Takes | Gives | Used for |
| --- | --- | --- | --- |
| 1. Lexer | Text | Tokens: names, keywords, numbers, strings, comments, symbols | Colouring |
| 2. Parser | Tokens | Declarations and scopes: functions, types, members, variables, macros | Folding |
| 3. Index | Every file's declarations | One table of names for the project | Jump to definition, lists of names |
| 4. Resolver | The cursor's place and the index | What a name there most likely means | Autocomplete, the right definition |

For `player.health`, the resolver finds where `player` was declared, sees it is a `Player`, looks up
that struct, and offers its members.

How it stays small and fast:

- Files are parsed on their own, in parallel, and never by expanding `#include`. A header is parsed
  once, not once for every file that includes it. This is the main reason it can beat a compiler.
- Function bodies are skipped over when indexing. Only the one being edited is read in full, to know
  its local variables.
- An edit parses only that file again, in the background.
- Tokens and declarations are plain arrays of small structs, with no tree of separate allocations.

What makes C++ hard, and what we do:

| Problem | Answer |
| --- | --- |
| Macros can hide any code | Record them and jump to them, but don't expand them |
| `#if` branches | Read every branch, since we don't know the compiler flags |
| `a * b;` can be a multiplication or a declaration | Guess from the code around it and the index |
| Overloads | List them all, best match first |
| Templates | Know their names and members. Don't work out what they produce |
| `auto` | Follow the initializer, when it is a simple expression |
| Windows' headers aren't in the project | Follow `#include` into the newest Windows SDK on this PC |
| The standard library isn't in the project | A short built-in list of members for the common containers |

Windows' headers are read in the background after the project's own files. Their names rank below the
project's, and they aren't in the file list or searches. For `windows.h` and Direct3D that is about
120,000 names and 50 MB, the most memory anything here takes.

How an edit stays cheap in a huge file: nothing that grows with the file happens on a key press.
Line starts are kept in a gap buffer, so an edit moves none of them. The symbols aren't moved either:
the document remembers the range edited since the last parse, and places are translated. Files over
1 MB are parsed again only in a pause of typing.

Testing: a command-line program runs the parser over real code (Dear ImGui and the owner's own
projects), to check what it finds and how fast. Broken and cut-off input must never crash it.

## Markdown

The one language besides C and C++, for the README and notes of a project. Our own small parser again:
`markdown_line` colours a line while editing, and `markdown_parse` cuts the whole text into blocks for the
preview.

- The preview is a tab of its own that can't be edited. It shows the text as it is now, saved or not.
  A long file is laid out again only in a pause of typing.
- It covers what GitHub shows. HTML is left out, except images and line breaks.
- Pictures come from local files only, read by Windows. Nothing is fetched from the web or from other
  computers: looking at a document must not tell anyone.
- Web links open in the browser, links to files in a tab. No link runs anything.

## Performance

Every feature is weighed against these. Measured in a release build:

| What | Target |
| --- | --- |
| Start to a usable window | under 100 ms |
| Key press to the finished frame | under 2 ms of our own work |
| CPU while idle | none: sleep until input or a background result |
| Project size to design for | 1 million lines |
| Parse a whole project, files already read once | under 2 s at 1 million lines |
| Find in the whole project, files already read once | under 200 ms at 1 million lines |

- Only visible lines are laid out and drawn, so the length of a file doesn't matter.
- Disk reads, searching, indexing and builds never run on the UI thread, except loading the file
  being opened.

## Modules

| Module | Job |
| --- | --- |
| `main` | Window, Direct3D, main loop |
| `app` | What is open, and every action |
| `gui` | Menu bar, tabs, splits, panels |
| `code_view` | Draws a document; cursor, selection, scrolling, suggestions |
| `widgets` | Tabs, icons, badges: what Dear ImGui doesn't have |
| `document` | An open file: its text, colouring state, folds and errors |
| `text_buffer` | A file's text, edits, undo |
| `lexer` | Text to tokens |
| `parser` | Tokens to declarations and scopes |
| `markdown` | Colours and blocks of markdown |
| `markdown_view`, `images` | The preview |
| `symbol_index` | Every declaration in the project, by name |
| `resolver` | What a name means at the cursor |
| `project` | Project file |
| `search` | Go to file, find |
| `jobs` | Background threads: listing, parsing, searching |
| `build_process`, `build_output` | Runs commands; reads errors from what they print |
| `driver` | Plays test scripts against the window |
| `system_headers` | Finds the Windows SDK |
| `files`, `dialogs`, `settings`, `theme`, `log` | As in the other apps |

`text_buffer`, `lexer`, `parser`, `symbol_index`, `resolver`, `project` and `search` don't include
ImGui, so tests run without a window.

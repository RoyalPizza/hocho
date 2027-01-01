# Tasks

What and why is in [design.md](design.md). Each milestone ends with something usable.

## M1: Edit and build

- [ ] `build.bat`, with Dear ImGui and tomlc17 as submodules
- [ ] Window with a menu bar, Matsuri colours and Segoe UI; sleeps while idle
- [ ] JetBrains Mono shipped with its license
- [ ] `text_buffer`: load, edit, undo, redo, save, with tests. Keeps a file's line endings
- [ ] `code_view`: drawing, cursor, selection, clipboard, mouse, scrolling, line numbers
- [ ] Project file, file tree, tabs
- [ ] Named build commands, output panel, clickable errors, Stop
- [ ] Underline the last build's errors and warnings in the code, with the message on hover
- [ ] Ask before closing unsaved files; notice files changed by other programs
- [ ] Measure start time and key press time against the targets

## M2: Find your way around

- [ ] `lexer`, with tests
- [ ] Syntax colouring from its tokens
- [ ] Ctrl+P, go to file
- [ ] Ctrl+F, find and replace in this file
- [ ] Ctrl+Shift+F, find in the project
- [ ] Splits

## M3: Our own parser

- [ ] `parser`: functions, types, members, enums, macros, globals, scopes
- [ ] Command-line program that runs it over real code and reports what it found and the time
- [ ] Feed it broken and cut-off code; it must never crash or hang
- [ ] Folding
- [ ] `symbol_index`, filled on background threads
- [ ] Ctrl+click to go to a definition, Alt+Left to go back

## M4: Autocomplete

- [ ] Names from the project and the current function
- [ ] `resolver`: members after `.`, `->` and `::`
- [ ] Parameter hints while typing a call

## Later

- [ ] Settings window, with the other themes
- [ ] Linux and macOS

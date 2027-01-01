# Tasks

What and why is in [design.md](design.md). Each milestone ends with something usable.

## M1: Edit and build

- [x] `build.bat`, with Dear ImGui and tomlc17 as submodules
- [x] Window with a menu bar, Matsuri colours and Segoe UI; sleeps while idle
- [x] JetBrains Mono shipped with its license
- [x] `text_buffer`: load, edit, undo, redo, save, with tests. Keeps a file's line endings
- [x] `code_view`: drawing, cursor, selection, clipboard, mouse, scrolling, line numbers
- [x] Project file, file tree, tabs
- [x] Named build commands, output panel, clickable errors, Stop
- [x] Underline the last build's errors and warnings in the code, with the message on hover
- [x] Ask before closing unsaved files; notice files changed by other programs
- [x] Measure start time and key press time against the targets

## M2: Find your way around

- [x] `lexer`, with tests
- [x] Syntax colouring from its tokens
- [x] Ctrl+P, go to file
- [x] Ctrl+F, find and replace in this file
- [x] Ctrl+Shift+F, find in the project
- [x] Splits

## M3: Our own parser

- [x] `parser`: functions, types, members, enums, macros, globals, scopes
- [x] Command-line program that runs it over real code and reports what it found and the time
- [x] Feed it broken and cut-off code; it must never crash or hang
- [x] Folding
- [x] `symbol_index`, filled on background threads
- [x] Ctrl+click to go to a definition, Alt+Left to go back

## M4: Autocomplete

- [x] Names from the project and the current function
- [x] `resolver`: members after `.`, `->` and `::`
- [x] Parameter hints while typing a call

## M5: Hardening

- [x] File list as in 10x: a c or h in a blue square, and full names
- [x] Benchmarks on a million-line file and projects of 1,000 and 10,000 files
- [x] Random input with AddressSanitizer, leak checks, odd and broken files
- [x] Autocomplete for Windows' own API

## M6: Looks

- [x] Sunset theme with 10x's colours, and names coloured by meaning
- [x] Title row with menus and build button, flat tabs, code map, icon
- [x] Find bar, search results, file picker and welcome page redone

## M7: Markdown

- [x] Colours while editing
- [x] Preview tab

## Later

- [ ] The owner uses it for real work; fix what that turns up
- [ ] Replace in the whole project
- [ ] Settings window (the theme and code size are in the View menu; the font is in the settings file)
- [ ] Linux and macOS

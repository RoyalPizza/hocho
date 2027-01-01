# Hocho

A small, fast native code editor for C and C++, inspired by [10x](https://10xeditor.com). It will
not read Visual Studio solutions or projects: a build is a command you choose, such as a batch file
or shell script, and the editor runs it.

A hocho (包丁) is a Japanese kitchen knife: one sharp tool for one job.

## Goals

- Performance first: opens at once, no lag while typing, no CPU use while idle.
- C and C++ only.
- Build commands are your own scripts.
- No Visual Studio integration.

## Status

Designed, but there is no code yet. Next is a first version that edits files and runs builds; see
[Tasks](docs/TASKS.md).

## Docs

- [Design](docs/design.md): what it does and how.

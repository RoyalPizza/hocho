@echo off
setlocal

rem Usage: build.bat [release|test|parse]
rem   (nothing)  debug build of bin\hocho.exe
rem   release    optimized build of bin\hocho.exe
rem   test       builds and runs the tests
rem   parse      optimized bin\hocho_parse.exe: runs the parser over folders and reports

rem Find MSVC via vswhere unless cl is already on PATH
where cl >nul 2>nul
if not errorlevel 1 goto :have_cl
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find VC\Auxiliary\Build\vcvars64.bat`) do set "VCVARS=%%i"
if not defined VCVARS (
    echo MSVC not found. Install Visual Studio Build Tools with the C++ workload.
    exit /b 1
)
call "%VCVARS%" >nul 2>nul
:have_cl

set CONFIG=debug
if "%1"=="release" set CONFIG=release
if "%1"=="test" set CONFIG=test
if "%1"=="parse" set CONFIG=parse

set OBJ=obj\%CONFIG%
if not exist bin mkdir bin
if exist %OBJ% rmdir /s /q %OBJ%
mkdir %OBJ%

set IMGUI=third-party\imgui
set TOML=third-party\tomlc17\src
set INCLUDES=/I src /external:W0 /external:I %IMGUI% /external:I %IMGUI%\backends /external:I %TOML%
set CFG=/Od /Zi /RTC1 /MTd /D_DEBUG /DHOCHO_TOOLS
set LINKCFG=/DEBUG
if "%CONFIG%"=="release" set CFG=/O2 /MT /DNDEBUG /DHOCHO_TOOLS
if "%CONFIG%"=="release" set LINKCFG=/OPT:REF /OPT:ICF
if "%CONFIG%"=="parse" set CFG=/O2 /MT /DNDEBUG
if "%CONFIG%"=="parse" set LINKCFG=
set COMMON=/nologo /c /MP /EHsc /utf-8 %CFG% /DUNICODE /D_UNICODE %INCLUDES% /Fo:%OBJ%\ /Fd:%OBJ%\
rem C4062 as an error: every switch on an enum must handle all members
set OURS=/std:c++20 /W4 /WX /we4062

if "%CONFIG%"=="test" goto :test
if "%CONFIG%"=="parse" goto :parse

cl %COMMON% /std:c++20 /W0 ^
    %IMGUI%\imgui.cpp %IMGUI%\imgui_draw.cpp %IMGUI%\imgui_tables.cpp %IMGUI%\imgui_widgets.cpp ^
    %IMGUI%\backends\imgui_impl_win32.cpp %IMGUI%\backends\imgui_impl_dx11.cpp
if errorlevel 1 exit /b 1
cl %COMMON% /W0 /D_CRT_SECURE_NO_WARNINGS %TOML%\tomlc17.c
if errorlevel 1 exit /b 1
cl %COMMON% %OURS% src\*.cpp
if errorlevel 1 exit /b 1
rem A running exe can't be overwritten, but it can be renamed: Hocho can build itself
if exist bin\hocho.old.exe del /q bin\hocho.old.exe >nul 2>nul
if exist bin\hocho.exe move /y bin\hocho.exe bin\hocho.old.exe >nul 2>nul
rc /nologo /fo %OBJ%\hocho.res src\hocho.rc
if errorlevel 1 exit /b 1
link /nologo %LINKCFG% /SUBSYSTEM:WINDOWS /OUT:bin\hocho.exe /PDB:bin\hocho.pdb ^
    /ILK:%OBJ%\hocho.ilk %OBJ%\*.obj %OBJ%\hocho.res ^
    user32.lib shell32.lib ole32.lib uuid.lib dwmapi.lib d3d11.lib dxgi.lib d3dcompiler.lib
if errorlevel 1 exit /b 1
echo Built bin\hocho.exe
exit /b 0

:test
cl %COMMON% /W0 /D_CRT_SECURE_NO_WARNINGS %TOML%\tomlc17.c
if errorlevel 1 exit /b 1
set CORE=src\log.cpp src\files.cpp src\text_buffer.cpp src\lexer.cpp src\parser.cpp ^
    src\symbol_index.cpp src\resolver.cpp src\project.cpp src\search.cpp src\build_output.cpp
cl %COMMON% %OURS% %CORE% src\tests\tests.cpp
if errorlevel 1 exit /b 1
link /nologo %LINKCFG% /SUBSYSTEM:CONSOLE /OUT:bin\hocho_tests.exe /PDB:bin\hocho_tests.pdb ^
    /ILK:%OBJ%\hocho_tests.ilk %OBJ%\*.obj
if errorlevel 1 exit /b 1
bin\hocho_tests.exe
exit /b %errorlevel%

:parse
cl %COMMON% %OURS% src\log.cpp src\files.cpp src\lexer.cpp src\parser.cpp src\tests\parse_main.cpp
if errorlevel 1 exit /b 1
link /nologo /SUBSYSTEM:CONSOLE /OUT:bin\hocho_parse.exe %OBJ%\*.obj
if errorlevel 1 exit /b 1
echo Built bin\hocho_parse.exe
exit /b 0

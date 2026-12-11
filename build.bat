@echo off
rem Builds Server.exe, Client.exe and tools\vmbridge.exe into bin\
rem Works from any prompt: uses MSVC (finds Visual Studio itself) or MinGW g++.
setlocal
cd /d "%~dp0"
if not exist bin mkdir bin
if not exist build mkdir build

where cl >nul 2>&1 && goto msvc
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto trymingw
"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath > "%TEMP%\lab5_vsdir.txt"
set /p VSDIR=<"%TEMP%\lab5_vsdir.txt"
if not defined VSDIR goto trymingw
if not exist "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" goto trymingw
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul
goto msvc

:trymingw
where g++ >nul 2>&1 && goto mingw
echo No compiler found. Install Visual Studio (C++ workload) or MinGW-w64.
exit /b 1

:msvc
echo Building with MSVC...
cl /nologo /EHsc /W3 /std:c++17 /Fo:build\ /Fe:bin\Server.exe Server.cpp || exit /b 1
cl /nologo /EHsc /W3 /std:c++17 /Fo:build\ /Fe:bin\Client.exe Client.cpp || exit /b 1
cl /nologo /EHsc /W3 /std:c++17 /Fo:build\ /Fe:bin\vmbridge.exe tools\vmbridge.cpp || exit /b 1
goto done

:mingw
echo Building with MinGW g++...
g++ -std=c++17 -O2 -Wall -o bin\Server.exe Server.cpp -lws2_32 -pthread || exit /b 1
g++ -std=c++17 -O2 -Wall -o bin\Client.exe Client.cpp -lws2_32 || exit /b 1
g++ -std=c++17 -O2 -Wall -o bin\vmbridge.exe tools\vmbridge.cpp -pthread || exit /b 1

:done
echo Build OK: bin\Server.exe bin\Client.exe bin\vmbridge.exe

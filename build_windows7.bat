@echo off
setlocal
where g++ >nul 2>nul
if errorlevel 1 (
  echo MinGW-w64 g++ was not found. Install MinGW-w64 and add its bin folder to PATH.
  pause
  exit /b 1
)
if not exist build mkdir build

echo Building command-line engine...
g++ -std=c++14 -O3 -DNDEBUG -D_WIN32_WINNT=0x0601 -DWINVER=0x0601 -DWIN32_LEAN_AND_MEAN -DNOMINMAX src\main.cpp -o build\BedrockCracker.exe -pthread -static -static-libgcc -static-libstdc++
if errorlevel 1 (
  echo CLI build failed.
  pause
  exit /b 1
)

echo Building Windows GUI...
g++ -std=c++14 -O3 -DNDEBUG -D_WIN32_WINNT=0x0601 -DWINVER=0x0601 -DWIN32_LEAN_AND_MEAN -DNOMINMAX -DUNICODE -D_UNICODE src\gui.cpp -o build\BedrockCracker-GUI.exe -mwindows -static -static-libgcc -static-libstdc++ -lcomctl32 -lcomdlg32
if errorlevel 1 (
  echo GUI build failed.
  pause
  exit /b 1
)

echo Build successful:
echo   build\BedrockCracker.exe
echo   build\BedrockCracker-GUI.exe
pause

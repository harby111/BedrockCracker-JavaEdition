@echo off
setlocal
where g++ >nul 2>nul
if errorlevel 1 (
  echo MinGW-w64 g++ was not found. Install MinGW-w64 and add its bin folder to PATH.
  pause
  exit /b 1
)
if not exist build mkdir build
g++ -std=c++14 -O3 -DNDEBUG -D_WIN32_WINNT=0x0601 -DWIN32_LEAN_AND_MEAN -DNOMINMAX src\main.cpp -o build\BedrockCracker.exe -pthread -static -static-libgcc -static-libstdc++
if errorlevel 1 (
  echo Build failed.
  pause
  exit /b 1
)
echo Build successful: build\BedrockCracker.exe
pause

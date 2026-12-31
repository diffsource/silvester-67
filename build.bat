@echo off
cd /d "%~dp0"
g++ main.cpp -o silvester67.exe -Os -s -static -mwindows -fno-exceptions -fno-rtti -Wall -ffunction-sections -Wl,--gc-sections -ld2d1 -ldwrite -lwinmm %*

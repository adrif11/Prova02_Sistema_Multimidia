@echo off
rem Compila transmissor_video.c e receptor_video.c (GStreamer MinGW 64-bit + gcc).
rem Ajuste GST_DIR se o GStreamer estiver em outra pasta.
cd /d "%~dp0"

set "GST_DIR=C:\Program Files\gstreamer\1.0\mingw_x86_64"
set "PATH=%GST_DIR%\bin;C:\mingw64\mingw64\bin;%LOCALAPPDATA%\Microsoft\WinGet\Links;%PATH%"
set "FLAGS=-Wall -I"%GST_DIR%\include\gstreamer-1.0" -I"%GST_DIR%\include\glib-2.0" -I"%GST_DIR%\lib\glib-2.0\include" -L"%GST_DIR%\lib" -lgstreamer-1.0 -lgobject-2.0 -lglib-2.0"

taskkill /f /im transmissor_video.exe >nul 2>&1
taskkill /f /im receptor_video.exe >nul 2>&1

gcc transmissor_video.c %FLAGS% -o transmissor_video.exe || goto erro
gcc receptor_video.c %FLAGS% -o receptor_video.exe || goto erro
echo [+] Compilado: transmissor_video.exe e receptor_video.exe
exit /b 0

:erro
echo [!] Erro durante a compilacao!
exit /b 1

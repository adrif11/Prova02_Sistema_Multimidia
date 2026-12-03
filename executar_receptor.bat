@echo off
rem Executa o receptor com a pasta do GStreamer na frente do PATH (evita carregar DLLs de outro MinGW).
rem Uso: executar_receptor.bat [porta] [arquivo] [latencia_ms]
set "PATH=C:\Program Files\gstreamer\1.0\mingw_x86_64\bin;%PATH%"
"%~dp0receptor_video.exe" %*

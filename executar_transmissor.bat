@echo off
rem Executa o transmissor com a pasta do GStreamer na frente do PATH (evita carregar DLLs de outro MinGW).
rem Uso: executar_transmissor.bat [host] [porta] [largura] [altura] [fps] [bitrate_kbps] [teste|webcam|arquivo]
set "PATH=C:\Program Files\gstreamer\1.0\mingw_x86_64\bin;%PATH%"
"%~dp0transmissor_video.exe" %*

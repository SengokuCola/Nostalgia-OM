@echo off
chcp 65001 >nul
cd /d "%~dp0"
echo 正在启动 RAW 胶片暗房体验站 (http://127.0.0.1:8765) ...
start "" "http://127.0.0.1:8765"
"..\..\out-local\raw-film-env\Scripts\python.exe" server.py
pause

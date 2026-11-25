@echo off
title BEAT GAME installer
rem Serves the SLOOP installer with the BEAT GAME firmware in it (release\site) and opens it in the browser.
rem Needs Python. Close this window when the install is done.
cd /d "%~dp0release\site"
start "" "http://localhost:8766/webapp/installer/"
where py >nul 2>nul && (py -m http.server 8766 --bind 127.0.0.1) || (python -m http.server 8766 --bind 127.0.0.1)
pause

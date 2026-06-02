@echo off
setlocal

where py >nul 2>nul
if %errorlevel%==0 (
    py -3 "%~dp0makefsdata.py" "%~dp0html"
    exit /b %errorlevel%
)

python "%~dp0makefsdata.py" "%~dp0html"
exit /b %errorlevel%

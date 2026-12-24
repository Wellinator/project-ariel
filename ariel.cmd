@echo off
rem Project Ariel's command line on Windows: ariel / .\ariel (tools\ariel.py; Linux, macOS: ./ariel)
setlocal
where py >nul 2>nul
if %errorlevel%==0 (
    py -3 "%~dp0tools\ariel.py" %*
) else (
    python "%~dp0tools\ariel.py" %*
)
exit /b %errorlevel%

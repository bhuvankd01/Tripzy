@echo off
REM =========================================================================
REM Bus Reservation Management System - One-Click Local Server Launcher
REM Starts a local Python HTTP server for the web/ folder and opens the app.
REM =========================================================================

cd /d "%~dp0"

REM Verify Python is installed
where python >nul 2>nul
if errorlevel 1 (
    echo Python is required to run the local server, but was not found in PATH.
    pause
    exit /b 1
)

REM Pick port 8080 if free (checking IPv4 & IPv6), otherwise pick 8081..8085
set PORT=
for %%p in (8080 8081 8082 8083 8084 8085) do (
    if not defined PORT (
        python -c "import socket,sys; s4=socket.socket(socket.AF_INET); s6=socket.socket(socket.AF_INET6); busy=(s4.connect_ex(('127.0.0.1',%%p))==0 or s6.connect_ex(('::1',%%p))==0); s4.close(); s6.close(); sys.exit(1 if busy else 0)" && set PORT=%%p
    )
)
if not defined PORT set PORT=8090

echo Starting Bus Reservation Management System...
echo Local URL: http://localhost:%PORT%
echo Press Ctrl+C in this window to stop the server.
echo.

REM Wait ~1 second for the server to start listening, then open the browser
start "" /b cmd /c "ping -n 2 127.0.0.1 >nul && start http://localhost:%PORT%"

REM Serve the web/ directory over HTTP (required by WebAssembly)
python -u -m http.server %PORT% --directory web
pause

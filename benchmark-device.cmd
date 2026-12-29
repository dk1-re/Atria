@echo off
setlocal EnableExtensions
if defined ATRIA_PYTHON goto :custom
where.exe py >nul 2>&1
if not errorlevel 1 goto :launcher
where.exe python >nul 2>&1
if errorlevel 1 goto :missing
python -B -X utf8 "%~dp0tools\device_session.py" %*
goto :done
:launcher
py -3 -B -X utf8 "%~dp0tools\device_session.py" %*
goto :done
:custom
"%ATRIA_PYTHON%" -B -X utf8 "%~dp0tools\device_session.py" %*
goto :done
:missing
echo Python 3.9+ is required for the combined report. Set ATRIA_PYTHON to the path of python.exe.
echo The native benchmark-layers.cmd, benchmark-deferred.cmd, benchmark-combined.cmd and benchmark-msaa.cmd scripts work without Python.
exit /b 1
:done
set "status=%errorlevel%"
exit /b %status%

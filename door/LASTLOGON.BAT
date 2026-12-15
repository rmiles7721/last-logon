@echo off
rem Last Logon (OpenDoors port of kreuzhofer/last-logon, MIT). Native DOOR32 door.
rem Menu: D3 c:\mystic\doors\lastlogon\lastlogon.bat %P        (80+ column callers)
rem       D3 c:\mystic\doors\lastlogon\lastlogon.bat %P 40     (ACS !x80: 40-column callers)
rem Without a size the door asks the terminal (ESC[6n), else uses 80x25.
cd /d %~dp0
set LLCOLS=
if not "%2"=="" set LLCOLS=-COLS %2
lastlogon.exe -D %1door32.sys %LLCOLS%

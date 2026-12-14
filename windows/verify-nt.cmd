@echo off
setlocal
pushd "%~dp0" || exit /b 1
if not exist nuclearthrone.exe goto missing
if not exist version.dll goto missing
if not exist "mods\trik mode.mod.gml" goto missing
if exist nt_fastcol.log (
    ren nt_fastcol.log "nt_fastcol-previous-%RANDOM%-%RANDOM%.log"
    if errorlevel 1 goto locked
)
set "NT_FASTCOL_LOG=1"
set "NT_FASTCOL_DUMP_ADDRS=1"
set "NT_FASTCOL_VERIFY=1"
set "NT_FASTCOL_NO_REBUILD=0"
echo Enter /loadmod trik mode.mod.gml in chat at character select.
echo Close the game normally to see the verification summary.
start "" /wait ".\nuclearthrone.exe"
set "game_exit=%ERRORLEVEL%"
if not exist nt_fastcol.log goto nolog
findstr /c:"Portable Active" nt_fastcol.log
if errorlevel 1 goto nolog
if not "%game_exit%"=="0" goto crashed
findstr /c:"VERIFY MISMATCH" nt_fastcol.log >nul
if errorlevel 2 goto nolog
if not errorlevel 1 goto mismatch
for %%F in (Verify=1 FastGrid=1 FastBBox=1 NoRebuild=0) do (
    findstr /c:"%%F" nt_fastcol.log >nul
    if errorlevel 1 goto inactive
)
echo No mismatch was logged by the sampled checks. Review gameplay separately.
popd
pause
exit /b 0

:missing
echo Place verify-nt.cmd beside nuclearthrone.exe with version.dll and mods\trik mode.mod.gml.
goto fail
:locked
echo Cannot archive the previous log. Close the game and check write access.
goto fail
:nolog
echo No activation log. Check the /loadmod command, version.dll and write access.
goto fail
:crashed
echo Game exited with code %game_exit%. Save nt_fastcol.log for investigation.
goto fail
:mismatch
echo A verification mismatch was found. Save nt_fastcol.log and reproduction steps.
goto fail
:inactive
echo A required test setting was inactive. Review the startup line in nt_fastcol.log.
:fail
popd
pause
exit /b 1

@echo off
chcp 65001 >nul
setlocal
set "DEST=%LOCALAPPDATA%\Programs\TermChat"
echo Installation dans "%DEST%"
if not exist "%DEST%" mkdir "%DEST%"
if exist "%DEST%\mj.exe" "%DEST%\mj.exe" --stop >nul 2>&1
"%SystemRoot%\System32\timeout.exe" /t 2 /nobreak >nul
copy /y "%~dp0*.exe" "%DEST%\" >nul || goto erreur
copy /y "%~dp0*.dll" "%DEST%\" >nul || goto erreur
copy /y "%~dp0LICENSE-llama.cpp.txt" "%DEST%\" >nul
powershell -NoProfile -Command "$d=$env:DEST; $p=[Environment]::GetEnvironmentVariable('Path','User'); if(($p -split ';') -notcontains $d){[Environment]::SetEnvironmentVariable('Path',(($p.TrimEnd(';'))+';'+$d).TrimStart(';'),'User')}" || goto erreur
echo.
echo Installation terminée. Ouvrez une NOUVELLE invite de commandes puis tapez : mj --config
pause
exit /b 0
:erreur
echo Échec de l'installation.
pause
exit /b 1

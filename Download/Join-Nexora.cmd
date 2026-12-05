@echo off
rem Joins the 11 downloaded parts into Nexora.zip, checks it and unpacks Nexora.exe next to them.
rem Needs only what comes with Windows 10 and 11.
setlocal
cd /d "%~dp0"
set "ZIPHASH=575bc43558bfb44031b5a0bf47aa021bfd61d8239e0d98aea240c54413c5631c"
set "MISSING="
for %%i in (001 002 003 004 005 006 007 008 009 010 011) do if not exist "Nexora.zip.%%i" (set "MISSING=1" & echo Missing: Nexora.zip.%%i)
if defined MISSING (
  echo.
  echo Download all 11 parts into this folder, then start this file again.
  goto :end
)
echo Joining the 11 parts into Nexora.zip ...
copy /b /y Nexora.zip.001+Nexora.zip.002+Nexora.zip.003+Nexora.zip.004+Nexora.zip.005+Nexora.zip.006+Nexora.zip.007+Nexora.zip.008+Nexora.zip.009+Nexora.zip.010+Nexora.zip.011 Nexora.zip >nul
if errorlevel 1 (
  echo Joining failed. Is there about 3 GB of free disk space?
  goto :end
)
echo Checking it ...
certutil -hashfile Nexora.zip SHA256 | findstr /i "%ZIPHASH%" >nul
if errorlevel 1 (
  del Nexora.zip
  echo One of the parts is damaged or did not download completely.
  echo Compare the parts with SHA256SUMS.txt, for example: certutil -hashfile Nexora.zip.003 SHA256
  echo Download the wrong part again, then start this file again.
  goto :end
)
echo Unpacking Nexora.exe ...
tar -xf Nexora.zip
if errorlevel 1 powershell -NoProfile -Command "Expand-Archive -Force -LiteralPath 'Nexora.zip' -DestinationPath '.'"
if not exist Nexora.exe (
  echo Unpacking failed. Open Nexora.zip in Explorer and copy Nexora.exe out of it.
  goto :end
)
del Nexora.zip
echo.
echo Done: Nexora.exe is in this folder. Double-click it to play.
echo You can delete the Nexora.zip.001 - .011 parts now.
:end
echo.
if not defined NEXORA_NO_PAUSE pause

@echo off
rem Double-click to play Nexora. Starts the voice service (and the webcam tracker when a webcam
rem is connected) in the background, then the game; closing the game stops them again.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0Scripts\play_nexora.ps1" %*
if errorlevel 1 pause

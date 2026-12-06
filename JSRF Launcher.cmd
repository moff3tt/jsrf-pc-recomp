@echo off
rem Opens the settings launcher (launcher.ps1); PLAY saves jsrf.ini and starts the game.
start "" powershell -NoProfile -STA -ExecutionPolicy Bypass -WindowStyle Hidden -File "%~dp0launcher.ps1"

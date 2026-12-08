@echo off
rem Opens the Test Desk (tools\test_desk.ps1): record, run and export test cases.
start "" powershell -NoProfile -STA -ExecutionPolicy Bypass -WindowStyle Hidden -File "%~dp0tools\test_desk.ps1"

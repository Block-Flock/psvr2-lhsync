@echo off
if not exist "%~dp0scripts\app.ps1" (
  echo Some files are missing. Unpack the whole zip first: right-click it, "Extract All".
  echo Then open "PSVR2 LHsync" in the new folder.
  pause
  exit /b 1
)
start "" /min powershell -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File "%~dp0scripts\app.ps1"

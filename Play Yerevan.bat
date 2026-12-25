@echo off
rem Starts the game straight away, without the Unreal editor. Window, resolution and graphics are set in the game: Settings.
start "" "%USERPROFILE%\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe" "%~dp0YerevanDrift.uproject" /Game/Yerevan/Lvl_Yerevan -game

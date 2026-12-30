@echo off
rem Launch MutinyUE directly into the RL spectate match (red policy vs blue policy).
rem Default match: Flagship 10v10 (all demos use 10v10).
rem Override with:
rem   set MUTINY_RL_MAP=0   (0=Docks 1=Archipelago 2=Flagship)
rem   set MUTINY_RL_TEAM=5  (team size)
rem   set UE_EDITOR=D:\path\to\UnrealEditor.exe
setlocal
if "%UE_EDITOR%"=="" set UE_EDITOR=D:\Softwares\UE_4_27\UE_5.9\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe
set MUTINY_RL_SPECTATE=1
if "%MUTINY_RL_MAP%"=="" set MUTINY_RL_MAP=2
if "%MUTINY_RL_TEAM%"=="" set MUTINY_RL_TEAM=10
start "" "%UE_EDITOR%" "%~dp0..\..\MutinyUE.uproject" -game -windowed -ResX=1280 -ResY=720 -nosplash -NoSound
endlocal

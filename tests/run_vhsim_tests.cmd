@echo off
setlocal enabledelayedexpansion

set "VHSIM=d:\VItch\build\vhsim\vhsim.exe"
set "ASI=d:\VItch\build\Release\VItch.asi"

if not exist "%VHSIM%" (
    echo ERROR: vhsim.exe not found at %VHSIM%
    exit /b 2
)
if not exist "%ASI%" (
    echo ERROR: VItch.asi not found at %ASI%
    exit /b 2
)

echo === Test 1: Load, startup banner, menu registration, hash self-check ===
"%VHSIM%" "%ASI%" ^
  --expect "toast: VItch v0.3.5 loaded" ^
  --expect "menu: page 1 \"VItch\"" ^
  --expect "menu: item \"VItch/Open VItch (F6)\"" ^
  --expect-not "WARNING: hash self-check mismatch"
if errorlevel 1 exit /b 1

echo === Test 2: Open Deck (F6) + Enter Player + Activate Heal (Enter) ===
"%VHSIM%" "%ASI%" ^
  --result PLAYER_PED_ID=7 ^
  --result GET_ENTITY_MAX_HEALTH=250 ^
  --key F6 ^
  --key 0x0D ^
  --key 0x0D ^
  --ticks 2 ^
  --expect "called inputOwnerPush" ^
  --expect "native ENTITY::SET_ENTITY_HEALTH(7, 0, 250," ^
  --expect "toast: VItch: health & stamina restored"
if errorlevel 1 exit /b 1

echo === Test 3: Panic / Sanitize Clean State (F8) ===
"%VHSIM%" "%ASI%" ^
  --result PLAYER_PED_ID=7 ^
  --result DOES_ENTITY_EXIST=1 ^
  --key F8 ^
  --ticks 2 ^
  --expect "native ENTITY::SET_ENTITY_INVINCIBLE(7, 0, 0)" ^
  --expect "native ENTITY::SET_ENTITY_VISIBLE(7, 0, 1)" ^
  --expect "called pedBoneTransformClear" ^
  --expect "called cameraViewModeSet" ^
  --expect "called timecycleVarClear" ^
  --expect "native MISC::SET_TIME_SCALE(" ^
  --expect "toast: VItch: all cheats cleared"
if errorlevel 1 exit /b 1

echo === Test 4: Command Palette (F5) + Close (Esc) + Zero Blur/Present ===
"%VHSIM%" "%ASI%" ^
  --key F5 ^
  --ticks 2 ^
  --key 0x1B ^
  --ticks 2 ^
  --expect "called inputOwnerPush" ^
  --expect "called drawTextFont" ^
  --expect-not "called drawBlur" ^
  --expect-not "called presentRegister" ^
  --expect "called eventEmit"
if errorlevel 1 exit /b 1

echo === Test 5: Categorized Vehicle Spawn (F6 -> Down -> Enter -> Enter -> Enter -> Enter) ===
"%VHSIM%" "%ASI%" ^
  --result PLAYER_PED_ID=7 ^
  --key F6 ^
  --key 0x28 ^
  --key 0x0D ^
  --key 0x0D ^
  --key 0x0D ^
  --key 0x0D ^
  --ticks 3 ^
  --expect "called spawnVehicle"
if errorlevel 1 exit /b 1

echo === Test 6: WASD Pass-Through Block + Clean Recording Mode (F9) ===
"%VHSIM%" "%ASI%" ^
  --key F6 ^
  --ticks 1 ^
  --key F9 ^
  --ticks 2 ^
  --expect "called blockGameKey" ^
  --expect "called eventEmit" ^
  --expect-not "called presentRegister"
if errorlevel 1 exit /b 1

echo ALL VHSIM TESTS PASSED!
exit /b 0

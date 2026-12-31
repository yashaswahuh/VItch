$ErrorActionPreference = 'Stop'

$RepoRoot = Split-Path -Parent $PSScriptRoot
$vhsim = Join-Path $RepoRoot 'build\vhsim\vhsim.exe'
$asi = Join-Path $RepoRoot 'build\Release\VItch.asi'

if (-not (Test-Path $vhsim)) { throw "Missing vhsim.exe at $vhsim" }
if (-not (Test-Path $asi)) { throw "Missing VItch.asi at $asi" }

function Run-VhTest([string]$Name, [string]$ArgList) {
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $vhsim
    $psi.Arguments = "`"$asi`" $ArgList"
    $psi.WorkingDirectory = $RepoRoot
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $true
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $p = [System.Diagnostics.Process]::Start($psi)
    $out = $p.StandardOutput.ReadToEnd()
    $err = $p.StandardError.ReadToEnd()
    $p.WaitForExit()
    if ($p.ExitCode -ne 0) {
        Write-Output "FAIL [$Name] (exit $($p.ExitCode))"
        if ($out) { Write-Output $out }
        if ($err) { Write-Output $err }
        throw "Test failed: $Name"
    }
    Write-Output "PASS [$Name]"
}

Run-VhTest "1. Load v0.5.1, brand logo, hash self-check & pauseRowAdd" '--expect "toast: VItch v0.5.1 loaded" --expect "menu: page 1 \"VItch\"" --expect "menu: item \"VItch/Open VItch (F6)\"" --expect "called pauseRowAdd" --expect-not "WARNING: hash self-check mismatch"'
Run-VhTest "2. Open Deck + Heal + Toggle Left/Right (no bad_function_call)" '--result PLAYER_PED_ID=7 --result GET_ENTITY_MAX_HEALTH=250 --key F6 --key 0x0D --key 0x0D --key 0x28 --key 0x27 --key 0x25 --ticks 2 --expect "called inputOwnerPush" --expect "native ENTITY::SET_ENTITY_HEALTH(7, 0, 250," --expect "toast: VItch: health & stamina restored" --expect-not "recovered from exception"'
Run-VhTest "3. Panic / Sanitize (F8) + MaxWanted restore" '--result PLAYER_PED_ID=7 --result DOES_ENTITY_EXIST=1 --key F8 --ticks 2 --expect "native ENTITY::SET_ENTITY_INVINCIBLE(7, 0, 0)" --expect "native ENTITY::SET_ENTITY_VISIBLE(7, 0, 1)" --expect "native PLAYER::SET_MAX_WANTED_LEVEL(5)" --expect "called pedBoneTransformClear" --expect "called cameraViewModeSet" --expect "called timecycleVarClear" --expect "native MISC::SET_TIME_SCALE(" --expect "toast: VItch: all cheats cleared"'
Run-VhTest "4. Command Palette (F5), Clip & Zero Blur/Present" '--key F5 --ticks 2 --key 0x1B --ticks 2 --expect "called inputOwnerPush" --expect "called clipBegin" --expect "called getTextWidthFont" --expect "called menuRegistryVersion" --expect-not "called drawBlur" --expect-not "called presentRegister" --expect "called eventEmit"'
Run-VhTest "5. Categorized Vehicle Spawn" '--result PLAYER_PED_ID=7 --key F6 --key 0x28 --key 0x0D --key 0x0D --key 0x0D --key 0x0D --ticks 3 --expect "called spawnVehicle"'
Run-VhTest "6. WASD Block + Clean Recording (F9)" '--key F6 --ticks 1 --key F9 --ticks 2 --expect "called blockGameKey" --expect "called eventEmit" --expect-not "called presentRegister"'
Run-VhTest "7. Persistent Garage Save" '--result PLAYER_PED_ID=7 --result GET_VEHICLE_PED_IS_USING=99 --result DOES_ENTITY_EXIST=1 --result GET_ENTITY_MODEL=12345 --key F6 --key 0x28 --key 0x0D --key 0x28 --key 0x0D --key 0x0D --ticks 2 --expect "called getVehicleParts"'
Run-VhTest "8. Arsenal Loadout Preset + F8 Cleanup" '--result PLAYER_PED_ID=7 --result DOES_ENTITY_EXIST=1 --key F6 --key 0x28 --key 0x28 --key 0x0D --key 0x28 --key 0x0D --key 0x28 --key 0x0D --ticks 3 --key F8 --ticks 2 --expect "called giveWeapon" --expect "called weaponStatClear" --expect "toast: VItch: all cheats cleared"'
Run-VhTest "9. Escort Convoy Spawn + F8 Cleanup" '--result PLAYER_PED_ID=7 --result DOES_ENTITY_EXIST=1 --key F6 --key 0x28 --key 0x28 --key 0x28 --key 0x28 --key 0x28 --key 0x28 --key 0x28 --key 0x0D --key 0x28 --key 0x0D --ticks 3 --key F8 --ticks 2 --expect "called spawnVehicle" --expect "toast: VItch: all cheats cleared"'
Run-VhTest "10a. Zero-Idle-Cost (No worldGetNear/menuRegistry/getTextWidth)" '--result PLAYER_PED_ID=7 --result DOES_ENTITY_EXIST=1 --ticks 10 --expect-not "called worldGetNear" --expect-not "called menuRegistryVersion" --expect-not "called getTextWidthFont" --expect-not "called drawBlur" --expect-not "called presentRegister"'
Run-VhTest "10b. Bounded Sandbox Black Hole Active + F8 Revert" '--result PLAYER_PED_ID=7 --result DOES_ENTITY_EXIST=1 --key F6 --key 0x28 --key 0x28 --key 0x28 --key 0x0D --key 0x28 --key 0x28 --key 0x28 --key 0x28 --key 0x28 --key 0x28 --key 0x0D --key 0x0D --ticks 6 --key F8 --ticks 2 --expect "called worldGetNear" --expect "toast: VItch: all cheats cleared"'
Run-VhTest "11. Spooner Prop Spawn + F8 Cleanup" '--result PLAYER_PED_ID=7 --result DOES_ENTITY_EXIST=1 --key F6 --key 0x28 --key 0x28 --key 0x28 --key 0x28 --key 0x28 --key 0x0D --key 0x28 --key 0x0D --key 0x0D --ticks 3 --key F8 --ticks 2 --expect "called spawnObject" --expect "toast: VItch: all cheats cleared"'
Run-VhTest "12. Director Pose Studio (pedBonesSet) + F8 Clear" '--result PLAYER_PED_ID=7 --result DOES_ENTITY_EXIST=1 --key F6 --key 0x28 --key 0x28 --key 0x28 --key 0x28 --key 0x28 --key 0x28 --key 0x0D --key 0x28 --key 0x0D --key 0x28 --key 0x28 --key 0x0D --ticks 2 --key F8 --ticks 2 --expect "called pedBonesSet" --expect "called pedBoneRotationClear" --expect "called pedBoneTransformClear" --expect "toast: VItch: all cheats cleared"'
Run-VhTest "13. Native ViceHook Mod Host (Tab 8)" '--key F6 --key 0x26 --key 0x26 --key 0x0D --ticks 2 --expect "called menuRegistryVersion" --expect "called menuPageList" --expect-not "called drawBlur" --expect-not "called presentRegister"'
Run-VhTest "14. Android Companion Pairing Code (Settings)" '--key F6 --key 0x26 --key 0x0D --key 0x28 --key 0x28 --key 0x28 --key 0x28 --key 0x28 --key 0x28 --key 0x28 --key 0x28 --key 0x28 --key 0x28 --key 0x28 --key 0x28 --key 0x28 --key 0x28 --key 0x28 --key 0x28 --key 0x0D --key 0x28 --key 0x0D --ticks 3 --expect "toast: VItch Phone Pair Code:"'

Write-Output "ALL 15 VHSIM V0.5.1 TESTS PASSED!"

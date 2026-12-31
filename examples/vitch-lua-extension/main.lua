-- VItch Starter Lua 5.4 Extension
-- Drop this folder under mods\scripts\vitch-starter\ (requires ViceLua.asi).
-- It registers custom actions into VItch's F5 / Ctrl+K Command Palette with zero C++ compiling.

local function register_commands()
    vh.emit("vitch:register_cmd", {
        id = "starter.golden_banshee",
        label = "Starter: Spawn Banshee + Clean Repair",
        category = "STARTER",
        event = "vitch_starter:golden_banshee",
        payload = "{}"
    })
    vh.emit("vitch:register_cmd", {
        id = "starter.safe_checkpoint",
        label = "Starter: Clean State + Backup Saves",
        category = "STARTER",
        event = "vitch_starter:safe_checkpoint",
        payload = "{}"
    })
end

vh.on("vitch_starter:golden_banshee", function()
    vh.emit("vitch:exec", { action = "spawn", arg = "banshee" })
end)

vh.on("vitch_starter:safe_checkpoint", function()
    vh.emit("vitch:exec", { action = "sanitize" })
    vh.emit("vitch:exec", { action = "backup_saves" })
end)

vh.on("vitch:state", function()
    register_commands()
end)

register_commands()
vh.notify("VItch Starter Lua extension registered in F5 Palette")

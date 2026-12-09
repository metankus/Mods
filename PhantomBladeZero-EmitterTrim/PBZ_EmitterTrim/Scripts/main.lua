-- PBZ Emitter Trim (UE4SS Lua mod for Phantom Blade Zero)
-- Turns off only the expensive parts (emitters) of chosen Niagara effects. The rest of each effect stays visible,
-- unlike hiding the whole effect.
-- F6 toggles the trims on/off (A/B check with the Steam/Adrenalin FPS counter). Log: ue4ss\UE4SS.log, lines "[PBZ_EmitterTrim]".

-- Effect (Niagara system asset name) = list of emitter names to turn off.
-- To find names: the F7 key of PBZ_SteamVFXFix logs the effects around you.
local trims = {
    -- Golden dust cloud at the cracked statue (Xigu). Measured on an RX 6900 XT, 3440x1440, FSR Quality:
    -- vanilla 41-46 FPS, light beams off 60-65, dust off 54-57. Sparks and the glowing crack cost nothing and stay.
    NS_Xigu_Statue_Fissure = { "NE_LightBeam", "NE_Smoke_Normal" },
}

local SWEEP_MS = 1000
local enabled = true
local logged = {}

local function SystemTrim(comp)
    if not comp:IsValid() then return nil end
    local asset = comp.Asset
    if not asset or not asset:IsValid() then return nil end
    local name = asset:GetFName():ToString()
    return trims[name], name
end

local function Apply(state)
    ExecuteInGameThread(function()
        local comps = FindAllOf("NiagaraComponent")
        if not comps then return end
        for _, comp in ipairs(comps) do
            local list, name = SystemTrim(comp)
            if list then
                for _, emitter in ipairs(list) do
                    pcall(function() comp:SetEmitterEnable(FName(emitter), not state) end)
                end
                if state and not logged[name] then
                    logged[name] = true
                    print(string.format("[PBZ_EmitterTrim] %s: turned off %s\n", name, table.concat(list, ", ")))
                end
            end
        end
    end)
end

LoopAsync(SWEEP_MS, function()
    if enabled then Apply(true) end
    return false
end)

RegisterKeyBind(Key.F6, {}, function()
    enabled = not enabled
    print(string.format("[PBZ_EmitterTrim] trims %s\n", enabled and "ON" or "OFF (vanilla effects)"))
    Apply(enabled)
end)

print("[PBZ_EmitterTrim] loaded, F6 toggles\n")

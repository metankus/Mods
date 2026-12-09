-- Afterimage Difficulty - damage multipliers.
-- Loaded into the game's Lua state by xinput1_3.dll (see README). Settings come from
-- AfterimageDifficulty.ini through the __AIDIFF_CFG table.
--
-- The game computes every hit in PropertyCalculate.CalcWithExpr. This script wraps four of
-- its local steps (found by upvalue name, nothing is copied from the game except the
-- 10-line ConstantExpression):
--   DefaultExpression -> _calculate_final_result          (weapon, skill, enemy attacks)
--   BodyHitExpression -> _calculate_final_bodyhit_result  (touching an enemy)
--   AbsoluteExpression                                    (% of max HP, e.g. hazards)
--   ConstantExpression                                    (fixed-value hits)
-- The multiplier is applied to the hit's damage before the game's own damage events
-- (counters, boss phase checks, "damage fixed to 1" effects) and before its Normal-mode
-- multipliers and rounding, so all of those keep working on the scaled value.
-- With Debug=1 in the ini every hit and every change of the player's HP is logged.

local CFG, LOG = __AIDIFF_CFG, __AIDIFF_LOG
local function num(v, def)
  v = tonumber(v)
  if v == nil or v ~= v or v < 0 or v > 100 then return def end
  return v
end
local DEALT = num(CFG.DamageDealt, 1)
local TAKEN = num(CFG.DamageTaken, 1)
local HAZARD = num(CFG.HazardDamageTaken, -1)
if HAZARD < 0 then HAZARD = TAKEN end
local DEBUG = CFG.Debug and true or false

local function log(...)
  if not CFG.Log then return end
  local t = {}
  for i = 1, select('#', ...) do t[#t + 1] = tostring((select(i, ...))) end
  LOG(table.concat(t, ' '))
end

local GU, CU                -- GameplayUtil, ClassUtil (game globals)
local C_Projectiles, C_PlayerPet, C_PlayerCopy

local function call1(f, a, b)
  if type(f) ~= 'function' then return nil end
  local ok, r = pcall(f, a, b)
  if ok then return r end
  return nil
end

local function valid(a)
  if a == nil then return false end
  if CU and CU.IsValid then return call1(CU.IsValid, a) and true or false end
  return true
end

local function isA(a, cls)
  if cls == nil then return false end
  local ok, r = pcall(function() return a:IsA(cls) end)
  return ok and r and true or false
end

local function isPlayer(a)
  if not valid(a) then return false end
  return (call1(GU.IsPlayer, a) or call1(GU.IsPlayer42, a) or call1(GU.IsPlayerKasa, a)) and true or false
end

local function isEnemy(a)
  return valid(a) and call1(GU.IsEnemy, a) and true or false
end

-- Same instigator rules as the game's _calculate_default_expression: a projectile counts as
-- its launcher, a pet as the actor it follows, a player copy as its launcher.
local function resolve(inst)
  for _ = 1, 4 do
    if not valid(inst) then return inst end
    local nextInst
    if isA(inst, C_Projectiles) or isA(inst, C_PlayerCopy) then
      local ok, l = pcall(function() return inst.Launcher end)
      nextInst = ok and l or nil
    elseif isA(inst, C_PlayerPet) then
      local ok, l = pcall(function() return inst.FollowingTarget end)
      nextInst = ok and l or nil
    end
    if nextInst == nil or nextInst == inst then return inst end
    inst = nextInst
  end
  return inst
end

-- owner = actor that takes the hit, inst = (resolved) actor that caused it
local function multiplier(owner, inst, taken)
  if isPlayer(owner) then
    if inst ~= nil and inst == owner then return 1 end   -- self damage: unchanged
    return taken
  end
  if isPlayer(inst) and isEnemy(owner) then return DEALT end
  return 1                                                -- objects, pets, enemy vs enemy
end

local function name(a)
  if a == nil then return 'nil' end
  local n = CU and call1(CU.GetObjectUniqueName, a)
  return tostring(n or a)
end

-- The game rounds damage up afterwards (its math.round is a ceiling), so any hit above 0
-- still does at least 1. Hits of exactly 0 (blocked/countered) and exactly 1 ("damage
-- locked to 1" effects) are left alone.
local function scale(d, m)
  if m == 1 or type(d) ~= 'number' or d <= 0 or d == 1 then return d end
  return d * m
end

local function wrapFinal(orig, kind)
  return function(owner, inst, res, ge, ...)
    if type(res) == 'table' then
      local m = multiplier(owner, inst, TAKEN)
      local before = res.Damage
      if m ~= 1 then res.Damage = scale(before, m) end
      if DEBUG then log(kind, name(inst), '->', name(owner), 'x' .. m, before, '->', res.Damage) end
    end
    return orig(owner, inst, res, ge, ...)
  end
end

local function wrapAbsolute(orig)
  return function(owner, inst, ge, pct, ...)
    if type(pct) == 'number' and pct > 0 then
      local m = multiplier(owner, resolve(inst), HAZARD)
      if DEBUG then log('absolute', name(inst), '->', name(owner), 'x' .. m, pct, '->', pct * m) end
      if m ~= 1 then pct = pct * m end
    end
    return orig(owner, inst, ge, pct, ...)
  end
end

local function wrapConstant(orig)
  return function(owner, inst, ge, dmg, ...)
    local m = multiplier(owner, resolve(inst), TAKEN)
    if m == 1 or type(ge) ~= 'table' then
      if DEBUG then log('constant', name(inst), '->', name(owner), 'x1', dmg) end
      return orig(owner, inst, ge, dmg, ...)
    end
    -- the game's ConstantExpression, with the multiplier applied to positive damage
    local TU, SU = TableUtil, SPropUtil
    local id = TU.GetPropTemplEnumByName('prop_status_hp')
    local pre = SU.GetNumberValue(owner, id)
    local d = inst and inst.OverrideDamage
    if d then d = math.round(d) else d = math.round(dmg) end
    local before = d
    if type(d) == 'number' and d > 0 then d = math.round(d * m) end
    if DEBUG then log('constant', name(inst), '->', name(owner), 'x' .. m, before, '->', d) end
    local cur = SU.GetNumberValue(owner, id) - d
    SU.SetNumberValue(owner, id, cur)
    ge.SPropDiff.prop_status_hp = cur - pre
  end
end

local function upv(fn, want)
  for i = 1, 255 do
    local n, v = debug.getupvalue(fn, i)
    if n == nil then return nil end
    if n == want then return i, v end
  end
end

-- Debug only: logs every change of the player's HP so hits that bypass the hooks show up.
local lastHp = nil
local function debugWatch()
  local ok, err = pcall(function()
    local W = GU.GetGameInstance()
    local p = W and GU.GetPlayerCharacter(W)
    if not valid(p) then lastHp = nil return end
    local hp = SPropUtil.GetNumberValue(p, TableUtil.GetPropTemplEnumByName('prop_status_hp'))
    if lastHp and hp ~= lastHp then log('player hp', lastHp, '->', hp, '(' .. (hp - lastHp) .. ')') end
    lastHp = hp
  end)
  if not ok then log('debug watch error', err) end
end

local mine = setmetatable({}, {__mode = 'k'})  -- our wrapper functions
local hookedCalc = nil      -- CalcWithExpr closure we patched (re-patch if the module reloads)
local failed = false
local announced = false

function __AIDIFF_INIT()
  if failed then return true end
  local PC = rawget(_G, 'PropertyCalculate')
  GU = rawget(_G, 'GameplayUtil')
  CU = rawget(_G, 'ClassUtil')
  if type(PC) ~= 'table' or type(PC.CalcWithExpr) ~= 'function' or type(GU) ~= 'table' then return false end
  local calc = PC.CalcWithExpr
  if calc == hookedCalc then
    if DEBUG then debugWatch() end
    return true
  end

  local iDef, fDef = upv(calc, 'DefaultExpression')
  local iBody, fBody = upv(calc, 'BodyHitExpression')
  local iAbs, fAbs = upv(calc, 'AbsoluteExpression')
  local iCon, fCon = upv(calc, 'ConstantExpression')
  local iFin, fFin, iFinB, fFinB, fDefCalc, _
  if fDef then iFin, fFin = upv(fDef, '_calculate_final_result'); _, fDefCalc = upv(fDef, '_calculate_default_expression') end
  if fBody then iFinB, fFinB = upv(fBody, '_calculate_final_bodyhit_result') end
  if not (fDef and fBody and fAbs and fCon and fFin and fFinB and fDefCalc) then
    log('ERROR: PropertyCalculate layout not recognised - game version not supported, mod inactive')
    failed = true
    return true
  end
  _, C_Projectiles = upv(fDefCalc, 'C_Projectiles')
  _, C_PlayerPet = upv(fDefCalc, 'C_PlayerPet')
  _, C_PlayerCopy = upv(fDefCalc, 'C_PlayerCopy')

  -- never wrap a function twice (a reloaded module may share these locals)
  local function patch(fn, i, f, make)
    if mine[f] then return end
    local w = make(f)
    mine[w] = true
    debug.setupvalue(fn, i, w)
  end
  patch(fDef, iFin, fFin, function(f) return wrapFinal(f, 'hit') end)
  patch(fBody, iFinB, fFinB, function(f) return wrapFinal(f, 'bodyhit') end)
  patch(calc, iAbs, fAbs, wrapAbsolute)
  patch(calc, iCon, fCon, wrapConstant)
  hookedCalc = calc
  log(string.format('damage hooks installed%s: DamageDealt=%g DamageTaken=%g HazardDamageTaken=%g',
    announced and ' again (module reloaded)' or '', DEALT, TAKEN, HAZARD))
  announced = true
  return true
end

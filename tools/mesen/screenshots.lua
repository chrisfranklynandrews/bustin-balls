-- screenshots.lua - screenshots of the debug ROM in Mesen 2, for promo art
-- and docs. Run it with `make shots` (STAGE=n, BALLS=n, TV=pal):
-- tools/mesen/timing.sh prepends ADDR, STAGE and BALLS, like frame_timing.lua.
--
-- Shots: the loading screen, the pause menu (HELP and PRESTIGE pages), then the field
-- every SHOT_S seconds of play after setup (NEXT STAGE to STAGE, free balls
-- to BALLS, some cash). Each shot is printed as "shot NAME W H" and H lines
-- of RRGGBB hex; tools/mesen/shots2png.py turns them into PNGs.

local SHOT_S, END_S = 2, 50

local function rd(a) return emu.read(a, emu.memType.smsMemory) end
local function rd16(a) return rd(a) + 256 * rd(a + 1) end
local function owned()
  local t = 0
  for i = 0, 3 do t = t + rd16(ADDR.w + ADDR.owned + 2 * i) end
  return t
end
local function stage() return rd16(ADDR.run + ADDR.stage) end

local function shot(name)
  local buf = emu.getScreenBuffer()
  local sz = emu.getScreenSize()
  local w, h = sz.width, sz.height
  print(string.format("shot %s %d %d", name, w, h))
  local row = {}
  for y = 0, h - 1 do
    for x = 0, w - 1 do row[x + 1] = string.format("%06x", buf[y * w + x + 1] & 0xFFFFFF) end
    print(table.concat(row))
  end
end

local pad = {}
local function frames(n) for _ = 1, n do pad = {}; coroutine.yield() end end
local function press(b)
  for _ = 1, 8 do pad = { [b] = true }; coroutine.yield() end
  frames(12)
end
local function hold(b, n)
  for _ = 1, n do pad = { [b] = true }; coroutine.yield() end
  frames(12)
end
-- Menu pages, left to right: PRESTIGE UPGRADES DIAMONDS OPTIONS GLOSSARY
-- HELP DEBUG (they wrap). Every boot opens the menu on HELP. A page opens with the cursor on its first item; the
-- menu reopens on the page it closed on. DEBUG items: AUTO BUY, PROFILER,
-- NEXT STAGE, +10 FREE BALLS, CASH X10, +100 DIAMONDS, +100 PP, ...
-- UPGRADES items: DAMAGE, CASH, HEAD START, STARTING BALLS, CAPACITY, ...
-- Ball capacity is bought up first (9 levels: 50 -> 256), so the panel
-- never shows more balls than the cap.
local script = coroutine.create(function()
  frames(300)                              -- past the loading screen (about 3 s)
  shot("menu-help")                        -- a new game opens on HELP
  press("right"); frames(20)               -- DEBUG
  press("right"); frames(60)               -- PRESTIGE (pages wrap)
  shot("menu-prestige")
  press("left"); frames(30)                -- DEBUG
  for _ = 1, 5 do press("down") end        -- +100 DIAMONDS
  for _ = 1, 3 do press("one") end
  press("down")                            -- +100 PP
  for _ = 1, 17 do press("one") end
  for _ = 1, 4 do press("left"); frames(20) end   -- HELP, GLOSSARY, OPTIONS, DIAMONDS
  for _ = 1, 3 do press("down"); press("one") end -- unlock HVY, PSN, SEK
  frames(30)
  shot("menu-diamonds")
  press("left"); frames(20)                -- UPGRADES
  for _ = 1, 4 do press("down") end        -- CAPACITY
  for _ = 1, 9 do press("one") end
  frames(30)
  shot("menu-upgrades")
  for _ = 1, 5 do press("right"); frames(20) end  -- back to DEBUG
  press("down"); press("down")             -- NEXT STAGE
  while stage() < STAGE do
    local s0 = stage()
    press("one"); frames(30)
    if stage() == s0 then print("NEXT STAGE didn't advance (stage " .. s0 .. ")"); break end
  end
  press("down"); press("down")             -- CASH X10
  for _ = 1, 10 do press("one") end
  press("pause"); frames(60)
  -- the side panel: Down picks the next type, Button 1 held buys BALL+
  for _ = 1, 3 do press("down"); hold("one", 150) end
  press("up"); press("up"); press("up")    -- back to BAS
  -- then free Basic balls past the cap
  press("pause"); frames(60)               -- the menu reopens on DEBUG
  press("down"); press("down"); press("down")     -- +10 FREE BALLS
  while owned() < BALLS do
    local o = owned()
    press("one"); frames(10)
    if owned() <= o then break end
  end
  press("pause"); frames(60)
  local hz = rd(ADDR.tv_pal) == 1 and 50 or 60
  for t = SHOT_S, END_S, SHOT_S do
    frames(SHOT_S * hz)
    shot(string.format("s%03d-b%03d-%02ds", stage(), owned(), t))
  end
  print("done"); emu.exit(0)
  while true do frames(1) end
end)

-- the loading screen, before the main loop runs
local frame = 0
emu.addEventCallback(function()
  frame = frame + 1
  if frame == 120 then shot("loading") end
end, emu.eventType.endFrame)

local started = false
emu.addMemoryCallback(function() started = true end, emu.callbackType.exec, ADDR.wait, ADDR.wait)
emu.addEventCallback(function()
  if not started then return end
  if coroutine.status(script) ~= "dead" then
    local ok, err = coroutine.resume(script)
    if not ok then print("script error: " .. tostring(err)) end
  end
  emu.setInput(pad, 0)
end, emu.eventType.inputPolled)

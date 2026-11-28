-- frame_timing.lua - frame timing of the debug ROM in Mesen 2 (design.md
-- section 4 "Frame timing"). Run it with `make timing` (TV=pal, STAGE=n,
-- BALLS=n):
-- make prepends a table ADDR (from the linker map), STAGE and BALLS, and runs
--   Mesen.exe --testRunner --doNotSaveSettings --sms.region=Ntsc|Pal \
--     build/sms-debug/frame_timing.lua build/sms-debug/bustinballs.sms
-- Mesen's emu.exit doesn't end the process, so make stops it with timeout.
--
-- 1. Plays the pad like a person, in the debug ROM, from a new game: waits
--    for the main loop, opens the menu, goes to DEBUG, NEXT STAGE up to
--    STAGE, free balls up to BALLS owned, some cash, closes the menu. Each
--    step checks RAM and the run stops if a press didn't take.
-- 2. Measures every main-loop pass: CPU cycles (T-states) from the VBlank
--    interrupt that woke it to its next SMS_waitForVBlank call. More than a
--    frame's cycles (NTSC 59,736, PAL 71,364) is an overrun: a dropped frame.
--    The main loop writes section numbers to prof_mark (game.h MK_*), so
--    each pass is split into sections.
-- 3. Prints a report every 30 s of play, 3 minutes in all.

local NAMES = { "vblank (SAT, flash)", "sim other", "world_step", "econ_collect+bank",
                "econ_next_stage", "input", "menu_frame", "panel", "draw_dirty",
                "draw_balls", "tile balls", "savegame_write", "panel_update (HUD)", "rest" }
local ISR = 99                             -- the VBlank interrupt, wherever it lands
NAMES[ISR] = "VBlank interrupt (sound)"
local REPORT_S, END_S = 30, 180

local function rd(a) return emu.read(a, emu.memType.smsMemory) end
local function rd16(a) return rd(a) + 256 * rd(a + 1) end
local function cycles() return emu.getState()["cpu.cycleCount"] end
local function owned()
  local t = 0
  for i = 0, 3 do t = t + rd16(ADDR.w + ADDR.owned + 2 * i) end
  return t
end
local function stage() return rd16(ADDR.run + ADDR.stage) end

-- pad script, run as a coroutine from the input-polled event
local pad = {}
local function frames(n) for _ = 1, n do pad = {}; coroutine.yield() end end
local function press(b)
  for _ = 1, 8 do pad = { [b] = true }; coroutine.yield() end   -- long enough for a busy pass
  frames(12)
end
local playing, setup_msg = false, nil
local function fail(msg)
  print("setup failed: " .. msg .. string.format(" (stage %d, owned %d)", stage(), owned()))
  print("done"); emu.exit(1)
  while true do frames(1) end
end
local script = coroutine.create(function()
  frames(300)                              -- past the loading screen (about 3 s)
  -- every boot opens the menu on HELP (menu_open_help)
  press("right"); frames(60)               -- HELP -> DEBUG
  press("down"); press("down")             -- AUTO BUY, PROFILER, NEXT STAGE
  -- NEXT STAGE up to STAGE: each press loads a stage (up to ~1M cycles)
  while stage() < STAGE do
    local s0 = stage()
    press("one"); frames(30)
    if stage() ~= s0 + 1 then fail("NEXT STAGE didn't advance the stage") end
  end
  press("down")                            -- +10 FREE BALLS
  while owned() < BALLS do
    local o = owned()
    press("one"); frames(10)
    if owned() <= o then fail("+10 FREE BALLS didn't add balls") end
  end
  press("down")                            -- CASH X10
  for _ = 1, 6 do press("one") end
  press("pause"); frames(60)
  setup_msg = string.format("setup: stage %d, owned %d, real %d", stage(), owned(), rd(ADDR.w + ADDR.nballs))
  playing = true
  while true do frames(1) end
end)

local started = false
emu.addEventCallback(function()
  if not started then return end
  if coroutine.status(script) ~= "dead" then
    local ok, err = coroutine.resume(script)
    if not ok then print("script error: " .. tostring(err)) end
  end
  emu.setInput(pad, 0)
end, emu.eventType.inputPolled)

-- measurement
local budget
local wake, waiting = nil, false
local sec, sec_t, pass_sec = nil, nil, {}
local isr_ret, isr_t, isr_cb = nil, nil, nil   -- the interrupt being timed (below)
local st

local function reset()
  st = { n = 0, max = 0, over = 0, b = { 0, 0, 0, 0, 0 }, tot = {}, smax = {}, worst = {} }
end
reset()

local function switch(new)
  if isr_cb and not isr_t then emu.removeMemoryCallback(isr_cb, emu.callbackType.exec, isr_ret, isr_ret); isr_cb = nil end
  local t = cycles()
  if sec then pass_sec[sec] = (pass_sec[sec] or 0) + (t - sec_t) end
  sec, sec_t = new, t
end

-- The interrupt runs inside whatever section is current when it lands (an
-- overrunning pass): time it from 0x38 back to the interrupted address and
-- charge it to its own section.
emu.addMemoryCallback(function()
  local t = cycles()
  if waiting then wake = t; waiting = false; return end    -- woke the loop: not in a pass
  if not (playing and sec) then return end
  local st_ = emu.getState()
  isr_ret = emu.read(st_["cpu.sp"], emu.memType.smsMemory) + 256 * emu.read(st_["cpu.sp"] + 1, emu.memType.smsMemory)
  isr_t = t
  isr_cb = emu.addMemoryCallback(function()
    if isr_t then
      local d = cycles() - isr_t
      pass_sec[ISR] = (pass_sec[ISR] or 0) + d
      sec_t = sec_t + d                    -- not the interrupted section's time
      isr_t = nil
    end
  end, emu.callbackType.exec, isr_ret, isr_ret)
end, emu.callbackType.exec, 0x0038, 0x0038)

emu.addMemoryCallback(function(address, value)
  if playing then switch(value) end
end, emu.callbackType.write, ADDR.prof_mark, ADDR.prof_mark)

emu.addMemoryCallback(function()
  started = true
  if playing and wake then
    switch(nil)
    local c = cycles() - wake
    st.n = st.n + 1
    if c > st.max then st.max = c end
    local p = c / budget
    local k = p < 0.5 and 1 or p < 0.75 and 2 or p < 0.9 and 3 or p <= 1 and 4 or 5
    st.b[k] = st.b[k] + 1
    if p > 1 then st.over = st.over + 1 end
    for s, v in pairs(pass_sec) do
      st.tot[s] = (st.tot[s] or 0) + v
      if v > (st.smax[s] or 0) then st.smax[s] = v end
    end
    if c > budget then
      local top, topv = nil, 0
      for s, v in pairs(pass_sec) do if v > topv then top, topv = s, v end end
      st.worst[#st.worst + 1] = { c = c, stage = stage(), top = top, topv = topv }
    end
  end
  pass_sec = {}
  sec = nil
  waiting = true
end, emu.callbackType.exec, ADDR.wait, ADDR.wait)

local play_frames, tv = 0, nil
emu.addEventCallback(function()
  if not playing then return end
  if not budget then
    tv = rd(ADDR.tv_pal) == 1 and "PAL" or "NTSC"
    budget = tv == "PAL" and 228 * 313 or 228 * 262
    print(string.format("%s, budget %d cycles a frame; %s", tv, budget, setup_msg))
    reset()
  end
  play_frames = play_frames + 1
  local hz = tv == "PAL" and 50 or 60
  if play_frames % (REPORT_S * hz) ~= 0 then return end
  local t1 = play_frames // hz
  print(string.format("\n%d-%d s: %d passes (%.1f a second), longest %d cycles = %d%% of a frame, %d overran (%d%%)",
    t1 - REPORT_S, t1, st.n, st.n / REPORT_S, st.max, 100 * st.max // budget, st.over, 100 * st.over // math.max(st.n, 1)))
  print(string.format("  passes by %% of a frame: <50: %d  50-75: %d  75-90: %d  90-100: %d  >100: %d",
    st.b[1], st.b[2], st.b[3], st.b[4], st.b[5]))
  local ks = {}
  for s in pairs(st.tot) do ks[#ks + 1] = s end
  table.sort(ks, function(a, b) return st.tot[a] > st.tot[b] end)
  for _, s in ipairs(ks) do
    print(string.format("  %-22s avg %6d  max %8d", NAMES[s] or ("mark " .. s), st.tot[s] // math.max(st.n, 1), st.smax[s]))
  end
  table.sort(st.worst, function(a, b) return a.c > b.c end)
  for i = 1, math.min(3, #st.worst) do
    local x = st.worst[i]
    print(string.format("  worst %d: %d cycles (%d%%), stage %d, mostly %s (%d)", i, x.c, 100 * x.c // budget,
      x.stage, NAMES[x.top] or "?", x.topv))
  end
  reset()
  if t1 >= END_S then print("\ndone"); emu.exit(0) end
end, emu.eventType.endFrame)

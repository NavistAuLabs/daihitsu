-- hitsu: type through the daihitsu USB dongle.
-- Load from init.lua with: dofile(os.getenv("HOME") .. "/ws/daihitsu/hammerspoon/hitsu.lua")
--
--   ⌃⌥⌘V   type the clipboard
--
-- hitsu.run(argv, label, cwd) runs any command that ends in `hitsu type`, with
-- the LED showing progress. A secret runner that sets HITSU_TYPE (and optionally
-- HITSU_CPS, HITSU_JITTER, HITSU_LAYOUT, HITSU_HOLD) keeps the secret out of
-- Lua, logs and command lines. hitsu.busy is true while one runs.

hitsu = { bin = os.getenv("HOME") .. "/.local/bin/hitsu" }

function hitsu.led(...)
  hs.task.new(hitsu.bin, nil, { "led", ... }):start()
end

-- argv[1] is the program, the rest its arguments. The LED breathes orange while it
-- runs, fades green on success, blinks red on failure.
function hitsu.run(argv, label, cwd)
  if hitsu.busy then return end
  hitsu.busy = true
  hitsu.led("breathe", "orange", "-period", "800", "-brightness", "50")
  -- profiling: with ~/.config/hitsu/profile present, every phase goes to
  -- ~/Library/Logs/hitsu-profile.log, timestamped (names and timings only, never the text);
  -- executables in ~/.config/hitsu/profile.d come first on PATH (e.g. a timing shim)
  local prof = hs.fs.attributes(os.getenv("HOME") .. "/.config/hitsu/profile") ~= nil
  local log = os.getenv("HOME") .. "/Library/Logs/hitsu-profile.log"
  local function plog(msg)
    local f = io.open(log, "a")
    if f then f:write(os.date("%H:%M:%S") .. string.format(".%03d", math.floor(hs.timer.secondsSinceEpoch() * 1000) % 1000) .. " hs: " .. msg .. "\n"); f:close() end
  end
  local watcher
  if prof then
    plog("---- " .. label .. ": triggered, front " .. ((hs.application.frontmostApplication() or {}).name and hs.application.frontmostApplication():name() or "?"))
    watcher = hs.application.watcher.new(function(name, ev)
      if ev == hs.application.watcher.activated then plog("front app now " .. tostring(name)) end
    end):start()
    argv = { "/bin/bash", "-c", 'export SHUHI_DEBUG=1 HITSU_DEBUG=1 PATH="$HOME/.config/hitsu/profile.d:$PATH"; "$@" 2> >(perl -MTime::HiRes=time -MPOSIX=strftime -ne \'$t=time; printf "%s.%03d %s", strftime("%H:%M:%S", localtime $t), ($t*1000)%1000, $_\' >> "$LOG")', "hitsu-profile", table.unpack(argv) }
  end
  local args = { table.unpack(argv, 2) }
  hitsu.task = hs.task.new(argv[1], function(code, _, err)
    if prof then plog("exit " .. code); if watcher then watcher:stop() end end
    hitsu.busy = false
    if code == 0 then
      hitsu.led("fade", "green", "-period", "300", "-brightness", "30")
      hs.timer.doAfter(1.5, function() hitsu.led("idle") end)
    else
      hitsu.led("blink", "red", "-period", "300", "-brightness", "60")
      hs.timer.doAfter(3, function() hitsu.led("idle") end)
      hs.alert.show("hitsu: " .. label .. " failed\n" .. (err or ""):gsub("%s+$", ""), 5)
    end
  end, args)
  if cwd then hitsu.task:setWorkingDirectory(cwd) end
  if prof then
    local env = hitsu.task:environment(); env.LOG = log; hitsu.task:setEnvironment(env)
  end
  hitsu.task:start()
end

function hitsu.typeClipboard()
  local front = hs.application.frontmostApplication()
  hitsu.run({ "/bin/sh", "-c", 'pbpaste | "$0" type -layout us -cps 15 -pid "$1"', hitsu.bin,
    tostring(front and front:pid() or 0) }, "clipboard")
end

hs.hotkey.bind({ "ctrl", "alt", "cmd" }, "v", hitsu.typeClipboard)

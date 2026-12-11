-- Uses the app's standard Edit > Start/Stop Dictation command. Never sends Return.
on run argv
 set operation to item 1 of argv
 tell application "System Events"
  if (count of argv) > 1 then
   set appName to name of first application process whose unix id is (item 2 of argv as integer)
  else
   set appName to name of first application process whose frontmost is true
  end if
  tell application process appName
   set appId to bundle identifier
   set processId to unix id
   set focusRole to "unknown"
   try
    set f to value of attribute "AXFocusedUIElement"
    set focusRole to role of f
   end try
   set startItem to missing value
   set startTop to missing value
   set stopItem to missing value
   repeat with topItem in menu bar items of menu bar 1
    try
     repeat with entry in menu items of menu 1 of topItem
      set itemTitle to name of entry
      if itemTitle is in {"开始听写", "Start Dictation", "开始听写…", "开始听写...", "Start Dictation…", "Start Dictation..."} then
       set startItem to contents of entry
       set startTop to contents of topItem
      end if
      if itemTitle is in {"停止听写", "停止听写…", "Stop Dictation", "Stop Dictation…", "结束听写"} then set stopItem to contents of entry
     end repeat
    end try
   end repeat
   if operation is "probe" then
    if stopItem is not missing value then return "active" & tab & appId & tab & processId & tab & focusRole
    if startItem is missing value then return "unavailable" & tab & appId & tab & processId & tab & focusRole
    if not enabled of startItem then error "focus_agent_input_first" number 1002
    return "ready" & tab & appId & tab & processId & tab & focusRole
   else if operation is "start" then
    if stopItem is not missing value then error "dictation_already_active" number 1003
    if startItem is missing value then error "dictation_menu_missing" number 1001
    if not enabled of startItem then error "focus_agent_input_first" number 1002
    click startTop
    click startItem
    return "started"
   else if operation is "finish" then
    -- The caller verifies native Dictation owns an active input stream first.
    key code 53
    return "finished"
   else if operation is "stop" then
    if stopItem is not missing value then
     click stopItem
     return "stopped"
    end if
    return "already_stopped"
   else
    error "invalid_operation" number 1004
   end if
  end tell
 end tell
end run

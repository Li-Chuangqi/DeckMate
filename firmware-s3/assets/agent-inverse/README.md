# Centered inverse Agent icons

Six existing app marks rendered as centered black glyphs on identical 48×48 white rounded frames. The 36×36 A8 masks preserve proportions; artwork fits within 34px for optical spacing. Frame radius is 10px and foreground/background are #000000/#F3F5F7.

Generate with `swift tools/macos/ExportMonoAgentIcons.swift assets/agent-icons assets/agent-inverse --inverse`, then `python3 tools/generate-agent-icons.py`. LVGL colors the masks and draws the frames; PNG previews show the intended inverse presentation. The previous monochrome assets are preserved in `../agent-icons-mono/`.

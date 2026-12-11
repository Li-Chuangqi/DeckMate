# Monochrome Agent glyphs

The previous 0.5.10 device icons use white foreground glyphs, black background and identical native LVGL rounded frames. Original colored assets remain in `../agent-icons/` as source references.

`tools/macos/ExportMonoAgentIcons.swift assets/agent-icons assets/agent-icons-mono` isolates each existing mark, preserves its silhouette and places it in an antialiased A8 mask: 48×48 with zero inner padding and cover fit for WorkBuddy/Grok Bot; 32×32 for the other four marks. `tools/generate-agent-icons.py` compiles the masks into `main/agent_logos.c`. Color and the 48×48 frame are rendered by LVGL: foreground #F3F5F7, border 2px, corner radius 10px. PNG files preview the complete framed icons.

Six masks use 8,704 bytes; no new runtime image dependency or recognition logic is introduced. The Codex badge's decorative orb glint is excluded while its prompt mark is retained.

# Device application icons

48×48 icons for the private ESP32 display, rendered from locally installed applications by `tools/macos/ExportAgentIcons.swift`. Original applications are unchanged.

- Codex: `/Applications/ChatGPT.app/Contents/Resources/icon-codex-dark-color.png` (Codex-specific icon).
- WorkBuddy, Grok Bot, DSH Desktop, Muse, Claude: NSWorkspace icons for the corresponding app bundles in `/Applications`.

PNG previews and little-endian RGB565 bytes share the same black background. These colored files remain as source references; the current `tools/generate-agent-icons.py` compiles the derived A8 masks from `../agent-inverse/`. Six RGB565 icons use 27,648 bytes, matching the former three ARGB8888 icons, so the roster expansion does not increase the icon storage budget.

0.6.1: the dashboard Codex glyph now matches the knot mark used by the installed `com.openai.codex` app (`electron.icns`). The former `>_` asset above is retained as a legacy source reference. The current pipeline uses `tools/agents/icons-src/openai.svg` for Codex and generates compact masks under `tools/agents/masks`; other 39 glyphs are unchanged.

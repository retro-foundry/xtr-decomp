# XTR native port

- Start from the executable baseline and replace translated routines with C
  using original code and observed game behaviour as the authority. Keep
  hand-lifted routines separate from generated blocks.
- Keep game-specific native code, the build recipe, and playable data here.
  Keep emulator captures and analysis in the parent framework. Maintain
  the shared recompiler and runtime in the framework, not in this branch.
- Do not require imported media for the bundled build. Retain the receipt
  when updating game data. No original ROM or emulator is part of the game.
- Commit verified changes in the native repo first, then update the parent
  submodule pointer. Use `[skip ci]` and keep the local pre-push storage
  check enabled. Preserve saves and the original evidence.

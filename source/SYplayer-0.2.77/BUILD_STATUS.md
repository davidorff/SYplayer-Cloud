# SYplayer 0.2.76 — title-bar maximize toggle and fullscreen title-bar removal

## Purpose

Correct the two title-bar behaviors reported after 0.2.75.

## Implementation

- The center square button now calls the existing `toggleWindowMaximize()`
  operation, exactly like a double-click on the title-bar background.
- Clicking the square button alternates between Windows maximized state and the
  previously saved user-sized window rectangle.
- The full-screen command remains separate (menu/shortcut) and is not bound to
  the square title-bar button.
- Entering fullscreen removes the title bar from the layout and hides it. No
  title-bar native overlay is created or raised over the video.
- The existing bottom playback controls remain a separate native overlay and
  retain their current reveal/hide behavior.
- Exiting fullscreen restores the title bar to its normal layout position.
- Minimizing and restoring while fullscreen keeps the title bar hidden.

## Verification boundary

The GitHub-hosted Windows 2022 workflow runs the 0.2.76 source-contract checks,
MSVC x64 compilation, existing MP4 edit-list regression, packaging, ZIP-content
checks, and SHA-256 verification.

Interactive Windows desktop checks are still required to confirm:
1. square button -> maximized;
2. square button again -> previous user-sized position and dimensions;
3. title-bar double-click produces the same maximize/restore sequence;
4. entering fullscreen hides the complete title bar;
5. leaving fullscreen restores the title bar;
6. bottom playback controls continue to appear at the lower edge on pointer
   movement and hide when the pointer leaves.

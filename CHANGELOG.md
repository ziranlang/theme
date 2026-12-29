# Changelog

## Unreleased

- GTK draws its controls dark in a dark app on a light desktop, and light in the reverse case; this needs the next Ziran.
- A button is as wide as GTK's: its text gets the room that the theme gives a button with a text.
- GTK draws switches, sliders, progress bars and destructive buttons, and tells the size of its switch and the color of a placeholder.
- Text and field sizes fit a window that follows the display's scale, and GTK's ticks are sharp there.
- Apps read the system theme only after it changes, instead of four times a second.
- A changed system theme wakes a sleeping window on Linux and Android.
- `systemMonospaceFont()` tells the desktop's font for terminals and code on Linux.

- Add `accentInk`, a readable accent color for text and icons.

- Pin `host 48b66f11`.

- Draw GTK native appearances into a caller-provided cairo context, so the
  GPU renderer captures them as textures instead of painting X drawables.

- Paint GTK checkbox and radio backgrounds and frames before their marks, keeping
  unchecked outlines and checked colors visible in light and dark themes.

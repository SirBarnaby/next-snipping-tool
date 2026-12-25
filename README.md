# The Next Snipping Tool

A fast snipping tool for Windows 10 that looks like a part of it.

- **Snip** with Win+Shift+S. The picture is on the clipboard right away, and a preview in the corner lets you save it, draw on it, pin it or copy the text in it.
- **Save a series.** Choose a folder, and every snip goes there until you stop. The preview always shows where a snip went, and one click ends the series.
- **Pin** a snip to the screen with Win+Shift+D and keep it in sight while you work.
- **Draw** with pens, arrows, boxes and text, blur what nobody should see, and crop.
- **Record a GIF** with Win+Shift+G, then edit it frame by frame.
- **Hit the exact pixel** with a crosshair, a magnifier, and the position, size and color under the pointer.
- **Like Windows.** One setting leaves out all extras.

Your snips stay on your PC. The app never goes online.

## Install

There is no download yet. `.\Build.ps1` builds the app and its setup file, see [Building and testing](docs/building.md). The app needs 64-bit Windows 10. It installs for you alone, without administrator rights.

While it runs, Win+Shift+S opens it instead of Windows' own snipping tool. To get that one back, turn the shortcut off in the settings or exit the app.

If a program that runs as administrator is in front, Win+Shift+S still opens Windows' own tool. Win+Shift+G and the icon in the notification area work there too.

This is not a Microsoft product.

## More

- [Building and testing](docs/building.md)
- [Working in this repository](AGENTS.md)

# SDL3 Wayland decoration overlay

`vcpkg-configuration.json` registers `ports/` for manifest builds, including
builds configured without CMake presets. The root manifest enables
`sdl3[wayland-libdecor]` on Linux.

The SDL3 port is copied from microsoft/vcpkg at commit
`e0a6b8572cf0ac716fdc11466522cf744e97e0bd` (SDL 3.4.16):
https://github.com/microsoft/vcpkg/tree/e0a6b8572cf0ac716fdc11466522cf744e97e0bd/ports/sdl3

Changes to that port:

- Add the Linux `wayland-libdecor` feature, which also requires `wayland`.
- Map that feature to `SDL_WAYLAND_LIBDECOR` instead of forcing it off.
- Fail with an installation hint if system libdecor development files are absent.
- Increment the local port revision to 1.

Install `libdecor-0-dev` and a runtime decoration plugin such as
`libdecor-0-plugin-1-cairo` on Debian/Ubuntu. Like the pinned port's other
Wayland libraries, libdecor comes from the system. SDL loads it dynamically
with its default shared-dependency settings.

The source archive, checksum, FreeBSD patch, and other port options remain
those of the pinned upstream port. No global vcpkg checkout changes are needed.
When adopting a newer upstream port with `wayland-libdecor` support, remove
this overlay and its configuration after validating the replacement.

The copied port files are covered by vcpkg's MIT license (see LICENSE.txt).

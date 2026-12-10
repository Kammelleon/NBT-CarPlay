# Preparation of a later NBT transfer

Status: NBT transfer and NBT execution NOT approved, NOT carried out.

VM pre-check on 2026-11-05 successful: `20261105T172354Z-66cc61c1`.
Artifact: `build/20261105T172354Z-66cc61c1/hello_nbt`.
ELF32/i386, interpreter `/usr/lib/ldqnx.so.2`, required library `libc.so.3`.
VM execution as UID 100, exit code 0. SHA256 in the associated manifest.
The ELF inspection log is next to it as `elf-inspection.txt`.

Before a transfer there must be a VM build with a matching `manifest.json`:
QNX 6.5.0, gcc_ntox86, ELF32/i386, program output and exit code successful.
In addition, check the ELF interpreter and dependencies with the QNX binutils
of the installed toolchain (readelf/objdump). VM success does not yet prove ABI
compatibility with the vehicle runtime.

After user approval, first determine the NBT address, SSH user, host key,
free space and an existing writable temporary directory. Do not automatically
take over any address from old vehicle logs.
Use a separate SSH configuration and a separate host key entry for the NBT.
The VM script stays fixed to 192.168.56.10.

Copy only `hello_nbt` into a new subdirectory of the confirmed temporary
target path, then compare the checksum. Do not replace runtime libraries
or system files. Do not execute yet.

A subsequent console test needs explicit user approval for
the execution. Vehicle is stationary; a one-time program start without root rights,
where possible. Capture stdout/stderr and exit code. No display takeover,
no autostart and no intervention in HmiMain3D, WalServer or DisplayManagerScreen.
Afterwards remove only the self-created test files, specifically.

Screen/EGL/OpenGL ES as well as a possible Android Auto receiver are separate
later work packages. The bundled libraries do not replace matching headers,
protocol implementation or tests on the original system.

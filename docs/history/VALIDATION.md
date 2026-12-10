# Validation of 2026-11-05

## Checks actually carried out

- Windows reaches QNX over host-only: 192.168.56.1 -> 192.168.56.10.
  Two pings successful, each under 1 ms; MAC 08:00:27:a6:31:e7 matches.
- SSH server: OpenSSH_5.2 QNX_Secure_Shell-20090621-hpn13v6.
- RSA-3072 host key verified on the local VM console.
  SHA256: LrZmBXlAHJWOqKwQmPCQTLIVaEY3wbUAEjnMEDUsOew.
- The host key check stays strict. Options for old algorithms apply
  exclusively to the VM alias. No KEX downgrade required.
- Test of the pinning helper: a wrong fingerprint is rejected without a trust file;
  a matching fingerprint is accepted. Integration with OpenSSH and
  file paths with spaces successful.
- Passwordless SSH key login as nbtbuild successful:
  uid=100(nbtbuild), gid=100(nbtbuild). Group entry is present.
- Probe script confirms QNX 6.5.0/x86 and qcc 4.4.2,gcc_ntox86.
- The build script compiles the C source in the VM, runs it there and fetches
  the artifact back with legacy SCP over the verified SSH connection.
- Output: Hello World from QNX x86!
- Exit code: 0. No root build, no access to display or vehicle services.
- ELF inspection: ELF32, little-endian, Intel 80386, dynamic interpreter
  /usr/lib/ldqnx.so.2, only NEEDED library libc.so.3.
- PowerShell syntax checks and git diff --check successful.

## Artifact

Run ID: 20261105T172354Z-66cc61c1

Windows: build/20261105T172354Z-66cc61c1/hello_nbt (5239 bytes).

VM: /home/nbtbuild/.nbt-build/20261105T172354Z-66cc61c1/hello_nbt.

SHA256:
9B774C03687721B313FA00DF3D83D633193027FEEF34E078E45E7D679E16C84C

Source SHA256:
B9C18C82D312A223E36B1CBD84442F2D65CCCC5BE732957242EEFEE112685344

manifest.json, vm-test.txt and elf-inspection.txt are next to the artifact.
Build outputs and the local SSH configuration are excluded from Git.

## Limits of the evidence

No SSH access, no transfer and no execution on the BMW NBT.
VM success does not yet prove runtime compatibility with the head unit.
The transfer plan is in NBT-TRANSFER.md; a vehicle test still needs
separate user approval.

The QNX IP was set at runtime and sshd started manually. No
boot profiles were changed. After a VM restart both steps
may be required again at the console.
## Windows PowerShell launcher

Re-check: 20261105T173241Z-214504aa.
`build.cmd` starts the script with process-local RemoteSigned. The real build,
VM test and artifact download ran through with exit code 0. The .NET SHA256 values
in the manifest were independently compared with Get-FileHash in PowerShell 7.
After the test the Windows PowerShell default policy was still Restricted,
and all stored policy scope values were unchanged Undefined.
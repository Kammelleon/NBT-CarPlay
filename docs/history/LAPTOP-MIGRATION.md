# Migration to the Windows 11 laptop

This package contains the working state of 2026-11-05. The QNX VM was copied
while switched off. Its hard disk is byte-identical to the source.
The laptop itself has not yet been set up or tested.

## 1. Check the package and copy it locally

- Start `verify-package.cmd` on the USB stick. Expected: Package integrity OK.
- Copy the folder `NBT-Project`, including the hidden `.git` and `.local`
  folders, to `C:\NBT-Project` on the laptop. Do not overwrite an existing project;
  when in doubt use a new target folder.
- Copy the complete folder `QNX-VM` to the internal laptop SSD, e.g. to
  `C:\Users\<laptop-user>\VirtualBox VMs\QNX`.
- Also keep the original material and installation. Do not run the VM directly
  from the USB stick. Keep the unchanged USB package as a reserve.
- Run the package check before setting up: later builds, new
  keys and VirtualBox deliberately change the working copy.

## 2. VirtualBox and VM

This route assumes an Intel/AMD x64 laptop. With a Snapdragon/ARM
laptop, first clarify the architecture; this x86 VM cannot simply be taken over there
with VirtualBox.

The folder Installation contains the already present, Oracle-signed installer
VirtualBox-7.2.22-175245-Win.exe. The Authenticode signature was checked on the source PC
as valid. Start the installation on the laptop itself if needed.
The old 5.2.44 file is included only for reproducibility; it is not a blanket
recommendation for a new Windows 11 installation. The previous VM build was tested
under 5.2.44, the guest start under 7.2 on the laptop is still pending.
The Extension Pack and Guest Additions are not needed for this SSH workflow.

In VirtualBox, register the copied file `QNX.vbox` via Add/Open.
Do not use the file QNX-original.vbox.reference.txt.

The copy preserves the previous virtual hardware:
- 1 CPU, 1024 MB RAM, BIOS, 32-bit guest, IDE hard disk.
- Network card PCnet-FAST III / Am79C973, MAC 08:00:27:a6:31:e7.
- Keep the other existing hardware settings.
- The previous VM clock offset is preserved in the copy; do not change it casually.

Only an outdated, not inserted ISO reference to the old Windows
user name was removed from the copied .vbox. The original configuration
is next to it as a reference; the original VM on the desktop remained unchanged.

## 3. Host-only network before the VM start

On the laptop, create/select a host-only adapter in VirtualBox:
- Windows adapter: 192.168.56.1, netmask 255.255.255.0.
- Bind QNX network card 1 to this adapter, cable connected.
- Do not add a NAT or bridged card. Further VM cards stay off.
- Do not set up Internet sharing or a network bridge to the vehicle adapter.
- An existing DHCP pool must not hand out 192.168.56.10.

The adapter name on the laptop may be different; therefore check the assignment in
the VM before the first start. A copied name does not create an adapter.

## 4. Start QNX

The existing users `root` and `nbtbuild` and their passwords are kept in
the VM. No passwords are written into this document.

Log in at the QNX console as root and enter:

    ifconfig en0 192.168.56.10
    /usr/sbin/sshd

The message about the missing DSA host key already occurred on the desktop; the
RSA server worked anyway. Do not generate a new RSA host key.
If SSH is already listening, no second server needs to be started.
IP and sshd have so far not been entered in boot files.

Windows test:

    ping 192.168.56.10

## 5. New SSH client key on the laptop

Start the file `setup-laptop.cmd` in `C:\NBT-Project`.
The script checks the carried-over public VM host key, generates a
new RSA-3072 client key under `%LOCALAPPDATA%\NBT-Project\ssh`, restricts
folder access to the logged-in Windows user and creates the local
SSH configuration with the correct laptop user path.
The dedicated automation key has no passphrase; therefore the
file permissions are important. Private client keys are not transferred via USB.

Enter the password of `nbtbuild` once in the local Windows prompt.
The script does not store a password. It only adds the new public
key in the VM and tests the login. Root SSH is not needed for this.
An already existing client key is not overwritten.

The .local file in the package contains exclusively the checked public
host key. Expected fingerprint:
SHA256:LrZmBXlAHJWOqKwQmPCQTLIVaEY3wbUAEjnMEDUsOew

If the first connection attempt fails after the key generation, fix the
cause and then resume the setup with:

    powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File C:\NBT-Project\scripts\Connect-QnxBootstrap.ps1

OpenSSH Client must be present as a Windows feature. Node.js is not required for this
migration with the already verified host key. Git is only needed
for further version control; the complete history is already
in the .git folder. No old user profile is copied.

## 6. Test the real build again

    C:\NBT-Project\build.cmd

Expected: Hello World from QNX x86!, NBT_VM_TEST_OK, exit code 0 and a new
directory under build with hello_nbt and manifest.json. Only this test
confirms the complete workflow on the laptop.

## 7. Status at the vehicle

No test, no transfer and no change on the BMW NBT yet.
The target is the original HU_NBT (F07, 2014), NOT NBT EVO.
QNX Neutrino 6.5.0, Intel x86 32 bit.
No firmware or boot changes and do not end any vehicle services.
A read-only NBT check was discussed as the next step; the current
NBT IP and user are still open. Transfer/execution still need
explicit approval. The VM IP is not the NBT IP.

## Contents and handling

NBT-Project: Git history, source code, build scripts and successful build artifacts.
QNX-VM: installed development VM with qcc, user accounts and SSH server identity.
Originalmaterial: unchanged BMW-NBT-Gesamtpaket.zip including reference files.
Installation: existing QNX ISO and signed VirtualBox installers.

The package is private: the VM contains installed software, password hashes
and its private SSH server host key. The original ZIP also contains
proprietary vehicle libraries and diagnostic logs. Do not upload
publicly. Plaintext passwords and the Windows client private key were
not added. The old client public keys remain in the VM.

Sources:
- https://docs.oracle.com/en/virtualization/virtualbox/7.2/user/installation.html
- https://docs.oracle.com/en/virtualization/virtualbox/7.2/user/Introduction.html
- https://www.oracle.com/virtualization/technologies/vm/downloads/virtualbox-downloads.html
- https://www.qnx.com/developers/docs/6.5.0SP1/neutrino/utilities/s/shutdown.html

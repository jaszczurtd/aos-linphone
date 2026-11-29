# AROS

## Release compatibility

The AROS archive has to match the ABI of your AROS system, which changed
in [AROS commit `21200a1`](https://github.com/aros-development-team/AROS/commit/21200a1a876f7bae0fa94fe55f4e07530eb7602d)
on 23 November 2026:

- version 0.4 and later run on AROS built from that commit or later,
  which includes every nightly build dated 24 November 2026 or later;
- version 0.3 and earlier run only on AROS built before that commit.

With the wrong archive, the programs fail as soon as they start, with a
"Program failed" alert.

## Tested setup

Sound and video calls were tested on AROS in a virtual machine:

- AROS x86_64 built from the AROS `master` branch (revision `9c39558b`,
  November 2026) and installed on the disk of the virtual machine.
- The virtual machine: QEMU/KVM under libvirt on a Linux host, one CPU
  core, 2 GB of memory, an Intel HD Audio card (the AROS `hdaudio.audio`
  driver under AHI), an e1000 network card and a USB 2 controller (EHCI
  with UHCI).
- The camera: an A4tech HD 720P PC Camera (USB `09da:2697`) passed through
  to the virtual machine. AROS drives it with `uvc.class`, and the phone
  takes its pictures through the VHI library that `uvc.class` publishes
  (`uvc0.vhi`), uncompressed (YUY2) at 640x480, about 15 pictures per
  second in calls.
- The microphone: the one built into that camera (USB `1b3f:2008`). AROS's
  `usbaudio.class` makes no AHI mode for a USB device that only records,
  so the microphone stayed on the Linux host and reached the sound input
  of the virtual machine through the host's sound system. The phone records
  it through AHI like any other input.
- SIP over UDP, with the media over RTP on UDP.

The other side of the test calls was:

- `linphonec` (linphone-cli 5.2.0) on Linux Mint 22.3 in a second virtual
  machine: calls with sound and video directly between the two machines
  (sound also with SRTP encryption), and calls with sound through
  Asterisk;
- Linphone on an Android phone, through Asterisk: sound and VP8 video in
  both directions, with standard echo cancelation.

Registration with sip.linphone.org works over UDP, with the server found
through DNS (SRV records). A call through sip.linphone.org between the AROS
machine and `linphonec` connected with sound and video, with ICE and the
STUN server of linphone.org (option `STUN`): the phone learned its public
address, and the server offered its own media relay as a fallback.

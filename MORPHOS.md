# MorphOS

## USB cameras

A USB camera needs the experimental xHCI driver and `uvc.class` ported
from AROS. Both come in `aos-linphone-drivers-<version>-morphos-ppc`.
See the [driver installation instructions](https://github.com/jaszczurtd/aos-linphone/blob/main/drivers/README.md).

## Tested setup

The MorphOS build was tested in QEMU, without a real PowerPC machine:

- MorphOS 3.21 on QEMU's `pegasos2` machine (an emulated Pegasos II),
  installed on the disk of the virtual machine.
- The programs built with GCC 15.2 and SDK 3.20, cross-compiled on Linux.
- An A4tech HD 720P PC Camera (USB `09da:2697`) on QEMU's xHCI controller,
  driven by the xHCI driver and `uvc.class` that the project ports from AROS.

`aos-register` registers an account on a test registrar, and the phone
opens its MUI window and ARexx port. A video call with the phone on AROS
shows each side the other's picture. Calls with `linphonec` on Linux carry
video and sound in both directions, with prepared sound files standing in
for the microphone. Under emulation the Opus encoder cannot keep up, so
sound sent from MorphOS has gaps; with G.711 it is clean. The camera's
picture reaches the other side, but only every few seconds, because the
emulated processor cannot take in the camera's stream fast enough.
So any real-hardware tests would be very appreciated.

The emulated Pegasos II has no AHI driver, so the tests used file audio.
The MorphOS network stack on QEMU does not report the DNS servers it gets
through DHCP. Set a DNS server in the network preferences to enable DNS
SRV lookups. Otherwise the phone uses the address of the SIP domain itself.
See the [MorphOS port notes](https://github.com/jaszczurtd/aos-linphone/blob/main/PORTS.md#morphos).

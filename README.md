# aos-linphone

Author: Marcin "Jaszczur" Kielesiński.

A SIP phone for AmigaOS-like systems, with voice and video calls and text chat in a native window interface. It is built on
[liblinphone](https://gitlab.linphone.org/BC/public/linphone-sdk), the SIP
library behind the Linphone apps on other platforms.

The phone runs on AROS x86_64 and on MorphOS. AROS is where development
started and where it gets the most testing; MorphOS has so far been tried
under emulation only. AmigaOS 4 comes next, then AmigaOS 3.x, and
[PORTS.md](PORTS.md) describes where those ports stand.

[![Linphone on AROS](https://img.youtube.com/vi/AVFQHunTeqQ/hqdefault.jpg)](https://www.youtube.com/watch?v=AVFQHunTeqQ)

Development is carried out on Linux Mint 22.x, which is why all scripts and setup instructions are primarily designed for Debian-based distributions.

## What works

The project is young, but the application, `aos-phone`, already has full sound
and video calls. It:

- registers SIP accounts, also on Linphone's free sip.linphone.org
  service, from just a server, a user name and a password, keeps them until
  you remove them, and shows the state of the one it calls through with a
  lamp (green when registered, yellow while registering, red otherwise);
  wrong account details or a server out of reach show up in a message
  window;
- makes calls and answers them, or calls another phone directly by its
  address or host name, without a server;
- finds a way for the media through NAT with ICE and a STUN server;
- sends your voice from the microphone and your picture from a USB camera,
  and plays the other side's voice and shows their picture;
- turns the video of a call on and off;
- lets you choose the AHI units for the speaker, the ring tone and the
  microphone, the camera, the media encryption (SRTP by default) and the
  network settings in a settings window;
- sends and receives text messages;
- records calls and plays sound files into them;
- comes for AROS/MorphOS as LHA and ZIP archives with icons, ready to unpack.

Sound uses Opus, G.722, Speex or G.711, video uses VP8. HTTPS with
certificate checks works too, which creating linphone.org accounts from the
application will need. For tests without devices, prepared sound and video
files can stand in for the microphone and the camera.

## Getting started

The releases of the GitHub repository carry ready archives, as `.lha` and
`.zip`: `aos-linphone-<version>-aros-x86_64` for AROS and, from the release
after 0.1, `aos-linphone-<version>-morphos-ppc` for MorphOS. Unpack one
where the drawer should live, for example to `Work:`; it holds the drawer
`aos-linphone` with its icon. Double-click `aos-phone` inside, or start it
from a shell (see [apps/aos-phone/README.md](apps/aos-phone/README.md)).
From version 0.3 on, each archive also comes as `-debug`: the same
programs with their symbols, function names and line numbers, several
times larger, for reading the addresses in a crash report.

For AROS, check the [required system ABI](AROS.md#release-compatibility)
before choosing an archive. For MorphOS, see the [USB camera driver
requirements](MORPHOS.md#usb-cameras).

To build the phone yourself, cross-compile it for AROS x86_64 or MorphOS:

1. Build the linphone SDK and the libraries it needs, as described in
   [sdk/README.md](sdk/README.md).
2. Build, install and run the phone with the help of
   [apps/aos-phone/README.md](apps/aos-phone/README.md).
3. Optionally build and pack everything like a release with
   `scripts/build-release.sh`, see [ARCHITECTURE.md](ARCHITECTURE.md#packing).

`aos-register` is a small console program that only registers a SIP
account. It comes in handy for checking the network and the SIP server
before you start the phone; see
[apps/aos-register/README.md](apps/aos-register/README.md).

## Tested setup

### Available ports

Below is a description of what was tested and the configurations used for testing.

[Tested AROS setup](AROS.md#tested-setup)
[Tested MorphOS setup](MORPHOS.md#tested-setup)

### Calling mobile phones (using linphone.org and official linphone app)

`aos-phone` supports the Linphone server, so you can create an account at
[linphone.org](https://www.linphone.org) and use it to make and receive audio and video calls.

There is also an official Linphone app available on Google Play and the
Apple App Store, which you can call from `aos-phone` and use to call
`aos-phone` as well.

The iOS and Android apps support push notifications, so when you make a
call from `aos-phone` to a SIP address registered in the mobile app, the
incoming call notification will reach the phone, provided the app is
installed and properly registered with the Linphone server.

### Calls without a server

Calls and messages also work without a SIP server or an account: call
`sip:<name>@<IP address>:<port>` of the other phone. The SIP messages go
straight to that address, so both phones must reach each other's IP address
directly, in one local network or VPN, or across a router that forwards the
SIP and RTP ports. ICE (option `STUN`) helps only the media find a way, not
the call itself. Start the phone with a fixed `PORT` (for example 5060) so
the other side knows where to call.

In a local network the other phone can also be called by its host name:
`sip:<name>@<host>.local:<port>`, or `sip:<name>@<host>:<port>`, which the
phone tries as `<host>.local` when nothing else knows the name. On AROS the
network stack finds the address through mDNS (the `mdnsd` service). The
MorphOS network stack does not ask mDNS, so there such a name works only when
the DNS server knows it.

The other side answers a message at the address the phone sends as its
own. Given an IP address, the phone sends the local address that reaches
it. Given a name, it sends the address that reaches the internet, or the
link-local one (169.254.x.x) on a network without a router. On a network
with addresses of its own but no router, call the other phone by its IP
address so that it can answer.

### Asterisk

The tests used Asterisk 20 with PJSIP. The endpoints allowed G.711
(`allow = ulaw,alaw`) for sound and VP8 (`allow = vp8`) for video.
Asterisk does not convert video, so both phones need a video codec the
endpoint allows, and `aos-phone` has only VP8. Opus or G.722 can be added
for better sound where the Asterisk build supports them; that was not
tested. The phone in the test sat behind NAT, so its endpoint also had
`rewrite_contact = yes`, `force_rport = yes`, `rtp_symmetric = yes` and
`direct_media = no`.

## Technical details

[ARCHITECTURE.md](ARCHITECTURE.md) explains how the project fits together,
how to build and test its parts and the known limits of the system.
[CONTRIBUTING.md](CONTRIBUTING.md) covers the git hooks, the code style and
the form of commit messages. [PORTS.md](PORTS.md) describes the MorphOS
port and collects what we know about ports to AmigaOS 3.x and AmigaOS 4.

## Licence

aos-linphone is free software under the GNU Affero General Public License,
version 3 or later, the same licence as liblinphone. The MorphOS drivers
in `drivers/`, ported from AROS, keep the AROS Public License. See
[LICENCE.md](LICENCE.md) for the terms and the licences of the libraries
it uses.

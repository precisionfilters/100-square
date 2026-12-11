# IPFIND1 bench bring-up

Firmware 0.1. Build it with `bash tools/build_firmware.sh ipfind1`, then hold
the module's BOOTSEL button, plug in USB-C and drag
`firmware/build/ipfind1.uf2` onto the drive that appears. The USB serial port
(any terminal, any baud rate) takes `help`, `status`, `hosts`, `clear` and
`dump`.

The build is for the W6100-EVB-Pico2. For a W5500-EVB-Pico2:
`IPFIND_CHIP=W5500 bash tools/build_firmware.sh ipfind1` (and `IPFIND_CHIP=W6100`
to go back; CMake remembers the last one). With the wrong build, `status`
says the chip is NOT ANSWERING.

## 0. A bare module first (no board)

The firmware runs on a W6100-EVB-Pico2 with nothing else fitted, powered
from the PC's USB. The display, buttons and battery parts are simply absent:
the LCD lines are outputs into nothing, GP14 / GP15 have the RP2350's own
pull-ups, and the battery and charge readings in `status` mean nothing.

1. Flash it and open the serial port. `status` should say `W6100 ok  link
   down`. Its second line shows the MACRAW length header as "assumed".
2. Patch cable from the module to a chassis, then power-cycle the chassis.
   `status`: `link up 100M`. `hosts` should list the Pi (MAC with "Pi") and
   its IP within a few seconds of its link coming up, with the gateway it
   ARPs for and its name if it sends mDNS. Compare with what the chassis
   really has.
3. `status` again: the length header should now say "measured", and
   resyncs should be 0 and stay there across a few chassis restarts
   (DESIGN.md open item 9). If resyncs climb, `hosts` will miss frames: note
   what the header line says.
4. Try a switch port too (many hosts): `hosts` should still rank the Pi
   first.
5. Take captures with `dump` (section 3, step 4) while you're at it.

If that all works, the board is worth building.

## 1. Before the cell goes in

1. **Holder polarity (DESIGN.md open item 1):** with a meter, find which
   1043P contact the board's + pad (BT1 pad 1, square) goes to, and check that
   it's the contact the holder's moulding marks +. If they disagree, don't fit
   a cell. The footprint needs changing first.
2. Fit DS1 on its sockets and standoffs, with no cell, and plug in USB-C. The
   display should show "No Ethernet link" and "USB" on the bottom line. With
   no cell, the charge status should read "no cell". Turn RV1 until the text
   is crisp (V0 near 0 V).
3. `status` prints the raw CHG_STAT readings. With no cell, the pull-down
   reading should be 2.3-2.9 V. If it's above 3.1 V, the display will say
   "charged" instead: adjust the threshold in `read_chg()` (main.c).
4. Turn SW1 to each end. One end turns the tool off (the module's 3V3 off).
   Mark that end OFF on the case and in DESIGN.md (open item 5).

## 2. With a cell

1. Fit a protected 18650 the right way round. Take USB out: the tool should
   run from the cell, with "BAT 3.xxV" on the waiting screen. Compare it with
   a meter on the cell; the firmware adds 0.30 V to VSYS for D1's drop.
2. Plug USB back in. D2 should light and the screen should say "USB
   charging". `status` should show the pull-up reading under 1.8 V. When the
   cell is full, D2 goes out and the screen says "charged" (pull-down reading
   over 3.1 V).
3. Fit the cell backwards: nothing should power up, and nothing should get
   warm (Q1).
4. Hold NEXT for 1 s: the backlight goes off. Hold it again: it comes back on.

## 3. On a real chassis

1. Patch cable from the tool to the chassis. Press CAPTURE, then power-cycle
   the chassis. Within a few seconds of the Pi's link coming up the screen
   should show its IP (tag ARP, or PROB first), a gateway with "?", its name
   and its MAC with "Pi". Compare with what the chassis really has
   (`ip addr`, `ip route` on the chassis, or its DHCP server).
2. NEXT: the details pages. Then the status page should say "Link up, 100
   Mbit".
3. Pull the cable for 2 s and plug it back in: the screen should clear and
   fill again.
4. Collect captures for the test vectors (DESIGN.md section 9). Turn `dump`
   on, save the terminal's output to a file, and power-cycle the chassis.
   Then on the PC:
   `text2pcap dump.txt chassis.pcap` and open it in Wireshark. Do this
   for a DHCP chassis, a static one and one with no DHCP server (link-local).
   Then add them to `lib/firmware/hosttest/test_ipfind1.c`.
5. On a switch port (several hosts): the Pi should still come first, and the
   other hosts' pages should say "Host n of m".

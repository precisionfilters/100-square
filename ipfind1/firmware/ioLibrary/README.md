# WIZnet ioLibrary (W6100 and W5500 parts only)

From https://github.com/Wiznet/ioLibrary_Driver, commit
e1791974e76d0b00cbac9e349ed92477b8d41386 (2026-10-08), MIT licence
(`LICENSE.txt`). Only the files these two chips need are copied, unchanged:
`Ethernet/socket.[ch]`, `Ethernet/wizchip_conf.[ch]`,
`Ethernet/W6100/w6100.[ch]` (fetched 2026-12-11) and
`Ethernet/W5500/w5500.[ch]` (as in gpib1). The chip is chosen at build time
(`IPFIND_CHIP` in `../CMakeLists.txt`, which sets `_WIZCHIP_`).

For the W6100, `wizchip_conf.h` includes `../Application/Application.h`,
WIZnet's header for its example applications. ipfind1 uses none of them, so
`../Application/Application.h` is an empty stand-in.

Known upstream quirks (ipfind1 works round them, the files are unchanged):

- `w6100.c` `WIZCHIP_READ_BUF()`: the byte-at-a-time loop increments `len`
  instead of `i`. It only runs without burst callbacks; `main.c` registers
  them.
- `socket.c` `recvfrom()` in MACRAW mode checks the length as the W5500
  counts it (with the 2-byte header) and closes the socket on frames over
  1514 bytes. `main.c` reads MACRAW frames itself (`raw_recv()`).

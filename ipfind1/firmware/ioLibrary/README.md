# WIZnet ioLibrary (W5500 part only)

From https://github.com/Wiznet/ioLibrary_Driver, commit
e1791974e76d0b00cbac9e349ed92477b8d41386 (2026-10-08), MIT licence
(`LICENSE.txt`). Only the files the W5500 needs are copied, unchanged:
`Ethernet/socket.[ch]`, `Ethernet/wizchip_conf.[ch]` and
`Ethernet/W5500/w5500.[ch]`. The chip is chosen at build time with
`_WIZCHIP_=W5500` (`../CMakeLists.txt`).

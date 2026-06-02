@echo off
:: Keep this file in sync with ..\..\memory_map.h
:: Full APROM layout for generateChecksum.bat
set APROM_BASE=0x00000
set APROM_SIZE=0x80000
:: APROM split layout: 128KB Boot + 384KB APP
:: APP binary is built for address range 0x20000-0x7FFFC
set APP_START=0x20000
set APP_SIZE=0x60000
set CRC_ADDR=0x7FFFC

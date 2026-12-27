/* Linker script for ATSAME51J18A cortex-m4 */
/* The last 16 KiB of the 256 KiB flash - two 8 KiB NVMCTRL blocks, the erase unit - are the scale's
   calibration store (a Kvasir::Flash::CellStore on Kvasir::Nvm::Region, ScaleSensorManager.hpp
   CalibRegion): the image ends before them. */
MEMORY{
    flash  (xr ) : ORIGIN = 0x00000000, LENGTH = 240K
    ram    (xrw) : ORIGIN = 0x20000000, LENGTH = 128K
}

INCLUDE common_flash.ld
INCLUDE common_ram.ld

INCLUDE common.ld

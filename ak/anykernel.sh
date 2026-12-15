### AnyKernel3 Ramdisk Mod Script
## osm0sis @ xda-developers

### AnyKernel setup
# global properties
properties() { '
kernel.string=dew Linux 7.3.1 EXPERIMENTAL - boot failure likely
do.devicecheck=1
do.modules=0
do.systemless=1
do.cleanup=1
do.cleanuponabort=0
device.name1=dew
device.name2=OP612DL1
device.name3=
device.name4=
device.name5=
supported.versions=17
supported.patchlevels=
supported.vendorpatchlevels=
'; } # end properties


### AnyKernel install
## boot files attributes
boot_attributes() {
set_perm_recursive 0 0 755 644 $RAMDISK/*;
set_perm_recursive 0 0 750 750 $RAMDISK/init* $RAMDISK/sbin;
} # end attributes

# boot shell variables
BLOCK=boot;
IS_SLOT_DEVICE=auto;
RAMDISK_COMPRESSION=auto;
PATCH_VBMETA_FLAG=0;

# import functions/variables and setup patching - see for reference (DO NOT REMOVE)
. tools/ak3-core.sh;

ui_print "Experimental: vendor modules incompatible. Boot failure likely.";
split_boot;
patch_cmdline "console" "console=tty0";
# simplefb overlay: adds a framebuffer node on top of the bootloader DTB
if [ -f $AKHOME/overlay.dtbo ]; then
  mv -f $AKHOME/overlay.dtbo dtb 2>/dev/null;
  ui_print "simplefb overlay attached";
fi;
flash_boot;

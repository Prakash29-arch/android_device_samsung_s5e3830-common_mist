#
# SPDX-FileCopyrightText: 2026 Langsdorff
# SPDX-License-Identifier: Apache-2.0
#

# Fstab, there is no vendor_boot so first stage init reads it from the boot ramdisk
PRODUCT_COPY_FILES += \
    $(DEVICE_PATH)/configs/init/fstab/fstab.s5e3830:$(TARGET_COPY_OUT_VENDOR)/etc/fstab.s5e3830 \
    $(DEVICE_PATH)/configs/init/fstab/fstab.s5e3830:$(TARGET_COPY_OUT_RAMDISK)/fstab.s5e3830 \
    $(DEVICE_PATH)/configs/init/fstab/fstab.s5e3830:$(TARGET_COPY_OUT_RAMDISK)/first_stage_ramdisk/fstab.s5e3830

# RIL
PRODUCT_PACKAGES += \
    libsec-ril

# keep the thermal hal alive if init fails, the failing step shows up in logcat
PRODUCT_VENDOR_PROPERTIES += \
    vendor.disable.thermalhal.control=1

#
# SPDX-FileCopyrightText: 2026 Langsdorff
# SPDX-License-Identifier: Apache-2.0
#

TARGET_EXCLUDE_ADB_ROOT := true
TARGET_EXCLUDES_AUDIOFX := true
TARGET_DISABLE_MATLOG := true
TARGET_FACE_UNLOCK_SUPPORTED := true
TARGET_SUPPORTS_QUICK_TAP := false

# MistOS
MISTOS_MAINTAINER := Firezine

# Inherit some common MistOS stuff
$(call inherit-product, $(SRC_TARGET_DIR)/product/generic_system.mk)
# Mist vendor config first, then the other vendor configs
ifneq ($(wildcard vendor/mist/config/common_full_phone.mk),)
$(call inherit-product, vendor/mist/config/common_full_phone.mk)
else ifneq ($(wildcard vendor/lineage/config/common_full_phone.mk),)
$(call inherit-product, vendor/lineage/config/common_full_phone.mk)
else
$(call inherit-product, vendor/custom/config/common_full_phone.mk)
endif

# generic_system.mk selects google mainline prebuilts that are not in the tree
PRODUCT_BUILD_IGNORE_APEX_CONTRIBUTION_CONTENTS := true

# MistOS settings
WITH_GMS := true
TARGET_USES_MINI_GAPPS := true
TARGET_USES_PICO_GAPPS := false

TARGET_DEFAULT_PIXEL_LAUNCHER := false

TARGET_ENABLE_BLUR := false

BYPASS_CHARGE_SUPPORTED := false

PRODUCT_PRODUCT_PROPERTIES += \
    ro.mist.device.name=Galaxy_A13 \
    ro.mist.soc=Exynos850 \
    ro.mist.platform=S5E3830 \
    ro.mist.screen=6.6_PLS_LCD \
    ro.mist.display=1080x2408-60Hz \
    ro.mist.battery=5000mAh \
    ro.mist.camera=50MP+5MP+2MP+2MP \
    ro.mist.front=8MP

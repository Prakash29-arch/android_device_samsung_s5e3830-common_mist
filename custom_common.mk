#
# SPDX-FileCopyrightText: 2026 Langsdorff
# SPDX-License-Identifier: Apache-2.0
#

TARGET_EXCLUDE_ADB_ROOT := true
TARGET_EXCLUDES_AUDIOFX := true
TARGET_DISABLE_MATLOG := true
TARGET_FACE_UNLOCK_SUPPORTED := true
TARGET_SUPPORTS_QUICK_TAP := false

# Inherit some common PixelOS stuff
$(call inherit-product, $(SRC_TARGET_DIR)/product/generic_system.mk)
$(call inherit-product, vendor/custom/config/common_full_phone.mk)

# generic_system.mk selects google mainline prebuilts that are not in the tree
PRODUCT_BUILD_IGNORE_APEX_CONTRIBUTION_CONTENTS := true

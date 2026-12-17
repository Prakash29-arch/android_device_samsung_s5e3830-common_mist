#
# SPDX-FileCopyrightText: 2026 Langsdorff
# SPDX-License-Identifier: Apache-2.0
#

# RIL
PRODUCT_PACKAGES += \
    android.hardware.radio-service.samsung

PRODUCT_COPY_FILES += \
    $(COMMON_PATH)/configs/ril/sehradiomanager.conf:$(TARGET_COPY_OUT_VENDOR)/etc/sehradiomanager.conf \
    $(COMMON_PATH)/configs/vintf/manifest_radio_channel.xml:$(TARGET_COPY_OUT_VENDOR)/etc/vintf/manifest/manifest_radio_channel.xml

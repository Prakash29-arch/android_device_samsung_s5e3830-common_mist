#
# SPDX-FileCopyrightText: The LineageOS Project
# SPDX-FileCopyrightText: 2026 Langsdorff
# SPDX-License-Identifier: Apache-2.0
#

COMMON_PATH := device/samsung/s5e3830-common

# All components inherited here go to system image
ifeq ($(TARGET_NEEDS_32BIT_ABI),true)
$(call inherit-product, $(SRC_TARGET_DIR)/product/core_64_bit.mk)
else
$(call inherit-product, $(SRC_TARGET_DIR)/product/core_64_bit_only.mk)
endif
$(call inherit-product, $(SRC_TARGET_DIR)/product/non_ab_device.mk)

# All components inherited here go to system_ext image
$(call inherit-product, $(SRC_TARGET_DIR)/product/handheld_system_ext.mk)
$(call inherit-product, $(SRC_TARGET_DIR)/product/telephony_system_ext.mk)

# All components inherited here go to product image
$(call inherit-product, $(SRC_TARGET_DIR)/product/aosp_product.mk)

# All components inherited here go to vendor image
$(call inherit-product, $(SRC_TARGET_DIR)/product/media_vendor.mk)

# Setup dalvik vm configs
$(call inherit-product, frameworks/native/build/phone-xhdpi-4096-dalvik-heap.mk)

# Dexpreopt (dex2oat keeps the last --compiler-filter, the profile still picks image classes)
PRODUCT_DEX_PREOPT_BOOT_FLAGS += --compiler-filter=speed
PRODUCT_SYSTEM_SERVER_COMPILER_FILTER := speed

# Enable project quotas and casefolding for emulated storage without sdcardfs
$(call inherit-product, $(SRC_TARGET_DIR)/product/emulated_storage.mk)

# IMS
$(call inherit-product, hardware/lineage/generic-ims/ims.mk)

# CAS
TARGET_REQUIRES_HIDL_CAS_HAL := false

# Display
TARGET_SCREEN_HEIGHT := 2408
TARGET_SCREEN_WIDTH := 1080

PRODUCT_PRODUCT_PROPERTIES += \
    sys.brightness.disable_gamma_conversion=true

$(call inherit-product-if-exists, vendor/langsdorff/patches/blur.mk)

PRODUCT_COPY_FILES += \
    $(COMMON_PATH)/configs/display/display_port_129.xml:$(TARGET_COPY_OUT_VENDOR)/etc/displayconfig/display_port_129.xml

# Audio - Effects - Dolby
PRODUCT_PACKAGES += \
    SamsungDAP

# Audio - Effects - SoundBooster
PRODUCT_PACKAGES += \
    libsamsungSoundbooster_plus \
    SoundBoosterStage

# Init
PRODUCT_PACKAGES += \
    init.s5e3830-common.rc \
    init.baseband.rc \
    init.gps.rc \
    init.vendor.rilcommon.rc

# Linker
PRODUCT_COPY_FILES += \
    $(COMMON_PATH)/configs/linker/public.libraries.txt:$(TARGET_COPY_OUT_VENDOR)/etc/public.libraries.txt

# Media
PRODUCT_COPY_FILES += \
    $(foreach f,media_codecs.xml media_codecs_c2.xml media_codecs_performance.xml media_codecs_performance_c2.xml media_profiles_V1_0.xml,\
        $(COMMON_PATH)/configs/media/$(f):$(TARGET_COPY_OUT_VENDOR)/etc/$(f))

# Memtrack
PRODUCT_PACKAGES += \
    android.hardware.memtrack-service.exynos

# NFC
PRODUCT_COPY_FILES += \
    $(COMMON_PATH)/configs/nfc/libnfc-nci.conf:$(TARGET_COPY_OUT_PRODUCT)/etc/libnfc-nci.conf \
    $(COMMON_PATH)/configs/nfc/unavail.android.hardware.nfc.xml:$(TARGET_COPY_OUT_ODM)/etc/permissions/sku_disabled/unavail.android.hardware.nfc.xml \
    $(foreach f,android.hardware.nfc.xml android.hardware.nfc.hce.xml android.hardware.nfc.hcef.xml android.hardware.nfc.uicc.xml,\
        $(COMMON_PATH)/configs/nfc/$(f):$(TARGET_COPY_OUT_ODM)/etc/permissions/$(f))

# OTA
AB_OTA_UPDATER := false

# Overlays
PRODUCT_PACKAGES += \
    ApertureOverlay \
    CarrierSettingsS5e3830Overlay \
    FrameworkResOverlay \
    LauncherOverlay \
    LineageSDKOverlay \
    SettingsOverlay \
    SystemUIOverlay \
    TelephonyOverlay \
    UpdaterOverlay \
    WifiOverlay

# Partitions
PRODUCT_USE_DYNAMIC_PARTITIONS := true

# Permissions
PRODUCT_COPY_FILES += \
    $(foreach f,\
        android.hardware.audio.low_latency.xml \
        android.hardware.bluetooth.xml \
        android.hardware.bluetooth_le.xml \
        android.hardware.camera.autofocus.xml \
        android.hardware.camera.flash-autofocus.xml \
        android.hardware.camera.front.xml \
        android.hardware.camera.xml \
        android.hardware.fingerprint.xml \
        android.hardware.keystore.app_attest_key.xml \
        android.hardware.location.gps.xml \
        android.hardware.opengles.aep.xml \
        android.hardware.sensor.accelerometer.xml \
        android.hardware.sensor.compass.xml \
        android.hardware.sensor.proximity.xml \
        android.hardware.sensor.stepcounter.xml \
        android.hardware.sensor.stepdetector.xml \
        android.hardware.telephony.satellite.xml \
        android.hardware.touchscreen.multitouch.jazzhand.xml \
        android.hardware.usb.accessory.xml \
        android.hardware.usb.host.xml \
        android.hardware.wifi.direct.xml \
        android.hardware.wifi.passpoint.xml \
        android.hardware.wifi.xml \
        android.software.device_id_attestation.xml \
        android.software.ipsec_tunnels.xml \
        android.software.midi.xml \
        android.software.verified_boot.xml \
        handheld_core_hardware.xml,\
        frameworks/native/data/etc/$(f):$(TARGET_COPY_OUT_VENDOR)/etc/permissions/$(f)) \
    frameworks/native/data/etc/android.hardware.vulkan.compute-0.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.vulkan.compute.xml \
    frameworks/native/data/etc/android.hardware.vulkan.level-1.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.vulkan.level.xml \
    frameworks/native/data/etc/android.hardware.vulkan.version-1_3.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.vulkan.version.xml \
    frameworks/native/data/etc/android.software.opengles.deqp.level-2024-03-01.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.opengles.deqp.level.xml \
    frameworks/native/data/etc/android.software.vulkan.deqp.level-2024-03-01.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.vulkan.deqp.level.xml

# Platform
BOARD_SHIPPING_API_LEVEL := 33
PRODUCT_SHIPPING_API_LEVEL := $(BOARD_SHIPPING_API_LEVEL)

# Power
PRODUCT_PACKAGES += \
    android.hardware.power-service.pixel-libperfmgr

# Recovery
PRODUCT_COPY_FILES += \
    $(COMMON_PATH)/configs/init/init.recovery.s5e3830.rc:$(TARGET_COPY_OUT_RECOVERY)/root/init.recovery.s5e3830.rc

PRODUCT_PACKAGES += \
    watchdogd.recovery

# RIL
PRODUCT_PACKAGES += \
    cbd \
    secril_config_svc

# Sensors
PRODUCT_PACKAGES += \
    android.hardware.sensors-service.samsung-multihal

# Stock HAL dependencies
PRODUCT_PACKAGES += \
    android.frameworks.cameraservice.common-V1-ndk.vendor \
    android.frameworks.cameraservice.device-V2-ndk.vendor \
    android.frameworks.cameraservice.service-V2-ndk.vendor \
    android.frameworks.sensorservice-V1-ndk.vendor \
    android.hardware.security.keymint-V2-ndk.vendor \
    android.hardware.security.rkp-V2-ndk.vendor \
    android.hardware.security.secureclock-V1-ndk.vendor \
    android.hardware.security.sharedsecret-V1-ndk.vendor \
    android.hardware.sensors-V2-ndk.vendor \
    android.hardware.sensors@2.0.vendor \
    android.hardware.sensors@2.0-ScopedWakelock.vendor \
    android.hardware.sensors@2.1.vendor \
    android.system.keystore2-V1-ndk.vendor \
    libaudioutils.vendor \
    libcamera_metadata.vendor \
    libcppbor.vendor \
    libfmq.vendor \
    libhardware.vendor \
    libkeymaster_portable.vendor \
    libmediandk.vendor \
    libnativewindow.vendor \
    libnl.vendor \
    libpower.vendor \
    libpuresoftkeymasterdevice.vendor \
    libstagefright_foundation.vendor \
    libxml2.vendor

# vndbinder context manager, only pulled in below shipping api level 30
PRODUCT_PACKAGES += \
    vndservice \
    vndservicemanager

# USB
PRODUCT_PACKAGES += \
    android.hardware.usb-service.samsung \
    android.hardware.usb.gadget-service.samsung \
    init.s5e3830.usb.rc

$(call soong_config_set,samsungUsbGadgetVars,gadget_name,13600000.dwc3)

# Audio
PRODUCT_PACKAGES += \
    android.hardware.audio.effect@6.0-impl \
    android.hardware.audio.service \
    android.hardware.audio@6.0-impl \
    android.hardware.bluetooth.audio-impl \
    audio.bluetooth.default \
    audio.primary.erd3830 \
    audio.r_submix.default \
    audio.usb.default \
    main_abox.s5e3830

$(call soong_config_set_bool,android_hardware_audio,run_64bit,true)
$(call soong_config_set,exynos_audio,proxy_header,//$(COMMON_PATH):audio_proxy_headers)
$(call soong_config_set_bool,exynos_audio,use_sec_audio_dynamic_nrec,true)

PRODUCT_COPY_FILES += \
    frameworks/av/services/audiopolicy/config/bluetooth_audio_policy_configuration.xml:$(TARGET_COPY_OUT_VENDOR)/etc/bluetooth_audio_policy_configuration.xml \
    frameworks/av/services/audiopolicy/config/default_volume_tables.xml:$(TARGET_COPY_OUT_VENDOR)/etc/default_volume_tables.xml \
    $(COMMON_PATH)/configs/audio/audio_effects.xml:$(TARGET_COPY_OUT_VENDOR)/etc/audio_effects.xml \
    $(COMMON_PATH)/configs/audio/audio_policy_configuration.xml:$(TARGET_COPY_OUT_VENDOR)/etc/audio_policy_configuration.xml \
    $(COMMON_PATH)/configs/audio/audio_policy_volumes.xml:$(TARGET_COPY_OUT_VENDOR)/etc/audio_policy_volumes.xml \
    $(COMMON_PATH)/configs/audio/usb_audio_policy_configuration.xml:$(TARGET_COPY_OUT_VENDOR)/etc/usb_audio_policy_configuration.xml

# Bluetooth
PRODUCT_PACKAGES += \
    android.hardware.bluetooth@1.0-impl \
    android.hardware.bluetooth@1.0-service

# Display
PRODUCT_PACKAGES += \
    android.hardware.composer.hwc3-service.slsi \
    android.hardware.graphics.allocator@4.0-service \
    android.hardware.graphics.allocator@4.0-impl \
    android.hardware.graphics.mapper@4.0-impl

# Fingerprint
PRODUCT_COPY_FILES += \
    $(COMMON_PATH)/configs/idc/uinput-sec-fp.idc:$(TARGET_COPY_OUT_VENDOR)/usr/idc/uinput-sec-fp.idc \
    $(COMMON_PATH)/configs/keylayout/uinput-sec-fp.kl:$(TARGET_COPY_OUT_VENDOR)/usr/keylayout/uinput-sec-fp.kl

PRODUCT_VENDOR_PROPERTIES += \
    ro.vendor.fingerprint.type=side \
    ro.vendor.fingerprint.supports_gestures=true

# Gatekeeper
ifneq ($(TARGET_USES_KEYMASTER_HIDL),true)
PRODUCT_PACKAGES += \
    android.hardware.gatekeeper-service.teegris
endif

# GNSS
PRODUCT_PACKAGES += \
    android.hardware.gnss@2.1-service.samsung

# Health
PRODUCT_PACKAGES += \
    android.hardware.health-service.samsung \
    android.hardware.health-service.samsung-recovery \
    vendor.lineage.health-service.default

$(call soong_config_set,lineage_health,charging_control_charging_path,/sys/class/power_supply/battery/batt_slate_mode)
$(call soong_config_set,lineage_health,charging_control_charging_enabled,0)
$(call soong_config_set,lineage_health,charging_control_charging_disabled,1)
$(call soong_config_set_bool,lineage_health,charging_control_supports_bypass,false)

# Codec2
PRODUCT_PACKAGES += \
    android.hardware.media.c2-service.exynos \
    libc2filterplugin \
    libExynosC2H263Dec \
    libExynosC2H263Enc \
    libExynosC2H264Dec \
    libExynosC2H264Enc \
    libExynosC2HevcDec \
    libExynosC2HevcEnc \
    libExynosC2Mpeg4Dec \
    libExynosC2Mpeg4Enc \
    libExynosC2Vp8Dec \
    libExynosC2Vp8Enc

# Light
PRODUCT_PACKAGES += \
    android.hardware.light-service.samsung

# Memtrack
PRODUCT_PACKAGES += \
    android.hardware.memtrack-service.exynos

# RIL
PRODUCT_PACKAGES += \
    cbd \
    secril_config_svc

# Sensors
PRODUCT_PACKAGES += \
    android.hardware.sensors-service.samsung-multihal

# Vibrator
PRODUCT_PACKAGES += \
    android.hardware.vibrator-service.samsung

# Wi-Fi
PRODUCT_SOONG_NAMESPACES += \
    hardware/samsung_slsi/scsc_wifibt/wpa_supplicant_lib

PRODUCT_PACKAGES += \
    android.hardware.wifi-service \
    hostapd \
    wpa_supplicant \
    wpa_supplicant.conf \
    wpa_supplicant.rc

PRODUCT_COPY_FILES += \
    $(COMMON_PATH)/configs/wifi/wpa_supplicant_overlay.conf:$(TARGET_COPY_OUT_VENDOR)/etc/wifi/wpa_supplicant_overlay.conf

PRODUCT_VENDOR_PROPERTIES += \
    ro.vendor.wifi.sap.interface=swlan0

# NFC
PRODUCT_SOONG_NAMESPACES += \
    $(COMMON_PATH)/nfc

PRODUCT_COPY_FILES += \
    $(COMMON_PATH)/configs/nfc/libnfc-nci.conf:$(TARGET_COPY_OUT_PRODUCT)/etc/libnfc-nci.conf \
    $(COMMON_PATH)/sku/permissions/unavail.android.hardware.nfc.xml:$(TARGET_COPY_OUT_ODM)/etc/permissions/sku_disabled/unavail.android.hardware.nfc.xml \
    $(foreach f,android.hardware.nfc.xml android.hardware.nfc.hce.xml android.hardware.nfc.hcef.xml android.hardware.nfc.uicc.xml,\
        $(COMMON_PATH)/configs/nfc/$(f):$(TARGET_COPY_OUT_ODM)/etc/permissions/$(f))

# Overlays
PRODUCT_PACKAGES += \
    ApertureOverlay \
    CarrierSettingsS5e3830Overlay \
    FrameworkResOverlay \
    LauncherOverlay \
    LineageSDKOverlay \
    SettingsOverlay \
    SystemUIOverlay \
    TelephonyOverlay \
    UpdaterOverlay \
    WifiOverlay

# Permissions
PRODUCT_COPY_FILES += \
    frameworks/native/data/etc/android.hardware.audio.low_latency.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.audio.low_latency.xml \
    frameworks/native/data/etc/android.hardware.bluetooth.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.bluetooth.xml \
    frameworks/native/data/etc/android.hardware.bluetooth_le.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.bluetooth_le.xml \
    frameworks/native/data/etc/android.hardware.camera.autofocus.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.camera.autofocus.xml \
    frameworks/native/data/etc/android.hardware.camera.flash-autofocus.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.camera.flash-autofocus.xml \
    frameworks/native/data/etc/android.hardware.camera.front.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.camera.front.xml \
    frameworks/native/data/etc/android.hardware.camera.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.camera.xml \
    frameworks/native/data/etc/android.hardware.fingerprint.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.fingerprint.xml \
    frameworks/native/data/etc/android.hardware.keystore.app_attest_key.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.keystore.app_attest_key.xml \
    frameworks/native/data/etc/android.hardware.location.gps.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.location.gps.xml \
    frameworks/native/data/etc/android.hardware.opengles.aep.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.opengles.aep.xml \
    frameworks/native/data/etc/android.hardware.sensor.accelerometer.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.sensor.accelerometer.xml \
    frameworks/native/data/etc/android.hardware.sensor.compass.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.sensor.compass.xml \
    frameworks/native/data/etc/android.hardware.sensor.proximity.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.sensor.proximity.xml \
    frameworks/native/data/etc/android.hardware.sensor.stepcounter.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.sensor.stepcounter.xml \
    frameworks/native/data/etc/android.hardware.sensor.stepdetector.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.sensor.stepdetector.xml \
    frameworks/native/data/etc/android.hardware.telephony.satellite.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.telephony.satellite.xml \
    frameworks/native/data/etc/android.hardware.touchscreen.multitouch.jazzhand.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.touchscreen.multitouch.jazzhand.xml \
    frameworks/native/data/etc/android.hardware.usb.accessory.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.usb.accessory.xml \
    frameworks/native/data/etc/android.hardware.usb.host.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.usb.host.xml \
    frameworks/native/data/etc/android.hardware.wifi.direct.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.wifi.direct.xml \
    frameworks/native/data/etc/android.hardware.wifi.passpoint.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.wifi.passpoint.xml \
    frameworks/native/data/etc/android.hardware.wifi.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.wifi.xml \
    frameworks/native/data/etc/android.software.device_id_attestation.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.device_id_attestation.xml \
    frameworks/native/data/etc/android.software.ipsec_tunnels.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.ipsec_tunnels.xml \
    frameworks/native/data/etc/android.software.midi.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.midi.xml \
    frameworks/native/data/etc/android.software.verified_boot.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.verified_boot.xml \
    frameworks/native/data/etc/handheld_core_hardware.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/handheld_core_hardware.xml \
    frameworks/native/data/etc/android.hardware.vulkan.compute-0.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.vulkan.compute.xml \
    frameworks/native/data/etc/android.hardware.vulkan.level-1.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.vulkan.level.xml \
    frameworks/native/data/etc/android.hardware.vulkan.version-1_3.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.vulkan.version.xml \
    frameworks/native/data/etc/android.software.opengles.deqp.level-2024-03-01.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.opengles.deqp.level.xml \
    frameworks/native/data/etc/android.software.vulkan.deqp.level-2024-03-01.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.vulkan.deqp.level.xml

# Power
PRODUCT_PACKAGES += \
    android.hardware.power-service.pixel-libperfmgr

# Thermal
PRODUCT_PACKAGES += \
    android.hardware.thermal-service.pixel

PRODUCT_COPY_FILES += \
    $(COMMON_PATH)/configs/thermal/thermal_info_config.json:$(TARGET_COPY_OUT_VENDOR)/etc/thermal_info_config.json

# Task profiles
PRODUCT_COPY_FILES += \
    $(COMMON_PATH)/configs/power/powerhint.json:$(TARGET_COPY_OUT_VENDOR)/etc/powerhint.json \
    $(COMMON_PATH)/configs/processgroup/task_profiles.json:$(TARGET_COPY_OUT_VENDOR)/etc/task_profiles.json

# Kernel
PRODUCT_ENABLE_UFFD_GC := true
PRODUCT_SET_DEBUGFS_RESTRICTIONS := true

# Recovery
PRODUCT_COPY_FILES += \
    $(COMMON_PATH)/configs/init/init.recovery.s5e3830.rc:$(TARGET_COPY_OUT_RECOVERY)/root/init.recovery.s5e3830.rc

PRODUCT_PACKAGES += \
    watchdogd.recovery

# OTA
AB_OTA_UPDATER := false


# Partitions
PRODUCT_USE_DYNAMIC_PARTITIONS := true

# Platform
BOARD_SHIPPING_API_LEVEL := 33
PRODUCT_SHIPPING_API_LEVEL := $(BOARD_SHIPPING_API_LEVEL)

# Soong namespaces
PRODUCT_SOONG_NAMESPACES += \
    $(COMMON_PATH) \
    hardware/google/interfaces \
    hardware/google/pixel \
    hardware/google/pixel/pixelstats \
    hardware/google/pixel/power-libperfmgr \
    hardware/google/pixel/thermal \
    hardware/samsung \
    hardware/samsung_slsi-linaro/codec2 \
    hardware/samsung_slsi-linaro/exynos \
    hardware/samsung_slsi-linaro/exynos/cpboot_v3 \
    hardware/samsung_slsi-linaro/exynos/gralloc/gralloc4 \
    hardware/samsung_slsi-linaro/exynos/libaudio/audiohal_comv1 \
    hardware/samsung_slsi-linaro/exynos/libaudio/audiohal_comv1/proxy \
    hardware/samsung_slsi-linaro/graphics

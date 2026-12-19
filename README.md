# Common device tree for Samsung Exynos 850 (s5e3830)

Shared device tree for Samsung Galaxy A14 4G (`a14`), A13 4G (`a13`), and A12s (`a12s`).

**Credits**
- LineageOS (`samsungexynos850`) for `android_device_samsung_a21s-common` (Exynos 850 reference tree, `libinit`, `powerhint.json`, `thermal_info_config.json`, `CarrierSettingsOverlay`, NFC SKU config, radio HAL setup and `sehradiomanager.conf`)
- LineageOS for `android_device_samsung_s5e9925-common` (GKI layout, USB gadget init, GPS init, `releasetools`)
- LineageOS for `android_device_samsung_s5e8825-common` (`task_profiles.json`, `audio/proxy` proxy headers adapted from Maja Błaszczak / Flopster101 / Secondarian, 64-bit audio HAL setup, `a14` `libsec-ril` SMSC shim by Mathias Gluszczynski / Flopster101)
- `exynos1280` (`proprietary_vendor_samsung_m33x`, Maja Błaszczak) for the 64-bit `a13` fingerprint blobs (`M336BXXSDGYJ2`)
- LineageOS for `android_hardware_samsung` (`aidl/health`, `aidl/radio`, `soundbooster`, `SoundBoosterStage`, `Dap`), `android_device_samsung_slsi_sepolicy`, `android_hardware_samsung_slsi_scsc_wifibt_*`, `android_hardware_samsung_slsi-linaro_*` (`abox/main_abox.cpp`, `codec2/vendor.cpp`, `config` Exynos 850 build flags, graphics/HWC/gralloc/codec2/exynos/`audiohal_comv1`), `android_hardware_lineage_generic-ims`, `android_packages_modules_ImsMedia`, `android_packages_apps_Aperture`, and `android_tools_extract-utils`
- Thomas Turner for the `hardware_samsung` radio HAL `RIL_ConvertToUTF8` and `onPhoneDied` patches
- fukiame for the `vendor_lineage` `adb_root`, backuptool and extra cli utils opt-out patches
- the `android_device_huawei_ppa` tree for the `keep-large-clock` feature patches

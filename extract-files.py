#!/usr/bin/env -S PYTHONPATH=../../../tools/extract-utils python3
#
# SPDX-FileCopyrightText: The LineageOS Project
# SPDX-FileCopyrightText: 2026 Langsdorff
# SPDX-License-Identifier: Apache-2.0
#

import os

from extract_utils.fixups_blob import (
    blob_fixup,
    blob_fixups_user_type,
)
from extract_utils.fixups_lib import (
    lib_fixups,
    lib_fixups_user_type,
)
from extract_utils.main import (
    ExtractUtils,
    ExtractUtilsModule,
)

namespace_imports = [
    'device/samsung/s5e3830-common',
    'hardware/samsung',
    'hardware/samsung_slsi-linaro/exynos',
    'hardware/samsung_slsi-linaro/graphics',
]

blob_fixups: blob_fixups_user_type = {
    'vendor/lib/lib_SoundAlive_play_plus_ver400.so': blob_fixup()
        .add_needed('liblog.so'),
    'vendor/lib64/libcodec2_soft_ac4dec.so': blob_fixup()
        .replace_needed('libcodec2_soft_common.so', 'libcodec2_soft_common_sec.so'),
    'vendor/lib64/libcodec2_soft_eac3dec.so': blob_fixup()
        .replace_needed('libcodec2_soft_common.so', 'libcodec2_soft_common_sec.so'),
    'vendor/lib/soundfx/libaudioeffectoffload.so': blob_fixup()
        .replace_needed('libtinyalsa.so', 'libtinyalsa_sec.so'),
    'vendor/lib64/libsensorlistener.so': blob_fixup()
        .replace_needed('libsensorndkbridge.so', 'libsensorndkbridge_sec.so'),
    'vendor/lib64/soundfx/libaudioeffectoffload.so': blob_fixup()
        .replace_needed('libtinyalsa.so', 'libtinyalsa_sec.so'),
    'vendor/lib64/unihal_android.so': blob_fixup()
        .replace_needed('libsensorndkbridge.so', 'libsensorndkbridge_sec.so'),
    # the camera hal never restores emstune if it dies with a session open
    'vendor/bin/hw/vendor.samsung.hardware.camera.provider-service_64': blob_fixup()
        .add_needed('libcamera_provider_shim.s5e3830.so'),
    'vendor/etc/init/vendor.samsung.hardware.camera.provider-service_64.rc': blob_fixup()
        .regex_replace('(?m)^(    task_profiles .*)$', '\\1\n    onrestart write /sys/devices/platform/ems/emstune/req_mode 0'),
    # skip the verify callback logging that reads the X509 struct layout directly
    'vendor/bin/hw/gpsd': blob_fixup()
        .binary_regex_replace(b'\x88\x02\x40\xf9\x76\x03\x40\xf9\x00\x01\x40\xf9', b'\x2b\x00\x00\x14\x76\x03\x40\xf9\x00\x01\x40\xf9'),
    'vendor/lib64/libscaler_hw.unifunc.so': blob_fixup()
        .replace_needed('libcsc.so', 'libcsc_sec.so'),
    ('vendor/bin/tzdaemon', 'vendor/bin/tzts_daemon'): blob_fixup()
        .replace_needed('libuuid.so', 'libext2_uuid.so'),
}  # fmt: skip


def lib_fixup_vendor_suffix(lib: str, partition: str, *args, **kwargs):
    return f'{lib}_{partition}' if partition == 'vendor' else None


def lib_fixup_sec_suffix(lib: str, partition: str, *args, **kwargs):
    return f'{lib}_sec' if partition == 'vendor' else None


lib_fixups: lib_fixups_user_type = {
    **lib_fixups,
    (
        'libaudioroute',
        'libcsc',
        'libexynosscaler',
        'libhwjpeg',
        'libsensorndkbridge',
        'libtinyalsa',
    ): lib_fixup_sec_suffix,
    (
        'libomp',
    ): lib_fixup_vendor_suffix,
}

module = ExtractUtilsModule(
    's5e3830-common',
    'samsung',
    namespace_imports=namespace_imports,
    lib_fixups=lib_fixups,
    blob_fixups=blob_fixups,
)

if __name__ == '__main__':
    utils = ExtractUtils.device(module)
    utils.run()
    root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..'))
    for f in ('Android.mk', 'BoardConfigVendor.mk'):
        p = os.path.join(root, 'vendor/samsung/s5e3830-common', f)
        if os.path.isfile(p):
            os.remove(p)

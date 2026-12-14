//
// SPDX-FileCopyrightText: 2026 Langsdorff
// SPDX-License-Identifier: Apache-2.0
//

#define LOG_TAG "CameraProviderShim"

#include "SamsungCameraTweaks.h"

#include <log/log.h>

#include <algorithm>

namespace samsung_camera_shim {

namespace {

int64_t findBlobDuration(const std::vector<int64_t>& durations, int32_t width, int32_t height) {
    for (size_t i = 0; i + 3 < durations.size(); i += 4) {
        if (durations[i] == kHalPixelFormatBlob && durations[i + 1] == width &&
            durations[i + 2] == height) {
            return durations[i + 3];
        }
    }
    return -1;
}

bool fitsSamsungHighFpsVideoSize(int64_t width, int64_t height, int64_t maxWidth,
                                 int64_t maxHeight) {
    return width * maxHeight == height * maxWidth && width <= maxWidth;
}

}  // namespace

int32_t getSamsungHighFpsVideoSize(const MetadataEditor& meta, uint32_t videoTag,
                                   int32_t* width, int32_t* height) {
    *width = 0;
    *height = 0;
    if (videoTag == 0) return 0;

    camera_metadata_ro_entry_t video{};
    if (!meta.find(videoTag, &video)) return 0;

    int32_t bestFps = 0;
    for (size_t i = 0; i + 5 < video.count; i += 6) {
        const int32_t fps = video.data.i32[i + 3];
        const int64_t area =
                static_cast<int64_t>(video.data.i32[i]) * video.data.i32[i + 1];
        if (fps <= kSamsungDefaultMaxFps || fps < bestFps ||
            (fps == bestFps && area <= static_cast<int64_t>(*width) * *height)) {
            continue;
        }
        bestFps = fps;
        *width = video.data.i32[i];
        *height = video.data.i32[i + 1];
    }
    return bestFps;
}

SamsungCameraInfo parseCameraInfo(const MetadataEditor& meta, const SamsungVendorTags& tags) {
    SamsungCameraInfo info;
    camera_metadata_ro_entry_t activeArray{};
    if (meta.find(ANDROID_SENSOR_INFO_ACTIVE_ARRAY_SIZE, &activeArray) &&
        activeArray.count == 4) {
        info.activeW = activeArray.data.i32[2];
        info.activeH = activeArray.data.i32[3];
    }
    info.highFps = getSamsungHighFpsVideoSize(meta, tags.videoConfigs, &info.videoW, &info.videoH);

    camera_metadata_ro_entry_t sessionEntry{};
    if (meta.find(ANDROID_REQUEST_AVAILABLE_SESSION_KEYS, &sessionEntry)) {
        for (size_t i = 0; i < sessionEntry.count; ++i) {
            if (sessionEntry.data.i32[i] == ANDROID_CONTROL_AE_TARGET_FPS_RANGE) {
                info.origHasFpsSessionKey = true;
                break;
            }
        }
    }
    info.initialized = true;
    return info;
}

bool hasSamsungHighFpsVideoAspect(const SamsungCameraInfo& info, int32_t width, int32_t height) {
    if (info.highFps == 0 || info.videoW <= 0 || info.videoH <= 0) return true;
    const int64_t a = static_cast<int64_t>(width) * info.videoH;
    const int64_t b = static_cast<int64_t>(height) * info.videoW;
    // 1% slack for 16:9 sizes that don't divide evenly, like 4080x2296
    return (a > b ? a - b : b - a) * 100 <= a;
}

bool sessionParamsHaveHighFps(const std::vector<uint8_t>& metadata) {
    MetadataEditor editor;
    camera_metadata_ro_entry_t fpsEntry{};
    return editor.load(metadata) &&
           editor.find(ANDROID_CONTROL_AE_TARGET_FPS_RANGE, &fpsEntry) &&
           fpsEntry.count == 2 && fpsEntry.data.i32[1] > kSamsungDefaultMaxFps;
}

void stripSystemCameraCapability(MetadataEditor& meta) {
    camera_metadata_ro_entry_t capsEntry{};
    if (!meta.find(ANDROID_REQUEST_AVAILABLE_CAPABILITIES, &capsEntry) || capsEntry.count == 0) {
        return;
    }
    std::vector<uint8_t> caps;
    caps.reserve(capsEntry.count);
    bool removed = false;
    for (size_t i = 0; i < capsEntry.count; ++i) {
        if (capsEntry.data.u8[i] == ANDROID_REQUEST_AVAILABLE_CAPABILITIES_SYSTEM_CAMERA) {
            removed = true;
            continue;
        }
        caps.push_back(capsEntry.data.u8[i]);
    }
    if (removed) {
        meta.updateOrAdd(ANDROID_REQUEST_AVAILABLE_CAPABILITIES, caps.data(), caps.size(),
                         sizeof(uint8_t));
    }
}

void addSamsungRemosaicJpegSizes(MetadataEditor& meta, uint32_t pictureTag) {
    if (pictureTag == 0) return;
    camera_metadata_ro_entry_t picture{};
    camera_metadata_ro_entry_t activeArray{};
    camera_metadata_ro_entry_t configsEntry{};
    camera_metadata_ro_entry_t minEntry{};
    camera_metadata_ro_entry_t stallEntry{};
    if (!meta.find(pictureTag, &picture) ||
        !meta.find(ANDROID_SENSOR_INFO_ACTIVE_ARRAY_SIZE, &activeArray) ||
        !meta.find(ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS, &configsEntry) ||
        !meta.find(ANDROID_SCALER_AVAILABLE_MIN_FRAME_DURATIONS, &minEntry) ||
        !meta.find(ANDROID_SCALER_AVAILABLE_STALL_DURATIONS, &stallEntry)) {
        return;
    }
    if (picture.count == 0 || activeArray.count != 4 || configsEntry.count == 0) return;

    const int32_t activeW = activeArray.data.i32[2];
    const int32_t activeH = activeArray.data.i32[3];
    const int64_t activeArea = static_cast<int64_t>(activeW) * activeH;

    std::vector<int32_t> configs(configsEntry.data.i32, configsEntry.data.i32 + configsEntry.count);
    std::vector<int64_t> minDurations(minEntry.data.i64, minEntry.data.i64 + minEntry.count);
    std::vector<int64_t> stallDurations(stallEntry.data.i64,
                                        stallEntry.data.i64 + stallEntry.count);

    const int64_t refMin = findBlobDuration(minDurations, activeW, activeH);
    const int64_t refStall = findBlobDuration(stallDurations, activeW, activeH);
    if (refMin < 0 || refStall < 0) return;

    bool added = false;
    for (size_t i = 0; i + 3 < picture.count; i += 4) {
        const int32_t format = picture.data.i32[i];
        const int32_t width = picture.data.i32[i + 1];
        const int32_t height = picture.data.i32[i + 2];
        const int32_t direction = picture.data.i32[i + 3];
        if (format != kHalPixelFormatBlob ||
            direction != ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS_OUTPUT) {
            continue;
        }
        const int64_t area = static_cast<int64_t>(width) * height;
        if (area <= activeArea ||
            static_cast<int64_t>(width) * activeH != static_cast<int64_t>(height) * activeW) {
            continue;
        }
        if (findBlobDuration(minDurations, width, height) >= 0) continue;

        const double scale = static_cast<double>(area) / activeArea;
        int64_t minDuration = static_cast<int64_t>(refMin * scale);
        if (minDuration <= kHighResolutionMinFrameDurationNs) {
            minDuration = kHighResolutionMinFrameDurationNs + 1;
        }
        configs.insert(configs.end(), {format, width, height, direction});
        minDurations.insert(minDurations.end(), {format, width, height, minDuration});
        stallDurations.insert(stallDurations.end(),
                              {format, width, height, static_cast<int64_t>(refStall * scale)});
        ALOGI("exposing %dx%d jpeg from samsung picture configurations", width, height);
        added = true;
    }
    if (!added) return;

    meta.updateOrAdd(ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS, configs.data(), configs.size(),
                     sizeof(int32_t));
    meta.updateOrAdd(ANDROID_SCALER_AVAILABLE_MIN_FRAME_DURATIONS, minDurations.data(),
                     minDurations.size(), sizeof(int64_t));
    meta.updateOrAdd(ANDROID_SCALER_AVAILABLE_STALL_DURATIONS, stallDurations.data(),
                     stallDurations.size(), sizeof(int64_t));

    // BURST_CAPTURE keeps sub-20fps sizes out of getOutputSizes(); apps opt in via high res.
    camera_metadata_ro_entry_t capsEntry{};
    std::vector<uint8_t> caps;
    if (meta.find(ANDROID_REQUEST_AVAILABLE_CAPABILITIES, &capsEntry)) {
        caps.assign(capsEntry.data.u8, capsEntry.data.u8 + capsEntry.count);
    }
    if (std::find(caps.begin(), caps.end(),
                  ANDROID_REQUEST_AVAILABLE_CAPABILITIES_BURST_CAPTURE) == caps.end()) {
        caps.push_back(ANDROID_REQUEST_AVAILABLE_CAPABILITIES_BURST_CAPTURE);
        meta.updateOrAdd(ANDROID_REQUEST_AVAILABLE_CAPABILITIES, caps.data(), caps.size(),
                         sizeof(uint8_t));
    }
}

void addSamsungHighFpsVideoRanges(MetadataEditor& meta, const SamsungCameraInfo& info) {
    if (info.highFps <= kSamsungDefaultMaxFps) return;

    camera_metadata_ro_entry_t rangesEntry{};
    camera_metadata_ro_entry_t minEntry{};
    if (!meta.find(ANDROID_CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES, &rangesEntry) ||
        !meta.find(ANDROID_SCALER_AVAILABLE_MIN_FRAME_DURATIONS, &minEntry) ||
        rangesEntry.count == 0 || minEntry.count == 0) {
        return;
    }

    std::vector<int32_t> ranges(rangesEntry.data.i32, rangesEntry.data.i32 + rangesEntry.count);
    bool hasRange = false;
    for (size_t i = 0; i + 1 < ranges.size(); i += 2) {
        if (ranges[i] == info.highFps && ranges[i + 1] == info.highFps) {
            hasRange = true;
            break;
        }
    }
    if (!hasRange) {
        ranges.insert(ranges.end(), {info.highFps, info.highFps});
    }

    const int64_t frameDuration = 1000000000LL / info.highFps;
    std::vector<int64_t> minDurations(minEntry.data.i64, minEntry.data.i64 + minEntry.count);
    for (size_t i = 0; i + 3 < minDurations.size(); i += 4) {
        if (minDurations[i] != kHalPixelFormatImplDefined &&
            minDurations[i] != kHalPixelFormatYCbCr420_888) {
            continue;
        }
        if (!fitsSamsungHighFpsVideoSize(minDurations[i + 1], minDurations[i + 2], info.videoW,
                                         info.videoH)) {
            continue;
        }
        minDurations[i + 3] = std::min(minDurations[i + 3], frameDuration);
    }

    meta.updateOrAdd(ANDROID_CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES, ranges.data(), ranges.size(),
                     sizeof(int32_t));
    meta.updateOrAdd(ANDROID_SCALER_AVAILABLE_MIN_FRAME_DURATIONS, minDurations.data(),
                     minDurations.size(), sizeof(int64_t));

    // Expose AE_TARGET_FPS_RANGE as a session key so cameraserver reconfigures cleanly on 60->30 drops.
    if (!info.origHasFpsSessionKey) {
        camera_metadata_ro_entry_t sessionEntry{};
        std::vector<int32_t> sessionKeys;
        if (meta.find(ANDROID_REQUEST_AVAILABLE_SESSION_KEYS, &sessionEntry)) {
            sessionKeys.assign(sessionEntry.data.i32, sessionEntry.data.i32 + sessionEntry.count);
        }
        if (std::find(sessionKeys.begin(), sessionKeys.end(),
                      ANDROID_CONTROL_AE_TARGET_FPS_RANGE) == sessionKeys.end()) {
            sessionKeys.push_back(ANDROID_CONTROL_AE_TARGET_FPS_RANGE);
            meta.updateOrAdd(ANDROID_REQUEST_AVAILABLE_SESSION_KEYS, sessionKeys.data(),
                             sessionKeys.size(), sizeof(int32_t));
        }
    }

    ALOGI("exposing %d fps video up to %dx%d from samsung video configurations", info.highFps,
          info.videoW, info.videoH);
}

void sanitizeSessionParams(std::vector<uint8_t>& metadata, const SamsungCameraInfo& info,
                           uint32_t cameraClientTag, int64_t maxOutputArea) {
    const bool needRemosaic =
            cameraClientTag != 0 && info.activeW > 0 && info.activeH > 0 &&
            maxOutputArea > static_cast<int64_t>(info.activeW) * info.activeH;
    const bool needStripFps = !info.origHasFpsSessionKey && info.highFps > kSamsungDefaultMaxFps;
    if (!needRemosaic && !needStripFps) return;

    MetadataEditor editor;
    if (needRemosaic) {
        if (!editor.loadOrCreate(metadata)) return;
    } else {
        if (!editor.load(metadata)) return;
    }

    if (needStripFps) {
        editor.erase(ANDROID_CONTROL_AE_TARGET_FPS_RANGE);
    }
    if (needRemosaic) {
        const int32_t client = 1;
        if (!editor.updateOrAdd(cameraClientTag, &client, 1, sizeof(int32_t))) {
            ALOGW("failed to set samsung.android.control.cameraClient");
        }
    }
    metadata = editor.toBytes();
}

}  // namespace samsung_camera_shim

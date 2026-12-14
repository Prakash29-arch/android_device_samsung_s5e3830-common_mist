//
// SPDX-FileCopyrightText: 2026 Langsdorff
// SPDX-License-Identifier: Apache-2.0
//

#pragma once

#include "MetadataEditor.h"

#include <cstdint>
#include <vector>

namespace samsung_camera_shim {

constexpr int32_t kHalPixelFormatBlob = 0x21;
constexpr int32_t kHalPixelFormatImplDefined = 0x22;
constexpr int32_t kHalPixelFormatYCbCr420_888 = 0x23;
constexpr int64_t kHighResolutionMinFrameDurationNs = 50000000;
constexpr int32_t kSamsungDefaultMaxFps = 30;

struct SamsungVendorTags {
    uint32_t pictureStreamConfigs = 0;
    uint32_t videoConfigs = 0;
    uint32_t cameraClient = 0;
};

struct SamsungCameraInfo {
    int32_t activeW = 0;
    int32_t activeH = 0;
    int32_t videoW = 0;
    int32_t videoH = 0;
    int32_t highFps = 0;
    bool origHasFpsSessionKey = false;
    bool initialized = false;
};

int32_t getSamsungHighFpsVideoSize(const MetadataEditor& meta, uint32_t videoTag,
                                   int32_t* width, int32_t* height);

SamsungCameraInfo parseCameraInfo(const MetadataEditor& meta, const SamsungVendorTags& tags);

bool hasSamsungHighFpsVideoAspect(const SamsungCameraInfo& info, int32_t width, int32_t height);

bool sessionParamsHaveHighFps(const std::vector<uint8_t>& metadata);

void stripSystemCameraCapability(MetadataEditor& meta);

void addSamsungRemosaicJpegSizes(MetadataEditor& meta, uint32_t pictureTag);

void addSamsungHighFpsVideoRanges(MetadataEditor& meta, const SamsungCameraInfo& info);

void sanitizeSessionParams(std::vector<uint8_t>& metadata, const SamsungCameraInfo& info,
                           uint32_t cameraClientTag, int64_t maxOutputArea);

}  // namespace samsung_camera_shim

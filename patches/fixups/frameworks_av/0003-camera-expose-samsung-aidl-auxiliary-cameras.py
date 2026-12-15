# MistOS fixup: this tree's getSystemCameraKind() already returns PUBLIC for everything but secure cameras,
# so the first hunk of the patch (drop the SYSTEM_ONLY_CAMERA loop) has nothing to do.
import re, sys

path = "services/camera/libcameraservice/common/CameraProviderManager.cpp"
s = open(path).read()
m = re.search(r"DeviceInfo3::getSystemCameraKind\(\) \{.*?\n\}\n", s, re.S)
if not m:
    sys.exit("fixup: getSystemCameraKind() not found")
if "SYSTEM_ONLY_CAMERA" in m.group(0):
    sys.exit("fixup: getSystemCameraKind() still returns SYSTEM_ONLY_CAMERA, port the hunk by hand")

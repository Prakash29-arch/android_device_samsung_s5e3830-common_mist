# MistOS fixup: config/common.mk differs from the tree this patch was written for.
# instead of wrapping the adb_root package in place, drop it again at the end of the file when the device
# sets TARGET_EXCLUDE_ADB_ROOT, which gives the same result whatever surrounds it.
import sys

path = "config/common.mk"
s = open(path).read()
if "TARGET_EXCLUDE_ADB_ROOT" in s:
    sys.exit(0)  # already there
if "adb_root" not in s:
    sys.exit("fixup: adb_root is not mentioned in %s" % path)
if not s.endswith("\n"):
    s += "\n"
s += """
# a device can opt out of adb_root
ifeq ($(TARGET_EXCLUDE_ADB_ROOT),true)
PRODUCT_PACKAGES := $(filter-out adb_root,$(PRODUCT_PACKAGES))
endif
"""
open(path, "w").write(s)

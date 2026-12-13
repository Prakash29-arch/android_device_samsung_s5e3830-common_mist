# MistOS fixup: KeyguardClockRepository has no matching context for the getKeepLargeClock() helper.
import sys

path = "packages/SystemUI/src/com/android/systemui/keyguard/data/repository/KeyguardClockRepository.kt"
old = "    private fun getClockSize(): ClockSizeSetting {\n"
new = """    private fun getKeepLargeClock(): Boolean {
        return secureSettings.getIntForUser(KEEP_LARGE_CLOCK, 0, UserHandle.USER_CURRENT) != 0
    }

""" + old
s = open(path).read()
if "private fun getKeepLargeClock()" in s:
    sys.exit(0)
if s.count(old) != 1:
    sys.exit("fixup: no match in %s (%d)" % (path, s.count(old)))
open(path, "w").write(s.replace(old, new))

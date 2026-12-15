# MistOS fixup: the wallpaper cropper and ImageWallpaper differ from the tree this patch was written for.
# runs after "git apply --reject" has applied every hunk that fits, fixes the rest and exits 1 on any mismatch.
import sys

def sub(path, old, new, done):
    s = open(path).read()
    if done in s:
        return  # this hunk of the patch applied cleanly
    if s.count(old) != 1:
        sys.exit("fixup: no match in %s (%d), %s" % (path, s.count(old), old.splitlines()[0].strip()))
    open(path, "w").write(s.replace(old, new))

C = "services/core/java/com/android/server/wallpaper/WallpaperCropper.java"
I = "packages/SystemUI/src/com/android/systemui/wallpapers/ImageWallpaper.java"

sub(C, """            float sampleSize = Float.MAX_VALUE;
            // If all crops for all orientations have more width and height in pixel
            // than the display for this orientation, downsample the image
            for (int i = 0; i < defaultCrops.size(); i++) {
                int orientation = defaultCrops.keyAt(i);
                Rect crop = defaultCrops.valueAt(i);
                Point displayForThisOrientation = mWallpaperDisplayHelper
                        .getDefaultDisplaySizes().get(orientation);
                if (displayForThisOrientation == null) continue;
                float sampleSizeForThisOrientation = Math.max(1f, Math.min(
                        (float) crop.width() / displayForThisOrientation.x,
                        (float) crop.height() / displayForThisOrientation.y));
                sampleSize = Math.min(sampleSize, sampleSizeForThisOrientation);
            }
""", """            float sampleSize = Float.MAX_VALUE;
            Rect portraitCrop = defaultCrops.get(ORIENTATION_PORTRAIT);
            Point portraitDisplay = mWallpaperDisplayHelper.getDefaultDisplaySizes()
                    .get(ORIENTATION_PORTRAIT);
            // the dpu can't scale layers, so fit the portrait crop to the display 1:1
            final boolean fitPortrait = portraitCrop != null && portraitDisplay != null;
            if (fitPortrait) {
                sampleSize = Math.min(
                        (float) portraitCrop.width() / portraitDisplay.x,
                        (float) portraitCrop.height() / portraitDisplay.y);
            } else {
                // If all crops for all orientations have more width and height in pixel
                // than the display for this orientation, downsample the image
                for (int i = 0; i < defaultCrops.size(); i++) {
                    int orientation = defaultCrops.keyAt(i);
                    Rect crop = defaultCrops.valueAt(i);
                    Point displayForThisOrientation = mWallpaperDisplayHelper
                            .getDefaultDisplaySizes().get(orientation);
                    if (displayForThisOrientation == null) continue;
                    float sampleSizeForThisOrientation = Math.max(1f, Math.min(
                            (float) crop.width() / displayForThisOrientation.x,
                            (float) crop.height() / displayForThisOrientation.y));
                    sampleSize = Math.min(sampleSize, sampleSizeForThisOrientation);
                }
            }
""", "final boolean fitPortrait")

sub(C, """            sampleSize = Math.max(sampleSize, Math.max(minimumSampleSize, runtimeSampleSize));
            needScale = sampleSize > 1f;
""", """            float minSample = Math.max(minimumSampleSize, runtimeSampleSize);
            if (minSample > 1f) {
                sampleSize = Math.max(sampleSize, minSample);
            }
            // a few pixels larger than the display, rounding must not leave it smaller
            if (fitPortrait) sampleSize *= 0.999f;
            needScale = sampleSize != 1f;
""", "needScale = sampleSize != 1f;")

sub(I, "canvas.drawBitmap(processedBitmap, null, dest, null);",
       "canvas.drawBitmap(processedBitmap, null, dest, new Paint(Paint.FILTER_BITMAP_FLAG));",
       "new Paint(Paint.FILTER_BITMAP_FLAG)")

# this ImageWallpaper already imports Paint, drop the copy the patch adds
imp = "import android.graphics.Paint;\n"
s = open(I).read()
if s.count(imp) > 1:
    first = s.index(imp) + len(imp)
    s = s[:first] + s[first:].replace(imp, "")
    open(I, "w").write(s)

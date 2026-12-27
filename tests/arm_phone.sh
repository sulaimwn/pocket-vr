#!/usr/bin/env bash
# Android itself in a container, on a machine whose processor is a phone's (64-bit ARM), without an emulator: tests/arm_phone.sh arm-14
# The app for phones runs there as it is, with the half of the translator that phones use. Only the graphics are drawn in software.
# open_test.py finds it with ANDROID_SERIAL=localhost:15555.
set -euo pipefail
case ${1:-arm-14} in
  arm-14) image=redroid/redroid@sha256:0a611199ba2e0b5d60af39b3327a517f6407231f4352114ed3bd3cbfe2be69aa ;;  # 14.0.0_64only-latest, of May 2024
  *) image=redroid/redroid:${1#arm-}.0.0_64only-latest ;;
esac
sudo modprobe binder_linux devices="binder,hwbinder,vndbinder"
sudo apt-get update -q > /dev/null; sudo apt-get install -y -q adb python3-pil > /dev/null
# A phone's storage takes "Main" and "main" for the same; games count on it.
truncate -s 40G ~/storage.img; mkfs.ext4 -q -O casefold -E encoding=utf8 ~/storage.img; mkdir -p ~/data/media
sudo mount -o loop ~/storage.img ~/data/media; sudo rmdir ~/data/media/lost+found; sudo chattr +F ~/data/media
export ANDROID_SERIAL=localhost:15555
# Now and then the service that hands out memory for pictures does not start, and every program that draws ends, Android's own as well.
for turn in 1 2 3; do
  docker run -d --name phone --privileged -v ~/data:/data -p 15555:5555 "$image" \
    androidboot.redroid_width=720 androidboot.redroid_height=1560 androidboot.redroid_dpi=280 androidboot.redroid_fps=60 androidboot.redroid_gpu_mode=guest
  for _ in $(seq 120); do
    adb connect localhost:15555 > /dev/null || true
    up=$(adb shell getprop sys.boot_completed 2> /dev/null || true); [ "$up" = 1 ] && break; sleep 2
  done
  [ "$up" = 1 ] || { docker logs phone 2>&1 | tail -50; echo "::error::Android did not start"; exit 1; }
  sleep 6
  [ "$(adb shell logcat -d | grep -c 'Failed to load matching allocator' || true)" = 0 ] && break
  [ "$turn" = 3 ] && { echo "::error::Android has no memory for pictures"; exit 1; }
  echo "::warning::Android has no memory for pictures: once more"; adb disconnect > /dev/null; docker rm -f phone > /dev/null
done
adb shell 'settings put system accelerometer_rotation 0; settings put system user_rotation 0
  getprop ro.build.version.release; getprop ro.product.cpu.abilist; dumpsys SurfaceFlinger | grep -E "^GLES" | cut -c1-200'
[ "$(adb shell 'mkdir -p /sdcard/Try && echo it > /sdcard/Try/a && cat /sdcard/try/A' | tr -d '\r')" = it ] || echo "::warning::this phone's storage tells Main from main, as no real one does"
docker images --digests | tail -1

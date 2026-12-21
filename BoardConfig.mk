#
# Copyright (C) 2025 The Android Open Source Project
# Copyright (C) 2025 SebaUbuntu's TWRP device tree generator
#
# SPDX-License-Identifier: Apache-2.0
#

DEVICE_PATH := device/onyx/Poke5S

# For building with minimal manifest
ALLOW_MISSING_DEPENDENCIES := true

# A/B
AB_OTA_UPDATER := true
AB_OTA_PARTITIONS += \
    system_ext \
    product \
    system \
    vendor
BOARD_USES_RECOVERY_AS_BOOT := false

# Architecture
TARGET_ARCH := arm64
TARGET_ARCH_VARIANT := armv8-a
TARGET_CPU_ABI := arm64-v8a
TARGET_CPU_ABI2 := 
TARGET_CPU_VARIANT := generic
TARGET_CPU_VARIANT_RUNTIME := generic

TARGET_2ND_ARCH := arm
TARGET_2ND_ARCH_VARIANT := armv7-a-neon
TARGET_2ND_CPU_ABI := armeabi-v7a
TARGET_2ND_CPU_ABI2 := armeabi
TARGET_2ND_CPU_VARIANT := generic
TARGET_2ND_CPU_VARIANT_RUNTIME := cortex-a9

# APEX
OVERRIDE_TARGET_FLATTEN_APEX := true

# Bootloader
TARGET_BOOTLOADER_BOARD_NAME := bengal
TARGET_NO_BOOTLOADER := true

# Kernel
BOARD_BOOTIMG_HEADER_VERSION := 2
BOARD_KERNEL_BASE := 0x00000000
BOARD_KERNEL_CMDLINE := console=ttyMSM0,115200n8 earlycon=msm_geni_serial,0x4a90000 androidboot.hardware=qcom androidboot.console=ttyMSM0 androidboot.memcg=1 lpm_levels.sleep_disabled=1 video=vfb:640x400,bpp=32,memsize=3072000 msm_rtb.filter=0x237 service_locator.enable=1 swiotlb=2048 loop.max_part=7 buildvariant=user
BOARD_KERNEL_PAGESIZE := 4096
BOARD_RAMDISK_OFFSET := 0x01000000
BOARD_KERNEL_TAGS_OFFSET := 0x00000100
BOARD_MKBOOTIMG_ARGS += --header_version $(BOARD_BOOTIMG_HEADER_VERSION)
BOARD_MKBOOTIMG_ARGS += --ramdisk_offset $(BOARD_RAMDISK_OFFSET)
BOARD_MKBOOTIMG_ARGS += --tags_offset $(BOARD_KERNEL_TAGS_OFFSET)
BOARD_KERNEL_IMAGE_NAME := Image
BOARD_INCLUDE_DTB_IN_BOOTIMG := true
BOARD_KERNEL_SEPARATED_DTBO := true
TARGET_KERNEL_CONFIG := Poke5S_defconfig
TARGET_KERNEL_SOURCE := kernel/onyx/Poke5S

# Kernel - prebuilt
TARGET_FORCE_PREBUILT_KERNEL := true
ifeq ($(TARGET_FORCE_PREBUILT_KERNEL),true)
TARGET_PREBUILT_KERNEL := $(DEVICE_PATH)/prebuilt/kernel
TARGET_PREBUILT_DTB := $(DEVICE_PATH)/prebuilt/dtb.img
BOARD_MKBOOTIMG_ARGS += --dtb $(TARGET_PREBUILT_DTB)
BOARD_INCLUDE_DTB_IN_BOOTIMG := 
BOARD_PREBUILT_DTBOIMAGE := $(DEVICE_PATH)/prebuilt/dtbo.img
BOARD_KERNEL_SEPARATED_DTBO := 
# The stock recovery image embeds the DTBO inside boot.img rather than relying
# on the dtbo partition being readable at recovery boot. Verified against the
# 9008 dump: original recovery_a.bin has recovery_dtbo_size=192929 at
# offset 23539712, and those bytes are byte-identical to prebuilt/dtbo.img
# (sha256 cb2fdc60...104d52).
#
# Without this, the recovery bootloader never gets the overlay that enables
# qcom,mdss_dsi_ctrl1/phy1 and the onyx EPDC panel node. In that case
# 5e00000.qcom,mdss_mdp never probes: there is no /dev/dri/card0 and no
# /dev/fb0, which is exactly the "cannot find/open a drm device" plus
# "cannot open fb0" pair seen in the recovery dmesg.
BOARD_INCLUDE_RECOVERY_DTBO := true
endif

# Partitions
BOARD_FLASH_BLOCK_SIZE := 262144 # (BOARD_KERNEL_PAGESIZE * 64)
BOARD_BOOTIMAGE_PARTITION_SIZE := 100663296
BOARD_RECOVERYIMAGE_PARTITION_SIZE := 100663296
BOARD_HAS_LARGE_FILESYSTEM := true
BOARD_SYSTEMIMAGE_PARTITION_TYPE := ext4
BOARD_USERDATAIMAGE_FILE_SYSTEM_TYPE := ext4
BOARD_VENDORIMAGE_FILE_SYSTEM_TYPE := ext4
TARGET_COPY_OUT_VENDOR := vendor
BOARD_SUPER_PARTITION_SIZE := 9126805504 # TODO: Fix hardcoded value
BOARD_SUPER_PARTITION_GROUPS := onyx_dynamic_partitions
BOARD_ONYX_DYNAMIC_PARTITIONS_PARTITION_LIST := system system_ext vendor product
BOARD_ONYX_DYNAMIC_PARTITIONS_SIZE := 9122611200 # TODO: Fix hardcoded value

# Platform
TARGET_BOARD_PLATFORM := bengal

# Recovery pixel format.
#
# The vendor EPDC framebuffer is created by the kernel as
#     301x769@AB24   (fourcc 'AB24' == DRM_FORMAT_ABGR8888)
# verified in dmesg:
#     create framebuffer: ... (301x769@AB24) pixel_format[875708993] stride[1204]
#
# minui's Soong wrapper (bootable/recovery/minuitwrp/libminuitwrp_defaults.go)
# maps the *force* variable like this:
#     TARGET_RECOVERY_FORCE_PIXEL_FORMAT := RGBA_8888 -> -DRECOVERY_RGBA
#         -> graphics_drm.cpp: format = DRM_FORMAT_ABGR8888      ('AB24')  <-- want
#     TARGET_RECOVERY_FORCE_PIXEL_FORMAT := RGBX_8888 -> -DRECOVERY_RGBX
#         -> format = DRM_FORMAT_XBGR8888                        ('XB24')
#
# and the plain variable like this:
#     TARGET_RECOVERY_PIXEL_FORMAT := ABGR_8888 -> -DRECOVERY_ABGR
#         -> format = DRM_FORMAT_RGBA8888                        ('RA24')  <-- wrong
#
# The names are inverted relative to the fourcc values, which is exactly what an
# earlier build hit: it set ABGR_8888, the driver created an 'RA24' buffer and the
# channel order did not match the panel's 'AB24' scanout, producing a white screen
# at full brightness while the DSI link itself worked fine.
#
# Use the force variable so the compiled-in format is DRM_FORMAT_ABGR8888.
TARGET_RECOVERY_FORCE_PIXEL_FORMAT := RGBA_8888
TARGET_USERIMAGES_USE_EXT4 := true
TARGET_USERIMAGES_USE_F2FS := true

# Security patch level
VENDOR_SECURITY_PATCH := 2021-08-01

# Verified Boot
BOARD_AVB_ENABLE := true
BOARD_AVB_MAKE_VBMETA_IMAGE_ARGS += --flags 3

# Hack: prevent anti rollback
PLATFORM_SECURITY_PATCH := 2099-12-31
VENDOR_SECURITY_PATCH := 2099-12-31
PLATFORM_VERSION := 16.1.0

# TWRP Configuration
TW_THEME := portrait_hdpi
TW_EXTRA_LANGUAGES := true
# Do not blank on boot: the panel is e-ink, and an EPDC blank/powerdown leaves
# the display showing nothing until a full waveform refresh is triggered.
TW_NO_SCREEN_BLANK := true
TW_INPUT_BLACKLIST := "hbtp_vm"
TW_USE_TOOLBOX := true
TW_INCLUDE_REPACKTOOLS := true
# Verified on-device: msm-drm registers one backlight device per connector and
# the real EPDC panel is the SECOND one:
#   panel0-backlight -> dummy td4330 panel (DSI-1), value 13, Android-disabled
#   panel1-backlight -> EPDC panel (DSI-2), value 255, the visible screen
# Writing panel0-brightness leaves the real panel dark, which is one of the
# reasons earlier builds came up to a black screen.
TW_BRIGHTNESS_PATH := "/sys/class/backlight/panel1-backlight/brightness"
TW_MAX_BRIGHTNESS := 255
TW_DEFAULT_BRIGHTNESS := 255
TW_INCLUDE_NTFS_3G := true
TW_HAS_EDL_MODE := true
TW_EXCLUDE_TWRPAPP := true
TARGET_USES_MKE2FS := true

# Display: the e-ink panel sits on DSI1 (secondary) and is driven by
# onyx_epdc_fb -> msm-drm. libminuitwrp derives HAS_DRM from external/libdrm,
# so no manual HAS_DRM flag is needed.
BOARD_USES_DRM := true

# Stock vendor fstab is a v2 fstab; fs_mgr and TWRP both parse this copy.
# TWRP-only display/backup flags are in recovery/root/system/etc/twrp.flags.
TARGET_RECOVERY_FSTAB := $(DEVICE_PATH)/recovery/root/system/etc/recovery.fstab

# Debug
TWRP_INCLUDE_LOGCAT := true
TARGET_USES_LOGD := true

TW_DEVICE_VERSION := NSZ

# FBEv2 with hardware wrapped keys (QSEECom + Keymaster 4.1)
TW_INCLUDE_CRYPTO := true
TW_INCLUDE_CRYPTO_FBE := true
TW_INCLUDE_FBE_METADATA_DECRYPT := true
BOARD_USES_METADATA_PARTITION := true
BOARD_USES_QCOM_FBE_DECRYPTION := true



TARGET_RECOVERY_DEVICE_MODULES += \
    android.hidl.allocator@1.0 \
    android.hidl.memory@1.0 \
    android.hidl.memory.token@1.0 \
    libdmabufheap \
    libhidlmemory \
    libnetutils \
    libion \
    vendor.display.config@1.0 \
    vendor.display.config@2.0 \
    libdebuggerd_client

RECOVERY_LIBRARY_SOURCE_FILES += \
    $(TARGET_OUT_SHARED_LIBRARIES)/android.hidl.allocator@1.0.so \
    $(TARGET_OUT_SHARED_LIBRARIES)/android.hidl.memory@1.0.so \
    $(TARGET_OUT_SHARED_LIBRARIES)/android.hidl.memory.token@1.0.so \
    $(TARGET_OUT_SHARED_LIBRARIES)/libdmabufheap.so \
    $(TARGET_OUT_SHARED_LIBRARIES)/libhidlmemory.so \
    $(TARGET_OUT_SHARED_LIBRARIES)/libnetutils.so \
    $(TARGET_OUT_SHARED_LIBRARIES)/libion.so \
    $(TARGET_OUT_SHARED_LIBRARIES)/libdebuggerd_client.so \
    $(TARGET_OUT_SHARED_LIBRARIES)/vendor.display.config@1.0.so \
    $(TARGET_OUT_SHARED_LIBRARIES)/vendor.display.config@2.0.so
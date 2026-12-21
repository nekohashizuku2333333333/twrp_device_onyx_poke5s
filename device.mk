#
# Device package list for Onyx Poke5S (bengal / SM6115)
#
# SPDX-License-Identifier: Apache-2.0
#

LOCAL_PATH := device/onyx/Poke5S

# Dynamic partitions: the stock super partition uses onyx_dynamic_partitions.
PRODUCT_USE_DYNAMIC_PARTITIONS := true

# A/B with a dynamic super partition.
AB_OTA_POSTINSTALL_CONFIG += \
    RUN_POSTINSTALL_system=true \
    POSTINSTALL_PATH_system=system/bin/otapreopt_script \
    FILESYSTEM_TYPE_system=ext4 \
    POSTINSTALL_OPTIONAL_system=true

# Boot control / fastbootd / OTA
PRODUCT_PACKAGES += \
    android.hardware.boot@1.0-impl \
    android.hardware.boot@1.0-service \
    android.hardware.fastboot@1.0-impl-mock \
    android.hardware.fastboot@1.0-impl-mock.recovery \
    fastbootd \
    libgptutils \
    otapreopt_script \
    cppreopts.sh \
    update_engine \
    update_verifier \
    update_engine_sideload

# FBEv2 decryption helpers. These install init.recovery.qcom_decrypt.rc and
# the relinked keymaster/qseecom binaries used by wrapped keys.
PRODUCT_PACKAGES_ENG += \
    qcom_decrypt \
    qcom_decrypt_fbe

# Display. The composer service is not used by TWRP itself, but the QTI
# display config interfaces are needed by the vendor composer libraries that
# are shipped in recovery/root.
PRODUCT_SOONG_NAMESPACES += \
    vendor/qcom/opensource/commonsys-intf/display

TW_EXCLUDE_APEX := true
PRODUCT_SHIPPING_API_LEVEL := 30

TARGET_RECOVERY_DEVICE_MODULES += \
    libion \
    libandroidicu \
    libdisplayconfig.qti \
    vendor.display.config@1.0 \
    vendor.display.config@2.0

RECOVERY_LIBRARY_SOURCE_FILES += \
    $(TARGET_OUT_SHARED_LIBRARIES)/libion.so \
    $(TARGET_OUT_SHARED_LIBRARIES)/libandroidicu.so \
    $(TARGET_OUT_SYSTEM_EXT_SHARED_LIBRARIES)/libdisplayconfig.qti.so \
    $(TARGET_OUT_SYSTEM_EXT_SHARED_LIBRARIES)/vendor.display.config@1.0.so \
    $(TARGET_OUT_SYSTEM_EXT_SHARED_LIBRARIES)/vendor.display.config@2.0.so
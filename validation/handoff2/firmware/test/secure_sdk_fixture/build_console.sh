#!/usr/bin/env bash
# Invoked inside the pinned ESP-IDF CI container with disposable fixture files.
set -euo pipefail

cd "$1"
cp console.cmake main/CMakeLists.txt
cat sdkconfig.defaults sdkconfig.console.defaults > sdkconfig.console.combined
idf.py -B build-console -DIDF_TARGET=esp32 -DSDKCONFIG=sdkconfig.console \
    -DSDKCONFIG_DEFAULTS=sdkconfig.console.combined \
    -DH2_BUILD_CONSOLE=ON build size-components
for config in CONFIG_SECURE_BOOT_V2_ENABLED CONFIG_SECURE_FLASH_ENCRYPTION_MODE_RELEASE \
    CONFIG_NVS_ENCRYPTION CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE CONFIG_AUTOSTART_ARDUINO \
    CONFIG_MBEDTLS_PSK_MODES CONFIG_MBEDTLS_KEY_EXCHANGE_PSK; do
    grep -Fx "$config=y" sdkconfig.console
done
espsecure.py verify_signature --version 2 --keyfile public.pem build-console/bootloader/bootloader.bin
espsecure.py verify_signature --version 2 --keyfile public.pem build-console/h2_secure_sdk_fixture.bin
python /source/scripts/h2_secure_image_fit.py --bootloader build-console/bootloader/bootloader.bin \
    --application build-console/h2_secure_sdk_fixture.bin \
    --layout partitions_amuslate_secure_rev3_review_4mb.csv --table-offset 0xc000
printf '%s\n' H2_SECURE_SDK_CONSOLE_BUILD_PASS

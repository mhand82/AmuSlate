# Compile the current headless console as an ESP-IDF Arduino component.
idf_component_register(
    SRC_DIRS "/source/src" "/source/src/core" "/source/src/hal"
    INCLUDE_DIRS "/source/include" "/deps/ArduinoJson/src"
    REQUIRES arduino esp_littlefs nvs_flash
)
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_17)
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    ARDUINOJSON_POOL_CAPACITY=64
    AMUSLATE_TARGET_ESP32_WROOM_32D=1
    AMUSLATE_HAS_PSRAM=0
)

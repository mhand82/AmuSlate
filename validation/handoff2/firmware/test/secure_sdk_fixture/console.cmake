# Compile the current headless console as an ESP-IDF Arduino component.
file(GLOB console_sources CONFIGURE_DEPENDS "/source/src/core/*.cpp" "/source/src/hal/*.cpp")
idf_component_register(
    SRCS "/source/src/main.cpp" ${console_sources}
    INCLUDE_DIRS "/source/include" "/deps/ArduinoJson/src"
    REQUIRES arduino esp_littlefs nvs_flash
)
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_17)
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    ARDUINOJSON_POOL_CAPACITY=64
    AMUSLATE_TARGET_ESP32_WROOM_32D=1
    AMUSLATE_HAS_PSRAM=0
)

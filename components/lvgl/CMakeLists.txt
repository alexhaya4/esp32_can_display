file(GLOB_RECURSE SOURCES 
    lvgl/src/*.c 
    lvgl/src/*/*.c 
    lvgl/src/*/*/*.c 
    lvgl/src/*/*/*/*.c
    port/*.c
)

idf_component_register(
    SRCS ${SOURCES}
    INCLUDE_DIRS 
        "lvgl" 
        "lvgl/src" 
        "port"
    REQUIRES 
        esp_timer
        driver
        esp_lcd
)

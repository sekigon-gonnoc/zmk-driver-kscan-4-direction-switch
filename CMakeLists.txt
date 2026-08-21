if(CONFIG_ZMK_KSCAN_4_DIRECTION_SWITCH_DRIVER)
    zephyr_library()
    zephyr_library_sources(src/kscan_4_direction_switch.c)
endif()

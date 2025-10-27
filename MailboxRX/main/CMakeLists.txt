idf_component_register(SRCS "main.cpp"
                      INCLUDE_DIRS "."
                      REQUIRES esp-zigbee-lib led_strip nvs_flash driver)
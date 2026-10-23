idf_component_register(SRCS "main.cpp" "clock.cpp" "packet.cpp"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES esp_timer)

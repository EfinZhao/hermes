idf_component_register(SRCS "main.cpp" "clock.cpp" "link_loopback.cpp" "link_udp.cpp" "network.cpp" "packet.cpp" "packetizer.cpp" "pipeline.cpp" "stream.cpp"
                            "translator.cpp" "sources/can_source.cpp" "sources/sim_can_source.cpp"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES esp_timer lwip esp_netif esp_event esp_wifi nvs_flash esp_eth esp_driver_twai)
# No fused multiply-add, so CAN values (raw * scale + offset) round exactly as in msgcodec.py.
target_compile_options(${COMPONENT_LIB} PRIVATE -ffp-contract=off)
# Test hook: make the send task this slow (ms per packet), to check a slow link can't stall CAN.
if(DEFINED HERMES_SLOW_SENDER_MS)
  target_compile_definitions(${COMPONENT_LIB} PRIVATE HERMES_SLOW_SENDER_MS=${HERMES_SLOW_SENDER_MS})
endif()

idf_component_register(SRCS "main.cpp" "clock.cpp" "packet.cpp" "packetizer.cpp" "stream.cpp" "translator.cpp"
                            "sources/sim_can_source.cpp"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES esp_timer)
# No fused multiply-add, so CAN values (raw * scale + offset) round exactly as in msgcodec.py.
target_compile_options(${COMPONENT_LIB} PRIVATE -ffp-contract=off)

if (TARGET usb_device)

if (TARGET pico_audio_i2s)
    PROJECT(usb_sound_card)

    add_executable(usb_sound_card
            usb_sound_card.c
            )

    target_compile_definitions(usb_sound_card PRIVATE
            AUDIO_FREQ_MAX=48000

            # ours are zero based, so say so
            PICO_USBDEV_USE_ZERO_BASED_INTERFACES=1

            # need large descriptor
            PICO_USBDEV_MAX_DESCRIPTOR_SIZE=256


            PICO_USBDEV_ISOCHRONOUS_BUFFER_STRIDE_TYPE=1
            PICO_USBDEV_ENABLE_DEBUG_TRAgCE

            PICO_AUDIO_I2S_MONO_OUTPUT=0
            PICO_AUDIO_I2S_MONO_INPUT=0

            USE_AUDIO_I2S=1
    )

    target_link_libraries(usb_sound_card pico_stdlib usb_device pico_audio_i2s pico_multicore)
    pico_add_extra_outputs(usb_sound_card)
endif()

if (TARGET pico_audio_fm_transmitter)
    PROJECT(usb_sound_card_fm_transmitter)

    file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/fm_audio_config.h" FM_AUDIO_SAMPLE_RATE_LINE
         REGEX "^#[ \t]*define[ \t]+FM_AUDIO_SAMPLE_RATE[ \t]+[0-9]+")
    string(REGEX MATCH "[0-9]+" FM_AUDIO_SAMPLE_RATE "${FM_AUDIO_SAMPLE_RATE_LINE}")
    if (NOT FM_AUDIO_SAMPLE_RATE)
        message(FATAL_ERROR "FM_AUDIO_SAMPLE_RATE must be an integer in fm_audio_config.h")
    endif()

    file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/fm_audio_config.h" FM_AUDIO_PEAK_DEVIATION_LINE
         REGEX "^#[ \t]*define[ \t]+FM_AUDIO_PEAK_DEVIATION_HZ[ \t]+[0-9]+")
    string(REGEX MATCH "[0-9]+" FM_AUDIO_PEAK_DEVIATION_HZ "${FM_AUDIO_PEAK_DEVIATION_LINE}")
    if (NOT FM_AUDIO_PEAK_DEVIATION_HZ OR FM_AUDIO_PEAK_DEVIATION_HZ GREATER 75000)
        message(FATAL_ERROR "FM_AUDIO_PEAK_DEVIATION_HZ must be an integer from 1 to 75000")
    endif()
    target_compile_definitions(pico_audio_fm_transmitter INTERFACE
            FM_PEAK_DEVIATION_HZ=${FM_AUDIO_PEAK_DEVIATION_HZ})

    add_executable(usb_sound_card_fm_transmitter
            usb_sound_card.c
            fm_audio_processing.c
            )

    target_compile_definitions(usb_sound_card_fm_transmitter PRIVATE
            AUDIO_FREQ_MAX=${FM_AUDIO_SAMPLE_RATE}

            # ours are zero based, so say so
            PICO_USBDEV_USE_ZERO_BASED_INTERFACES=1

            # need large descriptor
            PICO_USBDEV_MAX_DESCRIPTOR_SIZE=256


            PICO_USBDEV_ISOCHRONOUS_BUFFER_STRIDE_TYPE=1
            PICO_USBDEV_ENABLE_DEBUG_TRAgCE

            USE_AUDIO_FM_TRANSMITTER=1
    )

    target_link_libraries(usb_sound_card_fm_transmitter pico_stdlib usb_device pico_audio_fm_transmitter pico_multicore m)
    pico_add_extra_outputs(usb_sound_card_fm_transmitter)
    pico_set_binary_type(usb_sound_card_fm_transmitter copy_to_ram)
endif()

endif()

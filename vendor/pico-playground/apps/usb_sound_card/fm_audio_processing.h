#ifndef FM_AUDIO_PROCESSING_H
#define FM_AUDIO_PROCESSING_H

#include <stdbool.h>
#include <stdint.h>

void fm_audio_processing_init(void);
void fm_audio_processing_reset(uint32_t sample_rate);
int16_t fm_audio_process_frame(int16_t left, int16_t right, uint16_t volume_q15, bool mute);

#endif

#ifndef FM_AUDIO_CONFIG_H
#define FM_AUDIO_CONFIG_H

// Ajustes do áudio FM. Edite os números, recompile e grave o novo UF2.
// dBFS é o nível digital relativo ao pico máximo (0 dBFS).

// Equalizador. Frequências de corte em Hz (cerca de -3 dB).
// Cada filtro pode ser desativado com 0. Para o passa-baixas, use 1000 a 20000 Hz.
#define FM_AUDIO_HIGHPASS_HZ               60
#define FM_AUDIO_LOWPASS_HZ             18000

// Compressor. Taxa 1 desativa a compressão. Taxa 3 significa 3:1.
#define FM_AUDIO_COMPRESSOR_THRESHOLD_DBFS (-12)
#define FM_AUDIO_COMPRESSOR_RATIO            3
#define FM_AUDIO_COMPRESSOR_ATTACK_MS        8
#define FM_AUDIO_COMPRESSOR_RELEASE_MS    180

// Ganho extra. Começa em 0 dB e sobe até o máximo conforme o nível aumenta.
#define FM_AUDIO_MAKEUP_MAX_DB               2
#define FM_AUDIO_MAKEUP_START_DBFS        (-48)
#define FM_AUDIO_MAKEUP_FULL_DBFS         (-28)

// Limitador suave. Percentuais do pico digital, de 0 a 100.
#define FM_AUDIO_LIMITER_START_PERCENT      50
#define FM_AUDIO_LIMITER_CEILING_PERCENT   100

// Diagnóstico: contorna filtros, compressor, makeup gain e limitador.
// Mantém apenas a mixagem estéreo para mono, volume do sistema e mute.
#define FM_AUDIO_BYPASS_PROCESSING           1

#endif

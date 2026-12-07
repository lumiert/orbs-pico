#ifndef FM_AUDIO_CONFIG_H
#define FM_AUDIO_CONFIG_H

// Ajustes do áudio FM. Edite os números, recompile e grave o novo UF2.
// dBFS é o nível digital relativo ao pico máximo (0 dBFS).

// Equalizador. Frequências de corte em Hz (cerca de -3 dB).
// Cada filtro pode ser desativado com 0. Para o passa-baixas, use 1000 a 20000 Hz.
#define FM_AUDIO_HIGHPASS_HZ               20
#define FM_AUDIO_LOWPASS_HZ             15000

// Pré-ênfase limitada para compensar parte do corte de agudos do rádio.
// Use 0 no ganho máximo para desativar. A proteção de picos continua ativa.
#define FM_AUDIO_PREEMPHASIS_US            50
#define FM_AUDIO_PREEMPHASIS_MAX_DB         0

// Desvio de pico da sintonia FM em Hz. Ajusta o nível do áudio recebido.
#define FM_AUDIO_PEAK_DEVIATION_HZ      50000

// Desliga a saída de RF após esta duração de silêncio. Use 0 para portadora contínua.
#define FM_AUDIO_IDLE_MUTE_MS                0

// Compressor. Taxa 1 desativa a compressão. Taxa 3 significa 3:1.
#define FM_AUDIO_COMPRESSOR_THRESHOLD_DBFS (-12)
#define FM_AUDIO_COMPRESSOR_RATIO            2
#define FM_AUDIO_COMPRESSOR_ATTACK_MS        20
#define FM_AUDIO_COMPRESSOR_RELEASE_MS    300

// Ganho extra. Começa em 0 dB e sobe até o máximo conforme o nível aumenta.
#define FM_AUDIO_MAKEUP_MAX_DB               3
#define FM_AUDIO_MAKEUP_START_DBFS        (-48)
#define FM_AUDIO_MAKEUP_FULL_DBFS         (-28)

// Ganho fixo depois do processamento e antes do limitador. Negativo dá margem aos picos.
#define FM_AUDIO_OUTPUT_TRIM_DB             0

// Maximização de loudness. Ativa ganho antes de um limitador com antecipação.
#define FM_AUDIO_LOUDNESS_ENABLED            1
// Limita o ganho automático a +8 dB para preservar a dinâmica da voz.
#define FM_AUDIO_LOUDNESS_THRESHOLD_DBFS    (-8)
#define FM_AUDIO_LOUDNESS_CEILING_DBFS      (-3)
#define FM_AUDIO_LOUDNESS_RELEASE_MS        300

// Limitador suave usado quando a maximização de loudness está desativada.
#define FM_AUDIO_LIMITER_START_PERCENT      60
#define FM_AUDIO_LIMITER_CEILING_PERCENT    97

#endif

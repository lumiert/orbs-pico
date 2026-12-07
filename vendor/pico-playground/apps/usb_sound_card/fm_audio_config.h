#ifndef FM_AUDIO_CONFIG_H
#define FM_AUDIO_CONFIG_H

// Ajustes do áudio FM. Edite os números, recompile e grave o novo UF2.
// dBFS é o nível digital relativo ao pico máximo (0 dBFS).
#define FM_AUDIO_SAMPLE_RATE               44100
#define FM_TRANSMITTER_TX_FREQ_BASE_HZ  87500000
#define FM_AUDIO_PEAK_DEVIATION_HZ         75000

// Equalizador. Frequências de corte em Hz (cerca de -3 dB).
// Cada filtro pode ser desativado com 0. Para o passa-baixas, use 1000 a 20000 Hz.
#define FM_AUDIO_HIGHPASS_HZ               60
#define FM_AUDIO_LOWPASS_HZ             18000

// Compressor. Taxa 1 desativa a compressão. Taxa 3 significa 3:1.
#define FM_AUDIO_COMPRESSOR_THRESHOLD_DBFS (-18)
#define FM_AUDIO_COMPRESSOR_RATIO            3
#define FM_AUDIO_COMPRESSOR_ATTACK_MS        8
#define FM_AUDIO_COMPRESSOR_RELEASE_MS    120

// Ganho adicional antes do maximizador. Aumente em pequenos passos.
#define FM_AUDIO_PRE_LOUDNESS_GAIN_DB          12

// Maximizador inspirado no Waves L2. Ajuste este ganho em dB;
// +18 dB equivale aproximadamente ao limiar L2 de -18 dB.
#define FM_AUDIO_LOUDNESS_GAIN_DB             16
#define FM_AUDIO_LOUDNESS_CEILING_DBFS    (-1.0)
#define FM_AUDIO_LOUDNESS_RELEASE_MS        1000
#define FM_AUDIO_LOUDNESS_ARC                  1

// Use 1 para contornar e 0 para ativar cada etapa.
#define FM_AUDIO_BYPASS_FILTERS               1
#define FM_AUDIO_BYPASS_COMPRESSOR            0
#define FM_AUDIO_BYPASS_LOUDNESS               0
#define FM_AUDIO_BYPASS_LIMITER                0

#endif

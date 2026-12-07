#include "fm_audio_processing.h"
#include "fm_audio_config.h"

#include <math.h>
#include <string.h>

_Static_assert(FM_AUDIO_HIGHPASS_HZ >= 0 && FM_AUDIO_HIGHPASS_HZ <= 500,
               "High-pass cutoff must be 0 to 500 Hz");
_Static_assert(FM_AUDIO_PREEMPHASIS_US >= 0 && FM_AUDIO_PREEMPHASIS_US <= 100
               && FM_AUDIO_PREEMPHASIS_MAX_DB >= 0 && FM_AUDIO_PREEMPHASIS_MAX_DB <= 9,
               "Pre-emphasis must be 0 to 100 us and 0 to 9 dB");
_Static_assert(FM_AUDIO_COMPRESSOR_THRESHOLD_DBFS >= -48
               && FM_AUDIO_COMPRESSOR_THRESHOLD_DBFS <= -1,
               "Compressor threshold must be -48 to -1 dBFS");
_Static_assert(FM_AUDIO_COMPRESSOR_RATIO >= 1 && FM_AUDIO_COMPRESSOR_RATIO <= 20,
               "Compressor ratio must be 1 to 20");
_Static_assert(FM_AUDIO_COMPRESSOR_ATTACK_MS >= 1 && FM_AUDIO_COMPRESSOR_ATTACK_MS <= 500
               && FM_AUDIO_COMPRESSOR_RELEASE_MS >= 1 && FM_AUDIO_COMPRESSOR_RELEASE_MS <= 700,
               "Attack must be 1 to 500 ms and release 1 to 700 ms");
_Static_assert(FM_AUDIO_MAKEUP_MAX_DB >= 0 && FM_AUDIO_MAKEUP_MAX_DB <= 12
               && FM_AUDIO_MAKEUP_START_DBFS >= -90
               && FM_AUDIO_MAKEUP_START_DBFS < FM_AUDIO_MAKEUP_FULL_DBFS
               && FM_AUDIO_MAKEUP_FULL_DBFS <= -6,
               "Makeup gain must be 0 to 12 dB with an increasing ramp from -90 to -6 dBFS");
_Static_assert(FM_AUDIO_OUTPUT_TRIM_DB >= -24 && FM_AUDIO_OUTPUT_TRIM_DB <= 6,
               "Output trim must be -24 to +6 dB");
_Static_assert(FM_AUDIO_LOUDNESS_THRESHOLD_DBFS >= -24 && FM_AUDIO_LOUDNESS_THRESHOLD_DBFS <= 0
               && FM_AUDIO_LOUDNESS_CEILING_DBFS >= -12 && FM_AUDIO_LOUDNESS_CEILING_DBFS <= 0
               && FM_AUDIO_LOUDNESS_RELEASE_MS >= 20 && FM_AUDIO_LOUDNESS_RELEASE_MS <= 1000,
               "Invalid loudness threshold, ceiling, or release");
_Static_assert(FM_AUDIO_LIMITER_START_PERCENT >= 0
               && FM_AUDIO_LIMITER_START_PERCENT < FM_AUDIO_LIMITER_CEILING_PERCENT
               && FM_AUDIO_LIMITER_CEILING_PERCENT <= 100,
               "Limiter start must be below its ceiling, in percent of full scale");

enum {
    UNITY_Q15 = 32768,
    UNITY_Q14 = 16384,
    FIR_TAPS = 47,
    CURVE_POINTS = (12 - FM_AUDIO_COMPRESSOR_THRESHOLD_DBFS + 2) / 3 + 1,
    LIMITER_START = UNITY_Q15 * FM_AUDIO_LIMITER_START_PERCENT / 100,
    LIMITER_CEILING = UNITY_Q15 * FM_AUDIO_LIMITER_CEILING_PERCENT / 100,
    LIMITER_WIDTH = 2 * (LIMITER_CEILING - LIMITER_START),
    LOUDNESS_BLOCKS = 3,
    LOUDNESS_MAX_BLOCK_FRAMES = 48,
    LOUDNESS_UNITY_Q12 = 4096,
    GAIN_RAMP_SCALE = 4096,
};

typedef struct {
    int32_t highpass;
    int32_t attack;
    int32_t release;
    int32_t emphasis_feed_q14;
    int32_t emphasis_feedback_q14;
    int16_t lowpass_q14[FIR_TAPS];
} FilterCoefficients;

static FilterCoefficients coefficients_44100, coefficients_48000;
static const FilterCoefficients *coefficients = &coefficients_44100;
static int32_t dc_q15, compressor_envelope_q8;
static int32_t emphasis_previous, emphasis_low_q8, emphasis_boost_q15;

static struct {
    int32_t amplitude;
    int32_t gain_q15;
} compressor_curve[CURVE_POINTS];

static int32_t makeup_start, makeup_full, makeup_max_q15, output_trim_q15;

static int16_t history[2 * FIR_TAPS];
static unsigned history_index;

static struct {
    int32_t frames[LOUDNESS_BLOCKS][LOUDNESS_MAX_BLOCK_FRAMES];
    int32_t peaks[LOUDNESS_BLOCKS];
    int32_t drive_q12[LOUDNESS_BLOCKS];
    int32_t boost_q12, ceiling;
    int32_t release_q15;
    uint32_t block_frames;
    unsigned write_block, position, ready_blocks;
    int32_t gain, end_gain, ramp_q12_scaled, ramp_step;
} loudness;




static int32_t db_to_q15(double db) {
    return (int32_t)(UNITY_Q15 * pow(10.0, db / 20.0) + 0.5);
}

static int32_t smoothing_coefficient(double exponent) {
    return (int32_t)(UNITY_Q15 * (1.0 - exp(-exponent)) + 0.5);
}

static void reset_loudness_queue(void) {
    // The frame storage is only read after two complete blocks have been written.
    memset(loudness.peaks, 0, sizeof(loudness.peaks));
    loudness.write_block = loudness.position = loudness.ready_blocks = 0;
    loudness.gain = loudness.end_gain = loudness.boost_q12;
    loudness.ramp_q12_scaled = loudness.ramp_step = 0;
}

static void build_lowpass(int16_t taps[FIR_TAPS], uint32_t rate) {
    if (FM_AUDIO_LOWPASS_HZ == 0) return;
    const double pi = 3.141592653589793;
    const int center = FIR_TAPS / 2;
    // Janela Blackman. O deslocamento posiciona o ponto de -3 dB no corte pedido.
    const double cutoff = (double)FM_AUDIO_LOWPASS_HZ / rate + 0.516 / (FIR_TAPS - 1);
    double weights[FIR_TAPS / 2 + 1];
    double sum = 2.0 * cutoff;
    weights[center] = sum;
    for (int i = 0; i < center; ++i) {
        double phase = 2.0 * pi * i / (FIR_TAPS - 1);
        double window = 0.42 - 0.5 * cos(phase) + 0.08 * cos(2.0 * phase);
        double offset = pi * (i - center);
        weights[i] = window * sin(2.0 * cutoff * offset) / offset;
        sum += 2.0 * weights[i];
    }
    int32_t paired_sum = 0;
    for (int i = 0; i < center; ++i) {
        double scaled = UNITY_Q14 * weights[i] / sum;
        int16_t tap = (int16_t)(scaled + (scaled < 0.0 ? -0.5 : 0.5));
        taps[i] = taps[FIR_TAPS - 1 - i] = tap;
        paired_sum += 2 * tap;
    }
    taps[center] = (int16_t)(UNITY_Q14 - paired_sum);
}

static void configure_filters(FilterCoefficients *filter, uint32_t rate) {
    filter->highpass = smoothing_coefficient(6.283185307179586 * FM_AUDIO_HIGHPASS_HZ / rate);
    filter->attack = smoothing_coefficient(1000.0 / rate / FM_AUDIO_COMPRESSOR_ATTACK_MS);
    filter->release = smoothing_coefficient(1000.0 / rate / FM_AUDIO_COMPRESSOR_RELEASE_MS);
    if (FM_AUDIO_PREEMPHASIS_US && FM_AUDIO_PREEMPHASIS_MAX_DB) {
        double gain = (double)(emphasis_boost_q15 + UNITY_Q15) / UNITY_Q15;
        double pole = 2.0 * rate * FM_AUDIO_PREEMPHASIS_US / 1000000.0 / gain;
        filter->emphasis_feed_q14 = (int32_t)(UNITY_Q14 / (1.0 + pole) + 0.5);
        filter->emphasis_feedback_q14 = UNITY_Q14 - 2 * filter->emphasis_feed_q14;
    }
    build_lowpass(filter->lowpass_q14, rate);
}

void fm_audio_processing_init(void) {
    // Converter dB e milissegundos uma vez, antes de iniciar o USB.
    emphasis_boost_q15 = db_to_q15(FM_AUDIO_PREEMPHASIS_MAX_DB) - UNITY_Q15;
    configure_filters(&coefficients_44100, 44100);
    configure_filters(&coefficients_48000, 48000);
    for (unsigned i = 0; i < CURVE_POINTS; ++i) {
        double above_threshold_db = 3.0 * i;
        double input_db = FM_AUDIO_COMPRESSOR_THRESHOLD_DBFS + above_threshold_db;
        double gain_db = above_threshold_db / FM_AUDIO_COMPRESSOR_RATIO - above_threshold_db;
        compressor_curve[i].amplitude = db_to_q15(input_db);
        compressor_curve[i].gain_q15 = db_to_q15(gain_db);
    }
    makeup_start = db_to_q15(FM_AUDIO_MAKEUP_START_DBFS);
    makeup_full = db_to_q15(FM_AUDIO_MAKEUP_FULL_DBFS);
    makeup_max_q15 = db_to_q15(FM_AUDIO_MAKEUP_MAX_DB);
    output_trim_q15 = db_to_q15(FM_AUDIO_OUTPUT_TRIM_DB);
    loudness.boost_q12 = (db_to_q15(-FM_AUDIO_LOUDNESS_THRESHOLD_DBFS) + 4) / 8;
    loudness.ceiling = db_to_q15(FM_AUDIO_LOUDNESS_CEILING_DBFS);
    if (loudness.ceiling > INT16_MAX) loudness.ceiling = INT16_MAX;
}

void fm_audio_processing_reset(uint32_t sample_rate) {
    coefficients = sample_rate == 48000 ? &coefficients_48000 : &coefficients_44100;
    dc_q15 = 0;
    compressor_envelope_q8 = 0;
    emphasis_previous = emphasis_low_q8 = 0;
    memset(history, 0, sizeof(history));
    history_index = 0;
    loudness.block_frames = sample_rate == 48000 ? 48 : 44;
    loudness.release_q15 = smoothing_coefficient(
        1000.0 * loudness.block_frames / sample_rate / FM_AUDIO_LOUDNESS_RELEASE_MS);
    reset_loudness_queue();
}

static int32_t filter_audio(int32_t mono) {
    // Passa-altas de primeira ordem para remover graves e corrente contínua.
    int32_t error = mono - (dc_q15 >> 15);
    int32_t update = error * coefficients->highpass;
    dc_q15 += update;
    int32_t filtered = error - (update >> 16);
    if (filtered > INT16_MAX) filtered = INT16_MAX;
    if (filtered < INT16_MIN) filtered = INT16_MIN;

    if (FM_AUDIO_LOWPASS_HZ == 0) return filtered;

    // Passa-baixas FIR simétrico, aplicado na taxa nativa do USB.
    const int16_t *taps = coefficients->lowpass_q14;
    history[history_index] = history[history_index + FIR_TAPS] = (int16_t)filtered;
    if (++history_index == FIR_TAPS) history_index = 0;
    const unsigned center = FIR_TAPS / 2;
    int32_t sum = (int32_t)history[history_index + center] * taps[center];
    for (unsigned j = 0; j < center; ++j) {
        int32_t pair = (int32_t)history[history_index + j]
                     + history[history_index + 2 * center - j];
        sum += pair * taps[j];
    }
    return sum >> 14;
}

static int32_t pre_emphasize(int32_t sample) {
    if (!FM_AUDIO_PREEMPHASIS_US || !FM_AUDIO_PREEMPHASIS_MAX_DB) return sample;

    // Somar uma parte dos agudos com ganho limitado, em vez de uma rampa sem limite.
    int32_t input = sample + emphasis_previous;
    int64_t filtered = (int64_t)input * 256 * coefficients->emphasis_feed_q14
                     + (int64_t)emphasis_low_q8 * coefficients->emphasis_feedback_q14;
    emphasis_low_q8 = (int32_t)(filtered >> 14);
    emphasis_previous = sample;
    int32_t treble = sample - (emphasis_low_q8 >> 8);
    return sample + (int32_t)(((int64_t)treble * emphasis_boost_q15) >> 15);
}

static int32_t compressor_gain(int32_t envelope) {
    for (unsigned i = 1; i < CURVE_POINTS; ++i) {
        int32_t upper = compressor_curve[i].amplitude;
        if (envelope <= upper) {
            int32_t lower = compressor_curve[i - 1].amplitude;
            int32_t lower_gain = compressor_curve[i - 1].gain_q15;
            if (envelope <= lower) return lower_gain;
            int32_t upper_gain = compressor_curve[i].gain_q15;
            return upper_gain + (upper - envelope) * (lower_gain - upper_gain) / (upper - lower);
        }
    }
    return compressor_curve[CURVE_POINTS - 1].gain_q15;
}

static int32_t makeup_gain(int32_t envelope) {
    if (envelope <= makeup_start) return UNITY_Q15;
    if (envelope >= makeup_full) return makeup_max_q15;
    return UNITY_Q15 + (envelope - makeup_start) * (makeup_max_q15 - UNITY_Q15)
                     / (makeup_full - makeup_start);
}

static int16_t limit_peaks(int32_t sample) {
    int32_t magnitude = sample < 0 ? -sample : sample;
    if (magnitude > LIMITER_START) {
        int32_t excess = magnitude - LIMITER_START;
        if (excess > LIMITER_WIDTH) excess = LIMITER_WIDTH;
        magnitude = LIMITER_START + excess
                  - (int32_t)((int64_t)excess * excess / (2 * LIMITER_WIDTH));
    }
    if (magnitude > INT16_MAX) magnitude = INT16_MAX;
    return (int16_t)(sample < 0 ? -magnitude : magnitude);
}

static int32_t gain_for_block(unsigned block) {
    int32_t peak = loudness.peaks[block];
    int32_t drive = loudness.drive_q12[block];
    if (peak == 0) return drive;
    int32_t safe = (loudness.ceiling * LOUDNESS_UNITY_Q12) / peak;
    return drive < safe ? drive : safe;
}

static void plan_loudness_block(void) {
    unsigned current = (loudness.write_block + 1) % LOUDNESS_BLOCKS;
    unsigned following = (loudness.write_block + 2) % LOUDNESS_BLOCKS;
    int32_t safe = gain_for_block(current);
    int32_t upcoming = gain_for_block(following);

    // Antecipar o próximo bloco. Tanto o começo quanto o fim da rampa
    // respeitam o maior pico do bloco que está saindo agora.
    if (loudness.gain > safe) loudness.gain = safe;
    int32_t target = safe < upcoming ? safe : upcoming;
    if (target > loudness.gain) {
        int32_t recovery = ((target - loudness.gain) * loudness.release_q15 + UNITY_Q15 - 1) >> 15;
        target = loudness.gain + recovery;
    }
    loudness.end_gain = target;
    loudness.ramp_q12_scaled = loudness.gain * GAIN_RAMP_SCALE;
    loudness.ramp_step = (target - loudness.gain) * GAIN_RAMP_SCALE / (int32_t)loudness.block_frames;
}

static int16_t maximize_loudness(int32_t sample, uint16_t volume_q15) {
    unsigned write = loudness.write_block;
    unsigned position = loudness.position;
    if (!position) {
        // Combine the Windows volume and the loudness boost once per block.
        loudness.drive_q12[write] = ((uint32_t)loudness.boost_q12 * volume_q15) >> 15;
    }
    loudness.frames[write][position] = sample;
    int32_t magnitude = sample < 0 ? -sample : sample;
    if (magnitude > loudness.peaks[write]) loudness.peaks[write] = magnitude;

    int16_t output = 0;
    if (loudness.ready_blocks == 2) {
        unsigned read = (write + 1) % LOUDNESS_BLOCKS;
        int32_t gain = loudness.ramp_q12_scaled / GAIN_RAMP_SCALE;
        int32_t delayed = loudness.frames[read][position];
        // The planned gain bounds this product by ceiling * 4096.
        output = (int16_t)((delayed * gain) / LOUDNESS_UNITY_Q12);
        loudness.ramp_q12_scaled += loudness.ramp_step;
    }

    if (++loudness.position == loudness.block_frames) {
        loudness.position = 0;
        loudness.write_block = (write + 1) % LOUDNESS_BLOCKS;
        loudness.peaks[loudness.write_block] = 0;
        if (loudness.ready_blocks < 2) ++loudness.ready_blocks;
        loudness.gain = loudness.end_gain;
        if (loudness.ready_blocks == 2) plan_loudness_block();
    }
    return output;
}

int16_t fm_audio_process_frame(int16_t left, int16_t right, uint16_t volume_q15, bool mute) {
    int32_t sample = pre_emphasize(filter_audio(((int32_t)left + right) / 2));
    if (mute) {
        if (FM_AUDIO_LOUDNESS_ENABLED && (loudness.ready_blocks || loudness.position))
            reset_loudness_queue();
        return 0;
    }

    // Em modo linear, não atualizar o detector nem calcular ganhos variáveis.
    if (FM_AUDIO_COMPRESSOR_RATIO != 1 || FM_AUDIO_MAKEUP_MAX_DB != 0) {
        // Suavizar o nível antes de calcular os ganhos de compressão e compensação.
        int32_t level_q8 = (sample < 0 ? -sample : sample) * 256;
        int32_t difference = level_q8 - compressor_envelope_q8;
        int32_t coefficient = difference > 0 ? coefficients->attack : coefficients->release;
        compressor_envelope_q8 += ((int64_t)difference * coefficient) >> 15;
        int32_t envelope = compressor_envelope_q8 >> 8;

        int32_t compressed = ((int64_t)sample * compressor_gain(envelope)) >> 15;
        sample = ((int64_t)compressed * makeup_gain(envelope)) >> 15;
    }
    if (FM_AUDIO_LOUDNESS_ENABLED)
        return limit_peaks(maximize_loudness(sample, volume_q15));

    int32_t scaled = ((int64_t)sample * output_trim_q15) >> 15;
    scaled = ((int64_t)scaled * volume_q15) >> 15;
    return limit_peaks(scaled);
}

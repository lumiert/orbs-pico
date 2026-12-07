/*
 * Copyright (c) 2020 Raspberry Pi (Trading) Ltd.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <stdarg.h>
#include <string.h>
#include <stdio.h>
#include "pico/audio_fm_transmitter.h"

#include "hardware/gpio.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "hardware/pwm.h"
#include "hardware/irq.h"
#include "hardware/sync.h"
#include "pico/multicore.h"
#include "pico/sem.h"
#include "pico/audio_fm_transmitter/sample_encoding.h"

#include "audio_fm_transmitter.pio.h"

#include "pico_fractional_pll.h"

// TODO: add noise shaped fixed dither


#define audio_pio __CONCAT(pio, PICO_AUDIO_FM_TRANSMITTER_PIO)
#define GPIO_FUNC_PIOx __CONCAT(GPIO_FUNC_PIO, PICO_AUDIO_FM_TRANSMITTER_PIO)
#define DREQ_PIOx_TX0 __CONCAT(__CONCAT(DREQ_PIO, PICO_AUDIO_FM_TRANSMITTER_PIO), _TX0)

// ======================
// == DEBUGGING =========

#define ENABLE_PIO_AUDIO_FM_TRANSMITTER_ASSERTIONS

CU_REGISTER_DEBUG_PINS(audio_timing, audio_underflow)

// ---- select at most one ---
//CU_SELECT_DEBUG_PINS(audio_timing)

// ======================

#ifdef ENABLE_PIO_AUDIO_FM_TRANSMITTER_ASSERTIONS
#define audio_assert(x) assert(x)
#else
#define audio_assert(x) (void)0
#endif

#define _UNDERSCORE(x, y) x ## _ ## y
#define _CONCAT(x, y) _UNDERSCORE(x,y)
#define audio_program _CONCAT(program_name,program)
#define audio_program_get_default_config _CONCAT(program_name,program_get_default_config)
#define audio_entry_point _CONCAT(program_name,offset_entry_point)

static bool audio_enabled;
static bool push_queuing_to_core1;

static void __isr __time_critical_func(audio_fm_transmitter_dma_irq_handler)();

static struct {
    audio_buffer_pool_t *playback_buffer_pool[PICO_AUDIO_FM_TRANSMITTER_MAX_CHANNELS];
    audio_buffer_t *playing_buffer[PICO_AUDIO_FM_TRANSMITTER_MAX_CHANNELS];
    // ----- begin protected by free_list_spin_lock -----
    uint8_t pio_sm[PICO_AUDIO_FM_TRANSMITTER_MAX_CHANNELS];
    uint8_t dma_channel[PICO_AUDIO_FM_TRANSMITTER_MAX_CHANNELS];
    int channel_count;
} shared_state;

const audio_fm_transmitter_channel_config_t default_left_channel_config =
        {
                .core = {
                        .base_pin = PICO_AUDIO_FM_TRANSMITTER_L_PIN,
                        .pio_sm = 0,
                        .dma_channel = 0
                },
                .pattern = 1,
        };

const audio_fm_transmitter_channel_config_t default_right_channel_config =
        {
                .core = {
                        .base_pin = PICO_AUDIO_FM_TRANSMITTER_R_PIN,
                        .pio_sm = 1,
                        .dma_channel = 1
                },
                .pattern = 1,
        };

const audio_fm_transmitter_channel_config_t default_mono_channel_config =
        {
                .core = {
                        .base_pin = PICO_AUDIO_FM_TRANSMITTER_MONO_PIN,
                        .pio_sm = 0,
                        .dma_channel = 0
                },
                .pattern = 3,
        };

static audio_buffer_t silence_buffer;

// hack: keeps the current sampling rate
uint32_t g_current_sample_freq = 44100;

static inline void audio_start_dma_transfer(int ch)
{
#if PICO_AUDIO_FM_TRANSMITTER_NOOP
    assert(false);
#else
    assert(!shared_state.playing_buffer[ch]);
    audio_buffer_t *ab = take_audio_buffer(shared_state.playback_buffer_pool[ch], false);

    shared_state.playing_buffer[ch] = ab;
    DEBUG_PINS_SET(audio_underflow, 4);
    if (!ab)
    {
        DEBUG_PINS_XOR(audio_underflow, 2);
        // just play some silence
        ab = &silence_buffer;
//        static int foo;
//        printf("underflow %d\n", foo++);
        DEBUG_PINS_XOR(audio_underflow, 2);
    }
    DEBUG_PINS_CLR(audio_underflow, 4);
    assert(ab->sample_count);
    // todo better naming of format->format->format!!
    assert(ab->format->format->format == NATIVE_BUFFER_FORMAT);
    assert(ab->format->format->channel_count == 1);
    assert(ab->format->sample_stride == sizeof(fm_transmitter_cmd_t));
#if 0
    dma_channel_transfer_from_buffer_now(shared_state.dma_channel[ch], ab->buffer->bytes,
                                         ab->sample_count * sizeof(fm_transmitter_cmd_t) / 4);
#else
    // only use the number of samples for the same time length of the specified sampling rate to avoid the buffer overflow
    // e.g. if the specified sampling rate is 48kHz and the sample_count is 1024, only use 1024 x 22058 / 24000 = 941 samples
    // yes, i know this will shift the pitch of the music... but this PWM output is only for debugging purpose, so fine.
    // by the way, 22058 is the only sampling rate the PWM audio can handle, due to the fixed PIO processing time
    // hack: use g_current_sample_freq to know the current sampling rate of the USB audio, because somehow ab->format->format->sample_freq
    //       does not have it... even supposed to be set in _audio_reconfigure() in usb_sound_card.c
    dma_channel_transfer_from_buffer_now(shared_state.dma_channel[ch], ab->buffer->bytes,
                                         ((uint32_t)ab->sample_count * 22058 / (g_current_sample_freq / 2)) * sizeof(fm_transmitter_cmd_t) / 4);
#endif
}

semaphore_t sem_transfer_buffer_fill, sem_transfer_buffer_drain;
void *volatile transfer_buffer;
int32_t transfer_buffer_sample_count;

// irq handler for DMA
static void __isr __time_critical_func(audio_fm_transmitter_dma_irq_handler)()
{
#if PICO_AUDIO_FM_TRANSMITTER_NOOP
    assert(false);
#else
    // todo better DMA channel handling? (should we combine to keep channels in sync?)
    //  (pico_audio - sync should be maintained by source of pico_audio buffers, though we need to be able to insert
    //  the correct amount of silence to re-align)
    for(int ch = 0; ch < shared_state.channel_count; ch++)
    {
        uint dma_channel = shared_state.dma_channel[ch];
        if (dma_irqn_get_channel_status(PICO_AUDIO_FM_TRANSMITTER_DMA_IRQ, dma_channel)) {
            dma_irqn_acknowledge_channel(PICO_AUDIO_FM_TRANSMITTER_DMA_IRQ, dma_channel);
            DEBUG_PINS_SET(audio_timing, 4);
            // free the buffer we just finished
            if (shared_state.playing_buffer[ch])
            {
                give_audio_buffer(shared_state.playback_buffer_pool[ch], shared_state.playing_buffer[ch]);
#ifndef NDEBUG
                shared_state.playing_buffer[ch] = 0;
#endif
            }
            audio_start_dma_transfer(ch);
            DEBUG_PINS_CLR(audio_timing, 4);
        }
    }
#endif
}

// USB publishes complete packets. PWM is the sole reader and runs at a fixed sample rate.
enum {
    FIFO_SIZE = 2048,
    PREFILL = 256,
    FADE_SAMPLES = 64,
    PHASE_ONE = 65536,
    MAX_RATE_TRIM = 512,
};
static int16_t fifo[FIFO_SIZE];
static volatile uint32_t read_pos, write_pos;
static uint32_t step_q16 = PHASE_ONE;
static int32_t fill_average_q8 = PREFILL * 256;
static uint32_t phase_q16;
static int32_t last_sample;
static unsigned fade;
static bool playing;
static bool stream_started;
static unsigned period_remainder;
static uint32_t idle_timeout_us;
static uint32_t last_activity_us;
static bool rf_output_enabled;

void audio_fm_transmitter_reset_stream(uint32_t rate) {
    uint32_t irq_state = save_and_disable_interrupts();
    g_current_sample_freq = rate;
    write_pos = read_pos = 0;
    step_q16 = PHASE_ONE;
    fill_average_q8 = PREFILL * 256;
    phase_q16 = 0;
    last_sample = 0;
    fade = 0;
    playing = false;
    stream_started = false;
    period_remainder = 0;
    restore_interrupts(irq_state);
}

static void set_rf_output(bool enabled) {
    if (enabled == rf_output_enabled) return;
    pico_fractional_pll_enable_output(enabled);
    rf_output_enabled = enabled;
}

bool audio_fm_transmitter_set_idle_mute(uint32_t timeout_ms) {
    if (audio_enabled || timeout_ms > 10000) return false;
    idle_timeout_us = timeout_ms * 1000u;
    return true;
}

void audio_fm_transmitter_poll_output(void) {
    if (idle_timeout_us && rf_output_enabled &&
        time_us_32() - last_activity_us >= idle_timeout_us) {
        set_rf_output(false);
    }
}

void audio_fm_transmitter_submit(const int16_t *samples, uint32_t count) {
    const uint32_t start = write_pos;
    const uint32_t fill = start - read_pos;
    if (count > FIFO_SIZE - fill) return;

    bool signal_present = false;
    for (uint32_t i = 0; i < count; ++i) {
        fifo[(start + i) & (FIFO_SIZE - 1)] = samples[i];
        if (idle_timeout_us && (samples[i] > 16 || samples[i] < -16)) signal_present = true;
    }
    if (idle_timeout_us && signal_present && audio_enabled) {
        last_activity_us = time_us_32();
        // Wake the RF output before publishing the first audible batch to PWM.
        set_rf_output(true);
    }
    __dmb();
    write_pos = start + count;

    // Average queue measurements so USB packet timing does not directly
    // change the resampling ratio. Only trim residual clock drift.
    const int32_t fill_q8 = (int32_t)(fill + count) * 256;
    fill_average_q8 += (fill_q8 - fill_average_q8) / 64;
    int32_t trim = (fill_average_q8 - PREFILL * 256) / 128;
    if (trim > MAX_RATE_TRIM) trim = MAX_RATE_TRIM;
    if (trim < -MAX_RATE_TRIM) trim = -MAX_RATE_TRIM;
    step_q16 = PHASE_ONE + trim;
}

static int32_t next_audio_sample(void) {
    const uint32_t fill = write_pos - read_pos;
    if (fill < 2) playing = false;
    if (!playing) {
        if (fade) {
            --fade;
            return last_sample * (int32_t)fade / FADE_SAMPLES;
        }
        if ((!stream_started && fill < PREFILL) || fill < 2) return 0;
        playing = true;
        stream_started = true;
    }
    int32_t first = fifo[read_pos & (FIFO_SIZE - 1)];
    int32_t second = fifo[(read_pos + 1) & (FIFO_SIZE - 1)];
    last_sample = first + (((second - first) * (int32_t)(phase_q16 >> 1)) >> 15);
    uint32_t phase = phase_q16 + step_q16;
    read_pos += phase >> 16;
    phase_q16 = phase & (PHASE_ONE - 1);
    if (fade < FADE_SAMPLES) ++fade;
    return last_sample * (int32_t)fade / FADE_SAMPLES;
}

static uint32_t g_transmit_freq_base_hz = 87900000;

static int32_t fm_peak_deviation_hz = 30000;

static void __isr __time_critical_func(pwm_wrap_callback)()
{
    pwm_clear_irq(1);

    // Fixed audio clock independent of USB queue depth.
    // 48 MHz / 44100 = 1088 + 64/147 ticks per sample.
    uint32_t ticks = 1000;
    if (g_current_sample_freq == 44100) {
        ticks = 1088;
        period_remainder += 64;
        if (period_remainder >= 147) {
            period_remainder -= 147;
            ++ticks;
        }
    }
    pwm_set_wrap(1, ticks - 1);
    int32_t deviation = (next_audio_sample() * fm_peak_deviation_hz) >> 15;
    pico_fractional_pll_set_freq_u32(g_transmit_freq_base_hz + deviation);
}

audio_format_t fm_transmitter_consumer_format;
audio_buffer_format_t fm_transmitter_consumer_buffer_format = {
        .format = &fm_transmitter_consumer_format,
        .sample_stride = sizeof(fm_transmitter_cmd_t)
};
audio_buffer_pool_t *fm_transmitter_consumer_pool;

// GPIO21 is the RF output pin, don't put a long wire as an antenna, you will be caught by FCC!!
#define CLOCK_GPOUT0_PIN    21

const audio_format_t *audio_fm_transmitter_setup(const audio_format_t *intended_audio_format, int32_t max_latency_ms,
                                               const audio_fm_transmitter_channel_config_t *channel_config0,
                                               uint32_t transmit_freq_base_hz,
                                               ...)
{
    va_list args;

    assert(max_latency_ms == -1); // not implemented yet
    __builtin_memset(&shared_state, 0, sizeof(shared_state));
    // init non zero members
#if !PICO_AUDIO_FM_TRANSMITTER_NOOP

    shared_state.channel_count = intended_audio_format->channel_count;
#if !PICO_AUDIO_FM_TRANSMITTER_ENABLE_NOISE_SHAPING
    fm_transmitter_consumer_format.format = AUDIO_BUFFER_FORMAT_PIO_FM_TRANSMITTER_CMD1;
    fm_transmitter_consumer_format.channel_count = 1;
#else
    fm_transmitter_consumer_format.format = AUDIO_BUFFER_FORMAT_PIO_FM_TRANSMITTER_CMD3;
    fm_transmitter_consumer_format.channel_count = 1;
#endif
#ifndef AUDIO_HALF_FREQ
    fm_transmitter_consumer_format.sample_freq = 22058;
#else
    fm_transmitter_consumer_format.sample_freq = 11029;
#endif

    g_transmit_freq_base_hz = transmit_freq_base_hz;

    for(int i = 0; i < shared_state.channel_count; i++)
    {
        shared_state.playback_buffer_pool[i] = audio_new_consumer_pool(&fm_transmitter_consumer_buffer_format,
                                                                       PICO_AUDIO_FM_TRANSMITTER_BUFFERS_PER_CHANNEL,
                                                                       PICO_AUDIO_FM_TRANSMITTER_BUFFER_SAMPLE_LENGTH);
    }
    __mem_fence_release();

    silence_buffer.buffer = pico_buffer_alloc(PICO_AUDIO_FM_TRANSMITTER_SILENCE_BUFFER_SAMPLE_LENGTH * sizeof(silence_cmd));
    for(int i = 0; i < PICO_AUDIO_FM_TRANSMITTER_SILENCE_BUFFER_SAMPLE_LENGTH; i++)
    {
        __builtin_memcpy((void *) (silence_buffer.buffer->bytes + i * sizeof(silence_cmd)), &silence_cmd,
                         sizeof(silence_cmd));
    }
    silence_buffer.sample_count = PICO_AUDIO_FM_TRANSMITTER_SILENCE_BUFFER_SAMPLE_LENGTH;
    silence_buffer.format = &fm_transmitter_consumer_buffer_format;

    va_start(args, transmit_freq_base_hz);
    uint offset = pio_add_program(audio_pio, &audio_program);

    const audio_fm_transmitter_channel_config_t *config = channel_config0;

    irq_add_shared_handler(DMA_IRQ_0 + PICO_AUDIO_FM_TRANSMITTER_DMA_IRQ, audio_fm_transmitter_dma_irq_handler, PICO_SHARED_IRQ_HANDLER_DEFAULT_ORDER_PRIORITY);

    for(int ch = 0; ch < shared_state.channel_count; ch++)
    {
        if (!config)
        {
            config = va_arg(args, const struct audio_fm_transmitter_channel_config *);
        }

        gpio_set_function(config->core.base_pin, GPIO_FUNC_PIOx);

        uint8_t sm = shared_state.pio_sm[ch] = config->core.pio_sm;
        pio_sm_claim(audio_pio, sm);

        pio_sm_config sm_config = audio_program_get_default_config(offset);
        sm_config_set_out_pins(&sm_config, config->core.base_pin, 1);
        sm_config_set_sideset_pins(&sm_config, config->core.base_pin);
        // disable auto-pull for !OSRE (which doesn't work with auto-pull)
        static_assert(CYCLES_PER_SAMPLE <= 18, "");
        sm_config_set_out_shift(&sm_config, true, false, CMD_BITS + CYCLES_PER_SAMPLE);
        pio_sm_init(audio_pio, sm, offset, &sm_config);

        pio_sm_set_consecutive_pindirs(audio_pio, sm, config->core.base_pin, 1, true);
        pio_sm_set_pins(audio_pio, sm, 0);

        // todo this should be part of sm_init
        pio_sm_exec(audio_pio, sm, pio_encode_jmp(offset + audio_entry_point)); // jmp to ep

        uint8_t dma_channel = config->core.dma_channel;
        dma_channel_claim(dma_channel);

        shared_state.dma_channel[ch] = dma_channel;

        dma_channel_config dma_config = dma_channel_get_default_config(dma_channel);

        channel_config_set_dreq(&dma_config, DREQ_PIOx_TX0 + sm);
        dma_channel_configure(dma_channel,
                              &dma_config,
                              &audio_pio->txf[sm],  // dest
                              NULL, // src
                              0, // count
                              false // trigger
        );
        dma_irqn_set_channel_enabled(PICO_AUDIO_FM_TRANSMITTER_DMA_IRQ, dma_channel, 1);
        config = 0;
    }

    va_end(args);
#endif
#ifndef NDEBUG
    puts("PicoAudio: initialized\n");
#endif
    fm_transmitter_consumer_pool = (shared_state.playback_buffer_pool[0]); // forcing channel 0 to be consumer for now
    // todo we need to update this to what is exact
    return intended_audio_format;
}

bool audio_fm_transmitter_set_peak_deviation(uint32_t deviation_hz)
{
    // At most 65 kHz keeps multiplication by a signed PCM sample within int32_t.
    if (audio_enabled || deviation_hz == 0 || deviation_hz > 65000) return false;
    fm_peak_deviation_hz = (int32_t)deviation_hz;
    return true;
}

void audio_fm_transmitter_set_enabled(bool enabled)
{
    if (enabled != audio_enabled)
    {
#ifndef NDEBUG
        if (enabled)
        {
            puts("Enabling PIO FM_TRANSMITTER audio\n");
        }
#endif
#if !PICO_AUDIO_FM_TRANSMITTER_NOOP
        irq_set_enabled(DMA_IRQ_0 + PICO_AUDIO_FM_TRANSMITTER_DMA_IRQ, enabled);

        if (enabled)
        {
            // todo this is wrong
            for(int ch = 0; ch < shared_state.channel_count; ch++)
            {
                audio_start_dma_transfer(ch);
            }
        }

        // todo need to start them in sync - need WAIT in program
        for(int ch = 0; ch < shared_state.channel_count; ch++)
        {
            pio_sm_set_enabled(audio_pio, shared_state.pio_sm[ch], enabled);
        }

        if (enabled) {
            uint32_t freq_low = g_transmit_freq_base_hz - fm_peak_deviation_hz;
            uint32_t freq_high = g_transmit_freq_base_hz + fm_peak_deviation_hz;
            uint32_t freq_center = g_transmit_freq_base_hz;
            if (pico_fractional_pll_init(pll_sys, CLOCK_GPOUT0_PIN, freq_low, freq_high, GPIO_DRIVE_STRENGTH_12MA, GPIO_SLEW_RATE_FAST) != 0) {
                // ahhhh, the specified frequency range (freq_low ~ freq_high) cannot be within the two PLL divider values
                // therefore, the pico_fractional_pll cannot work!
                while (1) { }
            }
            pico_fractional_pll_set_freq_u32(freq_center);
            set_rf_output(idle_timeout_us == 0);

            uint slice_num = 1;
            // Mask our slice's IRQ output into the PWM block's single interrupt line,
            // and register our interrupt handler
            pwm_clear_irq(slice_num);
            pwm_set_irq_enabled(slice_num, true);
            irq_set_exclusive_handler(PWM_IRQ_WRAP, pwm_wrap_callback);
            irq_set_priority(PWM_IRQ_WRAP, 0x40);
            irq_set_enabled(PWM_IRQ_WRAP, true);

            pwm_config config = pwm_get_default_config();
            pwm_config_set_clkdiv_int(&config, 1);
            pwm_config_set_wrap(&config, g_current_sample_freq == 44100 ? 1087 : 999);
            pwm_init(slice_num, &config, true);
        }
        else {
            irq_set_enabled(PWM_IRQ_WRAP, false);
            audio_fm_transmitter_reset_stream(g_current_sample_freq);
            set_rf_output(false);
            pico_fractional_pll_deinit();
        }
#endif

        audio_enabled = enabled;
    }
}

#pragma GCC push_options
#ifdef __arm__
// seems uber keen to inline audio_queue_samples which is large
#pragma GCC optimize("O1")
#endif

// void core1_worker()
// {
//     while (true)
//     {
//         sem_acquire_blocking(&sem_transfer_buffer_drain);
// //        audio_queue_samples(0, transfer_buffer, transfer_buffer_sample_count, 1, true);
//         sem_release(&sem_transfer_buffer_fill);
//     }
//     __builtin_unreachable();
// }

#pragma GCC pop_options

// bool audio_start_queue_work_on_core_1()
// {
//     if (!push_queuing_to_core1)
//     {
//         puts("In the spirit of the season, core 1 is helping out too...\n");
//         sem_init(&sem_transfer_buffer_drain, 0, 1);
//         // one fill is implicitly owned by the client application as it has a buffer
//         // (note the count here is actually the number of buffers the client has)
//         sem_init(&sem_transfer_buffer_fill, 2, 1);
//         multicore_launch_core1(core1_worker);
//         push_queuing_to_core1 = true;
//     }
//     return true;
// }

#endif

static struct producer_pool_blocking_give_connection producer_pool_blocking_give_connection_singleton = {
        .core = {
                .consumer_pool_take = consumer_pool_take_buffer_default,
                .consumer_pool_give = consumer_pool_give_buffer_default,
                .producer_pool_take = producer_pool_take_buffer_default,
        }
        // rest 0 initialized
};

bool audio_fm_transmitter_default_connect(audio_buffer_pool_t *producer_pool, bool dedicate_core_1)
{
    if (!dedicate_core_1)
    {
        printf("Connecting PIO FM_TRANSMITTER audio via 'blocking give'\n");
        assert(fm_transmitter_consumer_pool);
        assert(fm_transmitter_consumer_pool->format->channel_count == 1); // for now
        // todo oops this is pulling in everything!
        switch (producer_pool->format->format) {
            case AUDIO_BUFFER_FORMAT_PCM_S16:
                producer_pool_blocking_give_connection_singleton.core.producer_pool_give = producer_pool_blocking_give_to_fm_transmitter_s16;
                break;
            case AUDIO_BUFFER_FORMAT_PCM_S8:
                producer_pool_blocking_give_connection_singleton.core.producer_pool_give = producer_pool_blocking_give_to_fm_transmitter_s8;
                break;
            case AUDIO_BUFFER_FORMAT_PCM_U16:
                producer_pool_blocking_give_connection_singleton.core.producer_pool_give = producer_pool_blocking_give_to_fm_transmitter_s16;
                break;
            case AUDIO_BUFFER_FORMAT_PCM_U8:
                producer_pool_blocking_give_connection_singleton.core.producer_pool_give = producer_pool_blocking_give_to_fm_transmitter_s8;
                break;
            default:
                return false;
        }
        audio_complete_connection(&producer_pool_blocking_give_connection_singleton.core, producer_pool,
                                  fm_transmitter_consumer_pool);
        return true;
    }
    else
    {
        assert(false);
    }
    return false;
}

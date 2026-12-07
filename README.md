# Orbs Pico

Firmware experimental para o **Raspberry Pi Pico (RP2040)**. O computador vê a placa como uma saída de áudio USB chamada **FM Transmitter**. A configuração deste projeto usa **87,5 MHz** e processa o áudio em **44,1 ou 48 kHz**, conforme o formato selecionado no computador.

## Ajustar o áudio

Abra [fm_audio_config.h](vendor/pico-playground/apps/usb_sound_card/fm_audio_config.h). O arquivo reúne os cortes do equalizador em Hz, o limiar e a taxa do compressor, o ataque e a recuperação em milissegundos, o ganho e o limite de pico. Os cortes iniciais são **60 Hz** e **18.000 Hz**. Use **0** para desativar um corte ou **1** para a taxa do compressor se quiser desativar a compressão.

Para mudar a frequência do rádio, edite `FM_TRANSMITTER_TX_FREQ_BASE` em [usb_sound_card.c](vendor/pico-playground/apps/usb_sound_card/usb_sound_card.c). O valor é em Hz.

## Compilar no Windows

Na raiz do repositório, abra o PowerShell e rode:

```powershell
.\Compilar.cmd
```

O script baixa o **Pico SDK 2.1.0** na primeira compilação e gera **dist/Orbs-Pico.uf2**. A primeira compilação também gera a ferramenta de montagem PIO usada pelo SDK.

São necessários Git, o Visual Studio Build Tools com a carga de trabalho **Desenvolvimento para desktop com C++**, CMake, Ninja, ARM GCC e `elf2uf2`. O script encontra os pacotes nas pastas padrão do PlatformIO ou usa os programas já disponíveis no `PATH`. Se você usa um SDK ou compilador em outro local, pode indicar a pasta com `PICO_SDK_PATH` ou `PICO_TOOLCHAIN_PATH` antes de rodar o script.

Para instalar o resultado, reconecte o Pico segurando **BOOTSEL** e copie o arquivo UF2 para a unidade **RPI-RP2**. A placa reinicia após a cópia.

## Código de origem

Esta versão deriva dos projetos [pico-playground](https://github.com/kaduhi/pico-playground), [pico-extras](https://github.com/kaduhi/pico-extras) e [pico-fractional-pll](https://github.com/kaduhi/pico-fractional-pll). Os avisos de licença dos projetos estão nas respectivas pastas sob `vendor/`.

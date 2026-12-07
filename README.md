# Orbs Pico

Firmware para Raspberry Pi Pico (RP2040) que aparece no computador como uma saída de áudio USB chamada **FM Transmitter** e transmite em FM.

## Versão estável atual

- Portadora configurada em **87,5 MHz**.
- Entrada USB em **44,1 kHz, PCM de 16 bits**; o áudio estéreo é convertido para mono.
- Processamento digital está em bypass (`FM_AUDIO_BYPASS_PROCESSING 1`): filtros, compressor, loudness e limitador ficam desativados. Permanecem a mixagem para mono, o volume USB e o mute.
- Os UF2 disponíveis estão em `dist/`. `Orbs-Pico-Bypass.uf2` é o firmware estável atual; `Orbs-Pico-Baseline.uf2` e `Orbs-Pico-Debug.uf2` são versões anteriores para comparação.

## Compilar no Windows

Na raiz do repositório, rode no PowerShell:

```powershell
.\Compilar.cmd
```

O script compila em **Release** e gera `dist/Orbs-Pico.uf2`. Na primeira execução, baixa o Pico SDK 2.1.0. São necessários Git, Visual Studio Build Tools com a carga de trabalho **Desenvolvimento para desktop com C++**, CMake, Ninja, ARM GCC e `elf2uf2`. O script localiza as ferramentas instaladas pelo PlatformIO ou disponíveis no `PATH`.

Para gravar o Pico, conecte-o segurando **BOOTSEL** e copie o UF2 para a unidade `RPI-RP2`. A placa reinicia depois da cópia.

## Configuração de áudio

Os parâmetros de equalização, compressor, ganho e limitador estão em [`fm_audio_config.h`](vendor/pico-playground/apps/usb_sound_card/fm_audio_config.h). Para reativar esses efeitos, altere `FM_AUDIO_BYPASS_PROCESSING` para `0` e recompile.

A frequência da portadora está em [`usb_sound_card.c`](vendor/pico-playground/apps/usb_sound_card/usb_sound_card.c), na definição `FM_TRANSMITTER_TX_FREQ_BASE` (em Hz).

## Origem e licenças

Esta versão deriva dos projetos [pico-playground](https://github.com/kaduhi/pico-playground), [pico-extras](https://github.com/kaduhi/pico-extras) e [pico-fractional-pll](https://github.com/kaduhi/pico-fractional-pll). Os avisos de licença estão nas respectivas pastas sob `vendor/`.

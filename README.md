# Orbs Pico

Firmware para Raspberry Pi Pico (RP2040) que aparece no computador como uma saída de áudio USB chamada **FM Transmitter** e transmite em FM.

## Versão estável atual

- Portadora configurada em **87,5 MHz**, com desvio máximo de modulação ajustado para **±75 kHz**.
- Entrada USB em **44,1 kHz, PCM de 16 bits**; o áudio estéreo é convertido para mono.
- O maximizador estilo L2 está habilitado: pré-ganho de +9 dB, ganho do maximizador de +18 dB, teto de −1 dBFS, release de 1 s e ARC aproximado. O passa-baixas FIR e o compressor ficam em bypass para reduzir o trabalho por amostra. O nível final depende do áudio de entrada e não é uma normalização LUFS integrada exata.
- Os UF2 disponíveis estão em `dist/`. `Orbs-Pico-LoudnessOnly.uf2` é o firmware atual, com o maximizador e seu limitador de teto habilitados. `Orbs-Pico-Bypass.uf2` mantém o bypass completo; `Orbs-Pico-Baseline.uf2` e `Orbs-Pico-Debug.uf2` são versões anteriores para comparação.

## Compilar no Windows

Na raiz do repositório, rode no PowerShell:

```powershell
.\Compilar.cmd
```

O script compila em **Release** e gera `dist/Orbs-Pico.uf2`. Na primeira execução, baixa o Pico SDK 2.1.0. São necessários Git, Visual Studio Build Tools com a carga de trabalho **Desenvolvimento para desktop com C++**, CMake, Ninja, ARM GCC e `elf2uf2`. O script localiza as ferramentas instaladas pelo PlatformIO ou disponíveis no `PATH`.

Para gravar o Pico, conecte-o segurando **BOOTSEL** e copie o UF2 para a unidade `RPI-RP2`. A placa reinicia depois da cópia.

## Configuração de áudio

Taxa de amostragem, frequência da portadora e parâmetros de equalização, compressor e maximizador estão em [`fm_audio_config.h`](vendor/pico-playground/apps/usb_sound_card/fm_audio_config.h). Cada efeito tem seu próprio `FM_AUDIO_BYPASS_*`: use `1` para contornar e `0` para habilitar. Recompile após alterar a configuração.

## Origem e licenças

Esta versão deriva dos projetos [pico-playground](https://github.com/kaduhi/pico-playground), [pico-extras](https://github.com/kaduhi/pico-extras) e [pico-fractional-pll](https://github.com/kaduhi/pico-fractional-pll). Os avisos de licença estão nas respectivas pastas sob `vendor/`.

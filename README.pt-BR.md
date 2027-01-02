<h1 align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/mira-dark.svg">
    <img src="docs/images/mira.svg" width="340" alt="Mira">
  </picture>
</h1>

<p align="center">O Windows com a sua cara. Num clique, e com volta.</p>

<p align="center">
  <a href="https://github.com/AngelLM2/Mira/releases/latest"><b>Baixar</b></a> ·
  <a href="docs/pt-BR/guia.md">Guia</a> ·
  <a href="docs/pt-BR/plugins/README.md">Plugins</a> ·
  <a href="README.md">English</a>
</p>

![O Mira na área de trabalho do Windows](docs/images/tela-inteira.jpg)

## O que ele faz

- **Looks:** wallpaper, cores, barra, widgets, ponteiros, ícones e sons mudam juntos. Vêm dezesseis, e você pode criar e compartilhar os seus.
- **Barra e Iniciar:** próprios, em qualquer borda da tela, mudados arrastando.
- **Widgets:** na área de trabalho, esticados no tamanho que você quiser.
- **Bichinhos:** um deles pode ser o ponteiro do mouse, ou um modelo 3D seu.
- **Wallpapers vivos:** vídeos com som, efeitos e partículas.
- **Janelas lado a lado**, com áreas de trabalho.
- **Cronômetro de estudo**, com Toggl e Discord.
- **Plugins**, cada um isolado.

Tudo tem volta: **Restaurar o meu Windows** traz o que você tinha antes.

## Instalar

Baixe o `Mira-<versão>-setup.exe` no [último lançamento](https://github.com/AngelLM2/Mira/releases/latest). Precisa do Windows 10 (2004 em diante) ou 11, 64 bits, e não pede administrador. As atualizações chegam sozinhas.

Ele ainda não tem assinatura digital, então o Windows pode avisar: **Mais informações → Executar assim mesmo**.

> O Mira se chamava Ricing Manager até a versão 3.4. Quem já tem o programa vira Mira sozinho, com os looks guardados.

## Compilar

C++23 nativo, com Visual Studio 2022 e vcpkg:

```powershell
.\scripts\build.ps1 -Preset debug -Test
```

Mais em [Contributing](CONTRIBUTING.md) e na [documentação](docs/pt-BR/README.md).

## Licença

[GPL-3.0-or-later](LICENSE)

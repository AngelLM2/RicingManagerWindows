# ADR-0027 — O app veste o rice

- **Data:** 2026-12-27
- **Estado:** proposta (falta o teste do dono no Windows; ver [plano](../18-plano-v2-visual.md))
- **Contexto:** a janela seguia o Fluent, igual a qualquer app do Windows, num programa cujo assunto é personalizar. O dono aprovou uma proposta nova: minimalista, com um personagem como logo.

## Decisões

1. **As cores da janela são as do rice**: do aplicado no Início, do que está sendo editado nas páginas dele. `settings::themeOf()` tira as cores de qualquer paleta e garante a leitura (texto 4,5:1, texto principal 7:1); é função pura, com teste. Sem rice, a janela segue o claro ou escuro do Windows.
2. **Controles próprios** (`ui/controls.slint`) no lugar dos do `std-widgets`, com os mesmos nomes e eventos: os do Slint seguem o Windows, não o rice.
3. **Continua o renderizador por software** (ADR-0007). Por isso só cor chapada, degradê, canto redondo e imagem: nada de desfoque ou sombra na janela. Ele não recorta filhos em cantos redondos; `Corners` cobre os cantos com a cor de volta.
4. **Barra de título própria** (`src/Frame.cpp`): tira só a legenda (`WM_NCCALCSIZE`) e responde `WM_NCHITTEST`. Bordas, sombra, cantos, encaixe e os layouts sobre "maximizar" continuam do Windows. Se o Windows recusar, a janela fica com a barra dele.
5. **O personagem é a logo**: bloco preto e dois olhos brancos que olham para a frente. O estado do app escolhe a expressão. Só retângulos se movem, e nada se move quando o Windows está sem animações.
6. **Três fontes embutidas** (Onest, Familjen Grotesk, JetBrains Mono; OFL): a janela fica igual em todo Windows. As licenças vão em `licenses/`, junto do programa.
7. **Os rices oficiais têm arte nova**: poucas formas grandes, como papel recortado, em `rices/art/Pictures.cpp`. O desenho não conhece o Windows (`Canvas.hpp`); o Direct2D fica em `RiceArt.cpp`.

## Consequências

- `rmw-settings.exe` cresce com as fontes embutidas (menos de 200 KB); o app residente não muda.
- Uma tela nova usa `Theme` e os componentes daqui; cor escrita à mão é erro.
- Quem já tem os rices oficiais fica com os antigos: o instalador nunca troca um rice da biblioteca. Para ter os novos, apague a pasta do antigo e instale de novo com os rices marcados.
